#pragma once

// Offline sample-rate conversion (windowed sinc, Blackman window, 32 zero crossings, tabulated kernel).
// Only used on worker and message threads - for the analysis at 22050 Hz and to play loaded files at the
// host rate.

#include <vector>
#include <cmath>
#include <algorithm>

namespace transcribe
{
    inline std::vector<float> resample (const float* in, size_t numIn, double inRate, double outRate)
    {
        if (numIn == 0 || inRate <= 0.0 || outRate <= 0.0)
            return {};
        if (std::abs (inRate - outRate) < 1.0e-6)
            return std::vector<float> (in, in + numIn);

        constexpr double pi = 3.14159265358979323846;
        constexpr int zeroCrossings = 32;
        static constexpr int resolution = 512;                         // table steps per input sample
        const double ratio = outRate / inRate;
        const double cutoff = std::min (1.0, ratio) * 0.94;            // anti-alias below the lower Nyquist
        const double halfWidth = zeroCrossings / cutoff;               // in input samples

        // kernel over |d| = 0 .. halfWidth
        const int tableSize = (int) std::ceil (halfWidth * resolution) + 2;
        std::vector<float> table ((size_t) tableSize);
        for (int i = 0; i < tableSize; ++i)
        {
            const double d = (double) i / resolution;
            if (d >= halfWidth) { table[(size_t) i] = 0.0f; continue; }
            const double xs = d * cutoff;
            const double sinc = xs < 1.0e-9 ? 1.0 : std::sin (pi * xs) / (pi * xs);
            const double u = (d / halfWidth + 1.0) * 0.5;
            table[(size_t) i] = (float) (sinc * (0.42 - 0.5 * std::cos (2.0 * pi * u) + 0.08 * std::cos (4.0 * pi * u)));
        }
        auto kernel = [&table, tableSize] (double d)
        {
            const double p = std::abs (d) * resolution;
            const int i = (int) p;
            if (i + 1 >= tableSize) return 0.0f;
            const float f = (float) (p - i);
            return table[(size_t) i] + f * (table[(size_t) i + 1] - table[(size_t) i]);
        };

        const size_t numOut = (size_t) std::floor ((double) numIn * ratio);
        std::vector<float> out (numOut);
        for (size_t n = 0; n < numOut; ++n)
        {
            const double centre = (double) n / ratio;
            const long first = (long) std::ceil (centre - halfWidth);
            const long last = (long) std::floor (centre + halfWidth);
            float acc = 0.0f, norm = 0.0f;
            for (long i = first; i <= last; ++i)
            {
                const float k = kernel ((double) i - centre);
                norm += k;
                if (i >= 0 && i < (long) numIn)
                    acc += k * in[i];
            }
            out[n] = norm != 0.0f ? acc / norm : 0.0f;
        }
        return out;
    }
}
