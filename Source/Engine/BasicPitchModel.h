#pragma once

// Neural note detector of FH Transcribe: our own C++ implementation of the network architecture of
// Spotify's "Basic Pitch" (ICASSP 2022, Apache-2.0). Only the trained weights come from Basic Pitch
// (Resources/model/basic-pitch-nmp.bin, exported from nmp.onnx by Tools/export_weights.py) - no ONNX runtime,
// no other dependency. Runs offline on a worker thread, never on the audio thread.
//
// One call = one window of 43844 samples at 22050 Hz (about 2 s) -> 172 frames (hop 256 = 11.6 ms):
//   contour  172 x 264   pitch salience, 3 bins per semitone from A0
//   note     172 x 88    note active (MIDI 21..108)
//   onset    172 x 88    note starts
//
// Pipeline (same as the trained graph):
//   CQT (9 octaves x 36 bins, octave-wise 2:1 decimation) -> magnitude -> dB -> per-window min/max
//   normalisation -> folded batch norm -> harmonic stacking (0.5, 1..7) -> three small conv stacks.

#include <vector>
#include <cstddef>

namespace transcribe
{
    struct ModelConstants
    {
        static constexpr int sampleRate = 22050;
        static constexpr int windowSamples = 43844;   // 2 s - one hop
        static constexpr int hop = 256;
        static constexpr int frames = 172;
        static constexpr int pitches = 88;            // MIDI 21..108
        static constexpr int contourBins = 264;       // 3 per semitone
        static constexpr int lowestMidi = 21;
    };

    class BasicPitchModel
    {
    public:
        /** Weights as exported by Tools/export_weights.py ("PBTM", count, floats). */
        bool load (const void* data, size_t size);
        bool isLoaded() const noexcept { return loaded; }

        struct Output
        {
            std::vector<float> contour;   // frames x 264, row-major
            std::vector<float> note;      // frames x 88
            std::vector<float> onset;     // frames x 88
        };

        /** Runs one window. 'audio' must hold windowSamples samples (mono, 22050 Hz). Thread-safe:
            the model is read-only, every call uses its own scratch memory. */
        void run (const float* audio, Output& out) const;

    private:
        bool loaded = false;
        std::vector<float> blob;
        const float *cqtReal = nullptr, *cqtImag = nullptr, *lowpass = nullptr, *binScale = nullptr;
        float bnScale = 1.0f, bnBias = 0.0f;
        struct Conv { const float* w = nullptr; const float* b = nullptr; int co = 0, ci = 0, kh = 0, kw = 0; };
        Conv contour1, contour2, note1, note2, onset1, onset2;
    };
}
