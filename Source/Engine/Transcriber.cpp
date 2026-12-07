#include "Transcriber.h"
#include "Resample.h"
#include <thread>
#include <cmath>
#include <algorithm>

namespace transcribe
{
    Posteriorgram Transcriber::analyse (const float* audio, size_t numSamples, double sampleRate,
                                        const std::function<void (float)>& progress,
                                        const std::atomic<bool>* cancel, int threads) const
    {
        using C = ModelConstants;
        Posteriorgram result;
        if (! model.isLoaded() || numSamples == 0)
            return result;

        const auto x = resample (audio, numSamples, sampleRate, C::sampleRate);
        const int frames = (int) ((x.size() + C::hop - 1) / C::hop);
        const int windows = (frames + keptFrames - 1) / keptFrames;

        result.frames = frames;
        result.note.assign ((size_t) frames * C::pitches, 0.0f);
        result.onset.assign ((size_t) frames * C::pitches, 0.0f);
        result.contour.assign ((size_t) frames * C::contourBins, 0.0f);
        result.levelDb.assign ((size_t) frames, -120.0f);

        // level per frame (window of 2 hops around the frame centre)
        for (int f = 0; f < frames; ++f)
        {
            const long centre = (long) f * C::hop;
            double sum = 0.0;
            int count = 0;
            for (long i = centre - C::hop; i < centre + C::hop; ++i)
                if (i >= 0 && i < (long) x.size()) { sum += (double) x[(size_t) i] * x[(size_t) i]; ++count; }
            result.levelDb[(size_t) f] = count > 0 ? (float) (10.0 * std::log10 (sum / count + 1.0e-12)) : -120.0f;
        }

        if (threads <= 0)
            threads = std::max (1, (int) std::thread::hardware_concurrency() - 1);
        threads = std::min (threads, windows);

        std::atomic<int> next { 0 }, done { 0 };
        auto worker = [&]
        {
            std::vector<float> window ((size_t) C::windowSamples);
            BasicPitchModel::Output out;
            for (;;)
            {
                if (cancel != nullptr && cancel->load())
                    return;
                const int w = next.fetch_add (1);
                if (w >= windows)
                    return;

                // window start so that its frame 15 lands on global frame w * 142
                const long start = (long) w * hopSamples - (long) edgeFrames * C::hop;
                for (int i = 0; i < C::windowSamples; ++i)
                {
                    const long s = start + i;
                    window[(size_t) i] = (s >= 0 && s < (long) x.size()) ? x[(size_t) s] : 0.0f;
                }
                model.run (window.data(), out);

                for (int k = 0; k < keptFrames; ++k)
                {
                    const int g = w * keptFrames + k;
                    if (g >= frames)
                        break;
                    const int f = k + edgeFrames;
                    std::copy_n (out.note.data() + (size_t) f * C::pitches, C::pitches, result.note.data() + (size_t) g * C::pitches);
                    std::copy_n (out.onset.data() + (size_t) f * C::pitches, C::pitches, result.onset.data() + (size_t) g * C::pitches);
                    std::copy_n (out.contour.data() + (size_t) f * C::contourBins, C::contourBins, result.contour.data() + (size_t) g * C::contourBins);
                }
                const int finished = ++done;
                if (progress)
                    progress ((float) finished / (float) windows);
            }
        };

        std::vector<std::thread> pool;
        for (int i = 1; i < threads; ++i)
            pool.emplace_back (worker);
        worker();
        for (auto& t : pool)
            t.join();

        if (cancel != nullptr && cancel->load())
            return {};
        return result;
    }
}
