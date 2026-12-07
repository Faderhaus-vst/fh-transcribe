#pragma once

// Notes -> Standard MIDI File (960 ticks per quarter, tempo and time signature of the host).
// With pitch bend: notes that overlap get their own channels (2..16, MPE-like), bend range +-2 semitones
// is announced per channel (RPN 0). Without pitch bend everything is on channel 1.

#include "Notes.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

namespace transcribe
{
    struct MidiExportSettings
    {
        double bpm = 120.0;
        int numerator = 4, denominator = 4;
        bool pitchBend = false;
        double leadInSeconds = 0.0;   // silence before the first sample of the source (aligns to the bar)
        juce::String trackName = "FH Transcribe";
    };

    juce::MidiFile toMidiFile (const std::vector<Note>&, const MidiExportSettings&);

    bool writeMidiFile (const std::vector<Note>&, const MidiExportSettings&, const juce::File& target);

    constexpr int ticksPerQuarter = 960;
    constexpr float bendRangeSemitones = 2.0f;
}
