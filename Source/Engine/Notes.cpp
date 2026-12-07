#include "Notes.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace transcribe
{
    using C = ModelConstants;

    float Note::bendAt (double t) const
    {
        if (bend.empty())
            return 0.0f;
        const double pos = (t - bendOrigin) / Posteriorgram::frameSeconds;
        if (pos <= 0.0) return bend.front();
        const auto i = (size_t) pos;
        if (i + 1 >= bend.size()) return bend.back();
        const float f = (float) (pos - (double) i);
        return bend[i] + f * (bend[i + 1] - bend[i]);
    }

    float onsetThreshold (float s) { return 0.5f + (0.5f - std::clamp (s, 0.0f, 1.0f)) * 0.6f; }   // 0.8 .. 0.2
    float frameThreshold (float s) { return 0.3f + (0.5f - std::clamp (s, 0.0f, 1.0f)) * 0.4f; }   // 0.5 .. 0.1

    namespace
    {
        constexpr int energyTolerance = 11;   // frames below threshold a note may bridge (~128 ms)

        /** Pitch deviation per frame from the 3-bins-per-semitone contour (parabolic peak around the note). */
        std::vector<float> trackBend (const Posteriorgram& pg, int p, int f0, int f1)
        {
            std::vector<float> bend;
            bend.reserve ((size_t) (f1 - f0));
            const int centre = 3 * p + 1;   // three bins per semitone, the middle one is in tune (measured: static tones read 0)
            float last = 0.0f;
            for (int f = f0; f < f1; ++f)
            {
                const float* row = pg.contour.data() + (size_t) f * C::contourBins;
                int best = -1;
                float bestV = 0.25f;
                for (int b = std::max (0, centre - 4); b <= std::min (C::contourBins - 1, centre + 4); ++b)
                    if (row[b] > bestV) { bestV = row[b]; best = b; }
                if (best >= 0)
                {
                    float offset = (float) (best - centre);
                    if (best > 0 && best < C::contourBins - 1)
                    {
                        const float a = row[best - 1], c = row[best + 1];
                        const float den = a - 2.0f * bestV + c;
                        if (den < 0.0f)
                            offset += std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f);
                    }
                    last = offset / 3.0f;
                }
                bend.push_back (last);
            }
            // 3-frame median against single-frame jumps
            if (bend.size() >= 3)
            {
                auto copy = bend;
                for (size_t i = 1; i + 1 < bend.size(); ++i)
                {
                    float v[3] = { copy[i - 1], copy[i], copy[i + 1] };
                    std::sort (v, v + 3);
                    bend[i] = v[1];
                }
            }
            return bend;
        }
    }

    std::vector<Note> extractNotes (const Posteriorgram& pg, const ExtractSettings& s)
    {
        std::vector<Note> notes;
        const int F = pg.frames, P = C::pitches;
        if (F < 3)
            return notes;

        const float onThr = onsetThreshold (s.sensitivity);
        const float frThr = frameThreshold (s.sensitivity);
        const int minFrames = std::max (1, (int) std::lround (s.minLengthMs / 1000.0 / Posteriorgram::frameSeconds));
        const int pLo = std::clamp (s.lowMidi - C::lowestMidi, 0, P - 1);
        const int pHi = std::clamp (s.highMidi - C::lowestMidi, pLo, P - 1);

        // silence gate: the model normalises every window, so near-silent passages must not become notes
        const float loudest = *std::max_element (pg.levelDb.begin(), pg.levelDb.end());
        const float gate = std::max (-75.0f, loudest - (float) s.levelGateDb);

        std::vector<float> N (pg.note), O (pg.onset);
        for (int f = 0; f < F; ++f)
            if (pg.levelDb[(size_t) f] < gate)
                for (int p = 0; p < P; ++p)
                    N[(size_t) f * P + p] = O[(size_t) f * P + p] = 0.0f;

        auto at = [P] (std::vector<float>& m, int f, int p) -> float& { return m[(size_t) f * P + (size_t) p]; };

        // onsets inferred from sudden rises of the note activation (re-attacks the onset head misses)
        {
            std::vector<float> rise ((size_t) F * P, 0.0f);
            float maxRise = 0.0f, maxOnset = 0.0f;
            for (int f = 2; f < F; ++f)
                for (int p = 0; p < P; ++p)
                {
                    const float r = std::min (at (N, f, p) - at (N, f - 1, p), at (N, f, p) - at (N, f - 2, p));
                    at (rise, f, p) = std::max (0.0f, r);
                    maxRise = std::max (maxRise, at (rise, f, p));
                }
            for (auto v : O) maxOnset = std::max (maxOnset, v);
            if (maxRise > 0.0f)
                for (size_t i = 0; i < O.size(); ++i)
                    O[i] = std::max (O[i], rise[i] * maxOnset / maxRise);
        }

        auto clearAround = [&] (std::vector<float>& R, int f, int p)
        {
            at (R, f, p) = 0.0f;
            if (p > 0) at (R, f, p - 1) = 0.0f;
            if (p + 1 < P) at (R, f, p + 1) = 0.0f;
        };

        auto addNote = [&] (int p, int f0, int f1, double startFrame, float onsetValue)
        {
            float amp = 0.0f, level = -120.0f;
            for (int f = f0; f < f1; ++f)
            {
                amp += pg.noteAt (f, p);
                level = std::max (level, pg.levelDb[(size_t) f]);
            }
            amp /= (float) (f1 - f0);
            const float loud = std::clamp ((level - (loudest - 36.0f)) / 36.0f, 0.0f, 1.0f);

            Note n;
            n.pitch = p + C::lowestMidi;
            n.start = Posteriorgram::frameToSeconds (startFrame);
            n.end = Posteriorgram::frameToSeconds ((double) f1 - 0.5);
            n.velocity = std::clamp (0.15f + 0.45f * loud + 0.4f * amp, 0.05f, 1.0f);
            n.activation = amp;
            n.onsetStrength = onsetValue;
            n.bendOrigin = Posteriorgram::frameToSeconds ((double) f0);
            n.bend = trackBend (pg, p, f0, f1);
            notes.push_back (std::move (n));
        };

        // 1. notes that start at an onset peak - latest first, so an earlier note of the same pitch stops where
        //    the next one starts
        std::vector<float> R (N);
        struct Peak { int f, p; };
        std::vector<Peak> peaks;
        // a note that already sounds (vibrato, other voices starting) only restarts on a clear new attack
        const float reattackThr = std::min (0.95f, onThr + 0.25f);
        constexpr float sustainedLevel = 0.62f;
        for (int f = 1; f + 1 < F; ++f)
            for (int p = pLo; p <= pHi; ++p)
            {
                const float v = at (O, f, p);
                if (v >= onThr && v >= at (O, f - 1, p) && v > at (O, f + 1, p))
                {
                    const bool sustained = f >= 3 && std::min (at (N, f - 3, p), at (N, f - 2, p)) >= sustainedLevel;
                    if (! sustained || v >= reattackThr)
                        peaks.push_back ({ f, p });
                }
            }
        std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& b) { return a.f != b.f ? a.f > b.f : a.p < b.p; });

        for (const auto& pk : peaks)
        {
            int i = pk.f + 1, below = 0;
            while (i < F - 1 && below < energyTolerance)
            {
                below = at (R, i, pk.p) < frThr ? below + 1 : 0;
                ++i;
            }
            const int end = i - below;
            if (end - pk.f <= minFrames)
                continue;

            for (int f = pk.f; f < end; ++f)
                clearAround (R, f, pk.p);

            // sub-frame onset: parabola through the onset peak
            const float a = at (O, pk.f - 1, pk.p), b = at (O, pk.f, pk.p), c = at (O, pk.f + 1, pk.p);
            const float den = a - 2.0f * b + c;
            const double delta = den < 0.0f ? std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f) : 0.0f;
            addNote (pk.p, pk.f, end, pk.f + delta, b);
        }

        // 2. remaining strong activation without an onset (legato, slides): grow from the strongest frames
        struct Cell { float v; int f, p; };
        std::vector<Cell> cells;
        for (int f = 0; f < F; ++f)
            for (int p = pLo; p <= pHi; ++p)
                if (at (R, f, p) >= frThr)
                    cells.push_back ({ at (R, f, p), f, p });
        std::sort (cells.begin(), cells.end(), [] (const Cell& a, const Cell& b) { return a.v > b.v; });

        for (const auto& cell : cells)
        {
            if (at (R, cell.f, cell.p) < frThr)
                continue;
            clearAround (R, cell.f, cell.p);

            int i = cell.f + 1, below = 0;
            while (i < F - 1 && below < energyTolerance)
            {
                below = at (R, i, cell.p) < frThr ? below + 1 : 0;
                clearAround (R, i, cell.p);
                ++i;
            }
            const int end = i - below;

            i = cell.f - 1; below = 0;
            while (i > 0 && below < energyTolerance)
            {
                below = at (R, i, cell.p) < frThr ? below + 1 : 0;
                clearAround (R, i, cell.p);
                --i;
            }
            const int start = i + 1 + below;

            if (end - start <= minFrames)
                continue;
            addNote (cell.p, start, end, (double) start, 0.0f);
        }

        if (s.suppressOvertones)
            suppressOvertoneGhosts (notes, s.sensitivity);
        tidy (notes);
        return notes;
    }

    void suppressOvertoneGhosts (std::vector<Note>& notes, float sensitivity)
    {
        // intervals: harmonics 2..8 above a fundamental in semitones, and one octave below
        const float weak = 0.5f - (std::clamp (sensitivity, 0.0f, 1.0f) - 0.5f) * 0.3f;   // 0.65 .. 0.35

        auto overlap = [] (const Note& ghost, const Note& other)
        {
            return std::max (0.0, std::min (ghost.end, other.end) - std::max (ghost.start, other.start));
        };

        std::vector<bool> drop (notes.size(), false);
        for (size_t i = 0; i < notes.size(); ++i)
        {
            auto& g = notes[i];
            if (g.activation >= weak + 0.15f || g.length() <= 0.0)
                continue;

            // overtone / sub-octave of stronger notes: their overlap is summed (a held ghost over repeated notes)
            for (int interval : { 12, 19, 24, 28, 31, 34, 36, -12 })
            {
                double covered = 0.0;
                float strongestOnset = 0.0f;
                for (size_t j = 0; j < notes.size(); ++j)
                {
                    const auto& f = notes[j];
                    if (i == j || drop[j] || g.pitch - f.pitch != interval)
                        continue;
                    const bool stronger = interval == -12 ? f.activation >= 1.6f * g.activation
                                                          : f.activation >= 1.25f * g.activation;
                    if (! stronger)
                        continue;
                    const double o = overlap (g, f);
                    if (o > 0.0)
                    {
                        covered += o;
                        strongestOnset = std::max (strongestOnset, f.onsetStrength);
                    }
                }
                if (covered < 0.5 * g.length())
                    continue;
                const bool weakerOnset = g.onsetStrength < 0.85f * strongestOnset;
                if (interval == -12 ? g.activation < weak - 0.1f : (g.activation < weak || weakerOnset))
                {
                    drop[i] = true;
                    break;
                }
            }
            if (drop[i])
                continue;

            // neighbour semitones of a much stronger note (vibrato, glides): inside it -> gone, short tail right
            // after it -> part of it
            for (size_t j = 0; j < notes.size(); ++j)
            {
                auto& f = notes[j];
                const int d = std::abs (g.pitch - f.pitch);
                if (i == j || drop[j] || d == 0 || d > 2 || f.activation < 1.5f * g.activation || g.activation >= weak)
                    continue;
                if (overlap (g, f) >= 0.5 * g.length())
                {
                    drop[i] = true;
                    break;
                }
                if (g.start >= f.end - 0.03 && g.start <= f.end + 0.05 && g.length() < 0.2)
                {
                    f.end = std::max (f.end, g.end);
                    drop[i] = true;
                    break;
                }
            }
        }
        size_t k = 0;
        for (size_t i = 0; i < notes.size(); ++i)
            if (! drop[i])
                notes[k++] = std::move (notes[i]);
        notes.resize (k);
    }

    //==============================================================================
    void tidy (std::vector<Note>& notes)
    {
        std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
                   { return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start; });
        std::vector<Note> merged;
        for (auto& n : notes)
        {
            if (! merged.empty() && merged.back().pitch == n.pitch && n.start < merged.back().end - 1.0e-6)
            {
                auto& m = merged.back();
                m.end = std::max (m.end, n.end);
                m.velocity = std::max (m.velocity, n.velocity);
                continue;
            }
            merged.push_back (std::move (n));
        }
        std::sort (merged.begin(), merged.end(), [] (const Note& a, const Note& b)
                   { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
        notes = std::move (merged);
    }

    //==============================================================================
    const char* pitchClassName (int pc)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((pc % 12) + 12) % 12];
    }

    Key detectKey (const std::vector<Note>& notes)
    {
        static const double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double minor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

        double hist[12] = {};
        for (auto& n : notes)
            hist[n.pitch % 12] += std::max (0.0, n.length()) * (0.3 + n.velocity);

        auto correlate = [&hist] (const double* profile, int root)
        {
            double mx = 0, my = 0;
            for (int i = 0; i < 12; ++i) { mx += hist[(i + root) % 12]; my += profile[i]; }
            mx /= 12; my /= 12;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i)
            {
                const double dx = hist[(i + root) % 12] - mx, dy = profile[i] - my;
                sxy += dx * dy; sxx += dx * dx; syy += dy * dy;
            }
            return sxx > 0 && syy > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
        };

        Key best;
        best.confidence = -2.0f;
        for (int root = 0; root < 12; ++root)
            for (int m = 0; m < 2; ++m)
            {
                const double r = correlate (m == 0 ? major : minor, root);
                if (r > best.confidence)
                {
                    best.root = root;
                    best.minor = m == 1;
                    best.confidence = (float) r;
                }
            }
        if (notes.empty())
            best = Key {};
        return best;
    }

    int rootForScale (Key k, Scale scale)
    {
        const bool wantsMinor = scale == Scale::minor || scale == Scale::minorPentatonic;
        if (scale == Scale::off || wantsMinor == k.minor)
            return k.root;
        return wantsMinor ? (k.root + 9) % 12 : (k.root + 3) % 12;
    }

    bool inScale (int pitch, int root, Scale scale)
    {
        static const int sets[5][12] = {
            { 1,1,1,1,1,1,1,1,1,1,1,1 },
            { 1,0,1,0,1,1,0,1,0,1,0,1 },   // major
            { 1,0,1,1,0,1,0,1,1,0,1,0 },   // natural minor
            { 1,0,1,0,1,0,0,1,0,1,0,0 },   // major pentatonic
            { 1,0,0,1,0,1,0,1,0,0,1,0 },   // minor pentatonic
        };
        const int degree = (((pitch - root) % 12) + 12) % 12;
        return sets[std::clamp ((int) scale, 0, 4)][degree] != 0;
    }

    void snapToScale (std::vector<Note>& notes, int root, Scale scale, const Posteriorgram* pg)
    {
        if (scale == Scale::off)
            return;

        auto salience = [pg] (const Note& n, int pitch)
        {
            if (pg == nullptr || pitch < C::lowestMidi || pitch >= C::lowestMidi + C::pitches)
                return 0.0f;
            const int f0 = std::clamp ((int) (n.start / Posteriorgram::frameSeconds), 0, pg->frames - 1);
            const int f1 = std::clamp ((int) (n.end / Posteriorgram::frameSeconds) + 1, f0 + 1, pg->frames);
            float sum = 0.0f;
            for (int f = f0; f < f1; ++f)
                sum += pg->noteAt (f, pitch - C::lowestMidi);
            return sum;
        };

        for (auto& n : notes)
        {
            if (inScale (n.pitch, root, scale))
                continue;
            const int down = n.pitch - 1, up = n.pitch + 1;
            const bool okDown = inScale (down, root, scale), okUp = inScale (up, root, scale);
            int target = down;
            if (okDown && okUp)
                target = salience (n, up) > salience (n, down) ? up : down;
            else if (okUp)
                target = up;
            // bends stay relative to the detected pitch
            for (auto& b : n.bend)
                b -= (float) (target - n.pitch);
            n.pitch = target;
        }
        tidy (notes);
    }

    void quantize (std::vector<Note>& notes, double grid, double offset, float strength)
    {
        if (grid <= 0.0)
            return;
        strength = std::clamp (strength, 0.0f, 1.0f);
        auto snap = [grid, offset] (double t) { return offset + std::round ((t - offset) / grid) * grid; };
        for (auto& n : notes)
        {
            double s = snap (n.start), e = snap (n.end);
            if (e <= s + 1.0e-9)
                e = s + grid;
            n.start += (s - n.start) * strength;
            n.end += (e - n.end) * strength;
        }
        tidy (notes);
    }
}
