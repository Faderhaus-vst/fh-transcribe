#pragma once

// FH Transcribe: polyphonic audio-to-MIDI. Record into the plugin or drop a file, the notes are detected
// offline on a worker thread (Session), shown and edited in the piano roll, dragged into the DAW as MIDI.
// The audio thread only records, plays the preview and passes the input through - latency 0.

#include "PbPlugin.h"
#include "Session.h"

namespace transcribe
{
    /** Note name like FL Studio shows it (middle C = MIDI 60 = C5). */
    inline juce::String noteName (int midi)
    {
        return juce::String (pitchClassName (midi)) + juce::String (midi / 12);
    }

    class TranscribeProcessor : public pb::Processor,
                                private juce::Timer,
                                private juce::ChangeListener,
                                private juce::AudioProcessorValueTreeState::Listener
    {
    public:
        TranscribeProcessor();
        ~TranscribeProcessor() override;

        static pb::Layout createLayout();
        juce::StringArray getEditorParameters() const override;
        juce::Colour getPluginColour() const override;
        std::vector<pb::Preset> getFactoryPresets() const override;
        juce::AudioProcessorEditor* createEditor() override;   // Editor der FH Profi-Linie (Ui/ProEditor.h)

        void prepareDsp (double sampleRate, int maxBlockSize, int numChannels) override;
        void processDsp (juce::AudioBuffer<float>&) override;
        void resetDsp() override {}

        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void* data, int sizeInBytes) override;

        Session session;

        //--- recording (message thread) -----------------------------------------------------------
        void startRecording();
        void stopRecording();
        bool isRecording() const;
        double recordedSeconds() const;

        //--- preview (message thread) -------------------------------------------------------------
        void startPreview (double fromSeconds);
        void stopPreview();
        bool isPreviewing() const               { return previewing.load(); }
        double previewSeconds() const;          // position in source seconds
        void setPreviewPosition (double seconds);

        HostInfo hostInfo() const;
        bool isHostPlaying() const              { return hostPlaying.load(); }

    private:
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void parameterChanged (const juce::String&, float) override;
        void finishRecording();
        void publishPreview();
        Settings currentSettings() const;
        void allocateChunksAhead (double seconds);

        //--- recorder: chunks are allocated on the message thread ahead of the write position ------
        static constexpr int chunkSize = 1 << 16;
        static constexpr int maxChunks = 2048;
        std::unique_ptr<std::unique_ptr<float[]>[]> chunks { new std::unique_ptr<float[]>[maxChunks] };
        std::atomic<int> allocatedChunks { 0 };
        std::atomic<long long> written { 0 };
        enum RecordState { idle = 0, armed, recording, stopping };
        std::atomic<int> recordState { idle };
        std::atomic<bool> recordOverflow { false };
        std::atomic<double> recordBpm { -1.0 }, recordPpq { -1.0 };
        std::atomic<long long> recordTrim { 0 };   // samples before the host started playing (cut off)
        std::atomic<int> recordNum { 4 }, recordDen { 4 };

        //--- host ----------------------------------------------------------------------------------
        std::atomic<double> hostBpm { -1.0 }, hostPpq { 0.0 };
        std::atomic<int> hostNum { 4 }, hostDen { 4 };
        std::atomic<bool> hostPlaying { false };

        //--- preview -------------------------------------------------------------------------------
        juce::SpinLock previewLock;
        Session::Preview::Ptr previewData;            // guarded by previewLock
        std::vector<std::pair<Session::Preview::Ptr, double>> retired;   // freed later on the message thread
        std::atomic<bool> previewing { false };
        std::atomic<long long> previewPos { 0 };
        juce::SmoothedValue<float> blend { 0.5f };
        double rate = 44100.0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TranscribeProcessor)
    };
}
