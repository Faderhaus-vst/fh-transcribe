#include "MidiExport.h"
#include <algorithm>
#include <cmath>

namespace transcribe
{
    juce::MidiFile toMidiFile (const std::vector<Note>& notesIn, const MidiExportSettings& s)
    {
        const double bpm = s.bpm > 1.0 ? s.bpm : 120.0;
        auto ticks = [&] (double seconds) { return std::max (0.0, std::round ((seconds + s.leadInSeconds) * bpm / 60.0 * ticksPerQuarter)); };

        std::vector<Note> notes (notesIn);
        std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });

        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, s.trackName), 0.0);
        seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / bpm)), 0.0);
        seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (s.numerator, s.denominator), 0.0);

        // channels: 1 for everything; with bends, overlapping notes move to 2..16 (10 = drums skipped)
        std::vector<int> channelOf (notes.size(), 1);
        if (s.pitchBend)
        {
            static const int channels[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16 };
            double busyUntil[16] = {};
            for (size_t i = 0; i < notes.size(); ++i)
            {
                int chosen = 1;
                double earliest = 1.0e300;
                for (int c : channels)
                {
                    if (busyUntil[c - 1] <= notes[i].start + 1.0e-6) { chosen = c; break; }
                    if (busyUntil[c - 1] < earliest) { earliest = busyUntil[c - 1]; chosen = c; }
                }
                channelOf[i] = chosen;
                busyUntil[chosen - 1] = notes[i].end;
            }

            bool used[17] = {};
            for (int c : channelOf) used[c] = true;
            for (int c = 1; c <= 16; ++c)
                if (used[c])
                {
                    seq.addEvent (juce::MidiMessage::controllerEvent (c, 101, 0), 0.0);
                    seq.addEvent (juce::MidiMessage::controllerEvent (c, 100, 0), 0.0);
                    seq.addEvent (juce::MidiMessage::controllerEvent (c, 6, (int) bendRangeSemitones), 0.0);
                    seq.addEvent (juce::MidiMessage::controllerEvent (c, 38, 0), 0.0);
                }
        }

        auto wheel = [] (float semis)
        {
            const float v = std::clamp (semis / bendRangeSemitones, -1.0f, 1.0f);
            return std::clamp (8192 + (int) std::lround (v * 8191.0f), 0, 16383);
        };

        for (size_t i = 0; i < notes.size(); ++i)
        {
            const auto& n = notes[i];
            const int ch = channelOf[i];
            const double t0 = ticks (n.start), t1 = std::max (t0 + 1.0, ticks (n.end));
            const auto vel = (juce::uint8) std::clamp ((int) std::lround (1.0f + 126.0f * n.velocity), 1, 127);

            if (s.pitchBend && ! n.bend.empty())
            {
                float last = n.bendAt (n.start);
                seq.addEvent (juce::MidiMessage::pitchWheel (ch, wheel (last)), t0);
                for (double t = n.start + Posteriorgram::frameSeconds; t < n.end; t += Posteriorgram::frameSeconds)
                {
                    const float b = n.bendAt (t);
                    if (std::abs (b - last) >= 0.03f)
                    {
                        seq.addEvent (juce::MidiMessage::pitchWheel (ch, wheel (b)), ticks (t));
                        last = b;
                    }
                }
            }
            seq.addEvent (juce::MidiMessage::noteOn (ch, std::clamp (n.pitch, 0, 127), vel), t0);
            seq.addEvent (juce::MidiMessage::noteOff (ch, std::clamp (n.pitch, 0, 127)), t1);
            if (s.pitchBend && ! n.bend.empty())
                seq.addEvent (juce::MidiMessage::pitchWheel (ch, 8192), t1);
        }

        seq.sort();
        seq.updateMatchedPairs();

        juce::MidiFile file;
        file.setTicksPerQuarterNote (ticksPerQuarter);
        file.addTrack (seq);
        return file;
    }

    bool writeMidiFile (const std::vector<Note>& notes, const MidiExportSettings& s, const juce::File& target)
    {
        auto file = toMidiFile (notes, s);
        target.deleteFile();
        juce::FileOutputStream out (target);
        if (! out.openedOk())
            return false;
        const bool ok = file.writeTo (out, 1);
        out.flush();
        return ok && ! out.getStatus().failed();
    }
}
