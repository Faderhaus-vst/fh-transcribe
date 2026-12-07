#include "BasicPitchModel.h"
#include <cmath>
#include <cstring>
#include <cstdint>
#include <algorithm>

namespace transcribe
{
    namespace
    {
        using C = ModelConstants;
        constexpr int cqtBinsPerOctave = 36, cqtOctaves = 9, cqtTaps = 256, cqtKeptBins = 309;
        constexpr int harmonicShifts[8] = { -36, 0, 36, 57, 72, 84, 93, 101 };   // round (36 * log2 h), h = 0.5, 1..7

        /** 2D convolution over [ci][H][W] -> [co][H][Wo], 'same' padding in time, padW in frequency,
            stride only in frequency. Strided input is split into phases so the inner loop stays contiguous. */
        struct ConvScratch { std::vector<float> phases; };

        void conv2d (const float* in, int ci, int H, int W, const float* weights, const float* bias,
                     int co, int kh, int kw, int strideW, int padW, float* out, int Wo, ConvScratch& scratch)
        {
            const int ph = (kh - 1) / 2;
            const int Hp = H + 2 * ph, Wp = W + 2 * padW;
            const int Wps = (Wp + strideW - 1) / strideW;        // length of one phase row
            const size_t phaseSize = (size_t) ci * Hp * Wps;
            scratch.phases.assign (phaseSize * (size_t) strideW, 0.0f);

            for (int c = 0; c < ci; ++c)
                for (int h = 0; h < H; ++h)
                {
                    const float* src = in + ((size_t) c * H + h) * W;
                    for (int x = 0; x < W; ++x)
                    {
                        const int px = x + padW;
                        scratch.phases[(size_t) (px % strideW) * phaseSize + ((size_t) c * Hp + h + ph) * Wps + px / strideW] = src[x];
                    }
                }

            for (int o = 0; o < co; ++o)
            {
                float* dst = out + (size_t) o * H * Wo;
                std::fill (dst, dst + (size_t) H * Wo, bias[o]);

                for (int c = 0; c < ci; ++c)
                    for (int dy = 0; dy < kh; ++dy)
                        for (int dx = 0; dx < kw; ++dx)
                        {
                            const float w = weights[(((size_t) o * ci + c) * kh + dy) * kw + dx];
                            const float* phase = scratch.phases.data() + (size_t) (dx % strideW) * phaseSize
                                               + ((size_t) c * Hp + dy) * Wps + dx / strideW;
                            for (int h = 0; h < H; ++h)
                            {
                                const float* s = phase + (size_t) h * Wps;
                                float* d = dst + (size_t) h * Wo;
                                for (int x = 0; x < Wo; ++x)
                                    d[x] += w * s[x];
                            }
                        }
            }
        }

        inline float sigmoid (float x) { return 1.0f / (1.0f + std::exp (-x)); }

        /** numpy/ONNX "reflect" padding (edge sample not repeated). */
        std::vector<float> reflectPad (const std::vector<float>& x, int pad)
        {
            const int n = (int) x.size();
            std::vector<float> y ((size_t) n + 2 * (size_t) pad);
            for (int i = 0; i < (int) y.size(); ++i)
            {
                int j = i - pad;
                while (j < 0 || j >= n)   // n > pad for every level here, one reflection is enough
                    j = j < 0 ? -j : 2 * (n - 1) - j;
                y[(size_t) i] = x[(size_t) j];
            }
            return y;
        }
    }

    bool BasicPitchModel::load (const void* data, size_t size)
    {
        loaded = false;
        if (data == nullptr || size < 8 || std::memcmp (data, "PBTM", 4) != 0)
            return false;

        uint32_t count = 0;
        std::memcpy (&count, static_cast<const char*> (data) + 4, 4);
        if (size != 8 + (size_t) count * 4)
            return false;

        blob.resize (count);
        std::memcpy (blob.data(), static_cast<const char*> (data) + 8, (size_t) count * 4);

        size_t pos = 0;
        auto take = [this, &pos] (size_t n) { const float* p = blob.data() + pos; pos += n; return p; };
        auto conv = [&take] (int co, int ci, int kh, int kw)
        {
            Conv c;
            c.co = co; c.ci = ci; c.kh = kh; c.kw = kw;
            c.w = take ((size_t) co * ci * kh * kw);
            c.b = take ((size_t) co);
            return c;
        };

        cqtReal  = take (cqtBinsPerOctave * cqtTaps);
        cqtImag  = take (cqtBinsPerOctave * cqtTaps);
        lowpass  = take (cqtTaps);
        binScale = take (cqtKeptBins);
        const float* bn = take (2);
        bnScale = bn[0];
        bnBias = bn[1];
        contour1 = conv (8, 8, 3, 39);
        contour2 = conv (1, 8, 5, 5);
        note1    = conv (32, 1, 7, 7);
        note2    = conv (1, 32, 7, 3);
        onset1   = conv (32, 8, 5, 5);
        onset2   = conv (1, 33, 3, 3);

        loaded = (pos == blob.size());
        return loaded;
    }

