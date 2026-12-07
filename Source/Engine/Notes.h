#pragma once

// Notes from the posteriorgram, and what happens to them afterwards: key detection, snapping to a scale,
// quantising to the host grid. Pure C++ without JUCE so the test can measure it directly.

#include "Transcriber.h"
#include <vector>

namespace transcribe
{
    struct Note
    {
        int pitch = 60;                 // MIDI
        double start = 0.0, end = 0.0;  // seconds from the start of the source
        float velocity = 0.8f;          // 0..1
        float activation = 1.0f;        // mean note activation of the model while the note sounds (0..1)
        float onsetStrength = 0.0f;     // onset activation at the start (0 = started without an onset)
        std::vector<float> bend;        // optional: semitones per frame (11.6 ms) from the detected start
        double bendOrigin = 0.0;        // time of bend[0] in seconds (detected start; stays when the note moves)

        double length() const { return end - start; }
        /** Bend in semitones at time t (0 outside the bend data). */
        float bendAt (double t) const;
    };

    struct ExtractSettings
    {
        float sensitivity = 0.5f;       // 0..1: 0.5 = thresholds of the original model (onset 0.5, frame 0.3)
        double minLengthMs = 80.0;
        int lowMidi = 21, highMidi = 108;
        double levelGateDb = 55.0;      // frames more than this below the loudest frame count as silence
        bool suppressOvertones = true;  // drop weak notes on an overtone of a stronger simultaneous note
    };

    /** Notes that sit on an overtone (octave, twelfth, ...) of a clearly stronger note sounding at the same
        time - or one octave below it - are removed when they are weak or started with a clearly weaker onset.
        The limit for "weak" follows the sensitivity. */
    void suppressOvertoneGhosts (std::vector<Note>&, float sensitivity);

    /** Thresholds used for a given sensitivity (exposed for the test and the UI). */
    float onsetThreshold (float sensitivity);
    float frameThreshold (float sensitivity);

    /** Polyphonic note tracking: onset peaks start notes that follow the note activation until it stays
        below the frame threshold; remaining strong activation without an onset becomes notes as well.
        Notes are sorted by start time, then pitch. */
    std::vector<Note> extractNotes (const Posteriorgram&, const ExtractSettings&);

    //--- key and scale ---------------------------------------------------------------------------------
    enum class Scale { off = 0, major, minor, majorPentatonic, minorPentatonic };

    struct Key
    {
        int root = 0;           // 0 = C
        bool minor = false;
        float confidence = 0;   // correlation with the key profile, -1..1
    };

    /** Key profile correlation (Krumhansl-Kessler) over duration x velocity weighted pitch classes. */
    Key detectKey (const std::vector<Note>&);

    /** Root of 'scale' for a detected key: relative major/minor if the modes differ (A minor -> C major). */
    int rootForScale (Key detected, Scale scale);

    bool inScale (int pitch, int root, Scale scale);

    /** Moves out-of-scale notes one semitone to the in-scale neighbour with more note activation (if a
        posteriorgram is given), merges notes that end up on top of each other. */
    void snapToScale (std::vector<Note>&, int root, Scale scale, const Posteriorgram* = nullptr);

    /** Start and end to the nearest grid line (grid lines at offset + k * grid seconds); at least one step long. */
    void quantize (std::vector<Note>&, double gridSeconds, double offsetSeconds, float strength = 1.0f);

    /** Sort, then merge overlapping notes of the same pitch. */
    void tidy (std::vector<Note>&);

    const char* pitchClassName (int pitchClass);   // "C", "C#", ...
}
