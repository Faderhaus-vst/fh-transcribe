#pragma once

// Runs the note detector over a whole recording: mono mix -> 22050 Hz -> overlapping windows on all cores
// -> one continuous posteriorgram. Frame g is centred on sample g * 256 of the 22050 Hz signal (11.6 ms grid).
// Windows overlap by 30 frames; the 15 frames at each window edge are dropped, the hop is exactly
// 142 frames, so the frames of neighbouring windows line up without drift.

#include "BasicPitchModel.h"
#include <atomic>
#include <functional>

namespace transcribe
{
    struct Posteriorgram
    {
        int frames = 0;
        std::vector<float> note, onset;   // frames x 88
        std::vector<float> contour;       // frames x 264
        std::vector<float> levelDb;       // frames: RMS around the frame, dBFS

        static constexpr double frameSeconds = (double) ModelConstants::hop / ModelConstants::sampleRate;
        static double frameToSeconds (double frame) { return frame * frameSeconds; }

        float noteAt (int f, int p) const  { return note[(size_t) f * ModelConstants::pitches + (size_t) p]; }
        float onsetAt (int f, int p) const { return onset[(size_t) f * ModelConstants::pitches + (size_t) p]; }
        bool empty() const                 { return frames == 0; }
    };

    class Transcriber
    {
    public:
        explicit Transcriber (const BasicPitchModel& m) : model (m) {}

        /** audio: mono at 'sampleRate'. progress 0..1 is called from worker threads. Returns an empty result
            if cancelled. threads <= 0: all cores but one. */
        Posteriorgram analyse (const float* audio, size_t numSamples, double sampleRate,
                               const std::function<void (float)>& progress = {},
                               const std::atomic<bool>* cancel = nullptr, int threads = 0) const;

        static constexpr int edgeFrames = 15;
        static constexpr int keptFrames = ModelConstants::frames - 2 * edgeFrames;   // 142
        static constexpr int hopSamples = keptFrames * ModelConstants::hop;           // 36352

    private:
        const BasicPitchModel& model;
    };
}