    void BasicPitchModel::run (const float* audio, Output& out) const
    {
        constexpr int F = C::frames, B = C::contourBins, P = C::pitches;

        //--- CQT: octave by octave, decimating 2:1 between octaves -------------------------------
        std::vector<float> power ((size_t) F * cqtKeptBins, 0.0f);   // [frame][bin], lowest bin first
        std::vector<float> signal (audio, audio + C::windowSamples);

        for (int level = 0; level < cqtOctaves; ++level)
        {
            const int stride = 256 >> level;
            const auto padded = reflectPad (signal, 128);
            const int firstBin = (cqtOctaves - 1 - level) * cqtBinsPerOctave - (cqtOctaves * cqtBinsPerOctave - cqtKeptBins);

            for (int k = 0; k < cqtBinsPerOctave; ++k)
            {
                const int bin = firstBin + k;
                if (bin < 0)
                    continue;
                const float* kr = cqtReal + (size_t) k * cqtTaps;
                const float* ki = cqtImag + (size_t) k * cqtTaps;
                const float scale = binScale[bin];
                for (int t = 0; t < F; ++t)
                {
                    const float* x = padded.data() + (size_t) t * stride;
                    float re = 0.0f, im = 0.0f;
                    for (int j = 0; j < cqtTaps; ++j)
                    {
                        re += kr[j] * x[j];
                        im += ki[j] * x[j];
                    }
                    power[(size_t) t * cqtKeptBins + bin] = scale * scale * (re * re + im * im);
                }
            }

            if (level + 1 < cqtOctaves)
            {
                // zero pad 127, 256-tap low-pass, keep every second sample
                const int n = (int) signal.size();
                const int outLen = (n + 254 - cqtTaps) / 2 + 1;
                std::vector<float> zp ((size_t) n + 254, 0.0f);
                std::copy (signal.begin(), signal.end(), zp.begin() + 127);
                std::vector<float> next ((size_t) outLen);
                for (int i = 0; i < outLen; ++i)
                {
                    const float* x = zp.data() + 2 * (size_t) i;
                    float acc = 0.0f;
                    for (int j = 0; j < cqtTaps; ++j)
                        acc += lowpass[j] * x[j];
                    next[(size_t) i] = acc;
                }
                signal.swap (next);
            }
        }

        //--- log magnitude, normalised per window, folded batch norm -------------------------------
        float lo = 1.0e30f, hi = -1.0e30f;
        for (auto& v : power)
        {
            v = 10.0f * std::log10 (v + 1.0e-10f);
            lo = std::min (lo, v);
        }
        for (auto& v : power)
        {
            v -= lo;
            hi = std::max (hi, v);
        }
        for (auto& v : power)
            v = (hi != 0.0f ? v / hi : 0.0f) * bnScale + bnBias;

        //--- harmonic stacking -> [8][F][264] --------------------------------------------------------
        std::vector<float> stacked ((size_t) 8 * F * B, 0.0f);
        for (int hc = 0; hc < 8; ++hc)
            for (int t = 0; t < F; ++t)
                for (int b = 0; b < B; ++b)
                {
                    const int src = b + harmonicShifts[hc];
                    if (src >= 0 && src < cqtKeptBins)
                        stacked[((size_t) hc * F + t) * B + b] = power[(size_t) t * cqtKeptBins + src];
                }

        ConvScratch scratch;

        //--- contour: 8 -> 8 (3 x 39) relu -> 1 (5 x 5) sigmoid ------------------------------------
        std::vector<float> c1 ((size_t) 8 * F * B);
        conv2d (stacked.data(), 8, F, B, contour1.w, contour1.b, 8, 3, 39, 1, 19, c1.data(), B, scratch);
        for (auto& v : c1) v = std::max (v, 0.0f);

        out.contour.resize ((size_t) F * B);
        conv2d (c1.data(), 8, F, B, contour2.w, contour2.b, 1, 5, 5, 1, 2, out.contour.data(), B, scratch);
        for (auto& v : out.contour) v = sigmoid (v);

        //--- note: contour -> 32 (7 x 7, stride 3) relu -> 1 (7 x 3) sigmoid ------------------------
        std::vector<float> n1 ((size_t) 32 * F * P);
        conv2d (out.contour.data(), 1, F, B, note1.w, note1.b, 32, 7, 7, 3, 2, n1.data(), P, scratch);
        for (auto& v : n1) v = std::max (v, 0.0f);

        out.note.resize ((size_t) F * P);
        conv2d (n1.data(), 32, F, P, note2.w, note2.b, 1, 7, 3, 1, 1, out.note.data(), P, scratch);
        for (auto& v : out.note) v = sigmoid (v);

        //--- onset: stacked -> 32 (5 x 5, stride 3) relu, + note -> 1 (3 x 3) sigmoid ----------------
        std::vector<float> o1 ((size_t) 33 * F * P);
        std::copy (out.note.begin(), out.note.end(), o1.begin());     // channel 0 = note
        conv2d (stacked.data(), 8, F, B, onset1.w, onset1.b, 32, 5, 5, 3, 1, o1.data() + (size_t) F * P, P, scratch);
        for (size_t i = (size_t) F * P; i < o1.size(); ++i) o1[i] = std::max (o1[i], 0.0f);

        out.onset.resize ((size_t) F * P);
        conv2d (o1.data(), 33, F, P, onset2.w, onset2.b, 1, 3, 3, 1, 1, out.onset.data(), P, scratch);
        for (auto& v : out.onset) v = sigmoid (v);
    }
}
