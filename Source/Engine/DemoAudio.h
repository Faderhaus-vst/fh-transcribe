#pragma once

// Demo material (screenshots with PB_DEMO=1, and a test case): four bars at 120 BPM, chords C - Am - F - G
// and a sung-like melody on top; the long melody notes have a vibrato of +-0.25 semitones at 5.5 Hz.

#include <vector>
#include <cmath>
#include <algorithm>

namespace transcribe::demo
{
    struct Event { int pitch; double start, length; float amp; double vibrato; };

    inline std::vector<Event> score()
    {
        std::vector<Event> e;
        const int chords[4][3] = { { 48, 55, 64 }, { 45, 52, 60 }, { 41, 57, 60 }, { 43, 50, 59 } };
        for (int bar = 0; bar < 4; ++bar)
            for (int k = 0; k < 3; ++k)
                e.push_back ({ chords[bar][k], bar * 2.0 + 0.02, 1.9, 0.12f, 0.0 });
        struct M { int p; double s, l; };
        const M melody[] = { { 72, 0.0, 0.45 }, { 74, 0.5, 0.45 }, { 76, 1.0, 0.95 }, { 72, 2.0, 0.45 }, { 69, 2.5, 0.45 },
                             { 72, 3.0, 0.95 }, { 77, 4.0, 0.7 }, { 76, 4.75, 0.25 }, { 74, 5.0, 0.95 }, { 71, 6.0, 0.45 },
                             { 74, 6.5, 0.45 }, { 79, 7.0, 1.2 } };
        for (auto& m : melody)
            e.push_back ({ m.p, m.s + 0.02, m.l, 0.16f, m.l > 0.9 ? 0.25 : 0.0 });
        return e;
    }

    inline std::vector<float> render (double sr)
    {
        std::vector<float> b ((size_t) (8.6 * sr), 0.0f);
        constexpr double twoPi = 6.283185307179586;
        for (const auto& ev : score())
        {
            const double hz = 440.0 * std::pow (2.0, (ev.pitch - 69) / 12.0);
            double phase = 0.0;
            for (int i = 0; i < (int) ((ev.length + 0.05) * sr); ++i)
            {
                const size_t idx = (size_t) (ev.start * sr) + (size_t) i;
                if (idx >= b.size()) break;
                const double t = i / sr;
                const double env = std::min (1.0, t / 0.01) * std::exp (-t / 2.0)
                                 * (t > ev.length ? std::max (0.0, 1.0 - (t - ev.length) / 0.05) : 1.0);
                const double vib = ev.vibrato * std::sin (twoPi * 5.5 * t) * std::min (1.0, t * 2.0);
                phase += twoPi * hz * std::pow (2.0, vib / 12.0) / sr;
                double v = 0.0;
                for (int h = 1; h <= 6; ++h)
                    v += std::sin (phase * h) / std::pow ((double) h, 1.4);
                b[idx] += (float) (ev.amp * env * v);
            }
        }
        return b;
    }
}
