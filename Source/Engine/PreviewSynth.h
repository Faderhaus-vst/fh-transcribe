#pragma once

// Simple built-in instrument to listen to the detected notes: a soft additive tone (fundamental + two
// harmonics) with a short attack and a piano-like decay. Rendered offline into a buffer on the message
// thread; the audio thread only plays the buffer.

#include "Notes.h"
#include <cmath>
#include <algorithm>

namespace transcribe
{
    inline std::vector<float> renderPreview (const std::vector<Note>& notes, double sampleRate, size_t numSamples, bool withBend)
    {
        std::vector<float> out (numSamples, 0.0f);
        if (sampleRate <= 0.0)
            return out;

        constexpr double twoPi = 6.283185307179586;
        const double attack = 0.004 * sampleRate, release = 0.12 * sampleRate;
        const double decayPerSample = std::exp (-1.0 / (0.9 * sampleRate));     // towards the sustain floor

        for (const auto& n : notes)
        {
            const long s0 = (long) std::round (n.start * sampleRate);
            const long s1 = (long) std::round (n.end * sampleRate);
            const long last = std::min ((long) numSamples, s1 + (long) release);
            const float gain = 0.16f * (0.25f + 0.75f * n.velocity);
            double phase = 0.0, decay = 1.0;
            for (long i = std::max (0L, s0); i < last; ++i)
            {
                const double t = (double) i / sampleRate;
                const double semis = n.pitch - 69 + (withBend ? n.bendAt (t) : 0.0f);
                const double hz = 440.0 * std::pow (2.0, semis / 12.0);
                phase += twoPi * hz / sampleRate;
                if (phase > twoPi * 64.0) phase -= twoPi * 64.0;

                const double k = (double) (i - s0);
                double env = std::min (1.0, k / attack) * (0.45 + 0.55 * decay);
                decay *= decayPerSample;
                if (i >= s1)
                    env *= std::max (0.0, 1.0 - (double) (i - s1) / release);

                const double bright = 0.35 * decay;   // harmonics fade faster than the fundamental
                const double v = std::sin (phase) + bright * std::sin (2.0 * phase) + 0.5 * bright * std::sin (3.0 * phase);
                out[(size_t) i] += (float) (gain * env * v);
            }
        }
        for (auto& v : out)
            v = std::tanh (v);   // many voices at once must not clip hard
        return out;
    }
}
