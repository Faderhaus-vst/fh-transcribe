#pragma once

// FH Transcribe: everything that is not real time - the source audio (recording or file), the analysis on a
// worker thread, the notes and their edits (undo), the preview render, MIDI files and the saved state.
// All functions run on the message thread unless noted.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Engine/Transcriber.h"
#include "Engine/Notes.h"
#include "Engine/MidiExport.h"

namespace transcribe
{
    /** Tempo and position of the host. ppq = position of the first source sample in quarter notes (< 0: unknown). */
    struct HostInfo
    {
        double bpm = 120.0;
        int numerator = 4, denominator = 4;
        double ppq = -1.0;
    };

    struct Settings
    {
        ExtractSettings extract;
        int key = -1;                   // -1 = auto, 0..11 = C..B
        Scale scale = Scale::off;
        int quantize = 0;               // index of quantizeSteps()
        bool pitchBend = false;
    };

    /** Grid steps of the quantize choice in quarter notes (index 0 = off). */
    double quantizeStepQuarters (int index);

    class Session : public juce::ChangeBroadcaster,
                    private juce::AsyncUpdater
    {
    public:
        Session();
        ~Session() override;

        std::function<Settings()> getSettings;      // current parameter values
        std::function<HostInfo()> getHost;          // current host tempo (grid when no source tempo is known)

        //--- source ---------------------------------------------------------------------------------
        bool loadFile (const juce::File&, juce::String& error);
        void setSource (juce::AudioBuffer<float>&& mono, double sampleRate, const juce::String& name, HostInfo atStart);
        /** Same, but analyses right away on the calling thread (demo state for screenshots). */
        void setSourceAndAnalyseNow (juce::AudioBuffer<float>&& mono, double sampleRate, const juce::String& name, HostInfo atStart);
        void clear();

        bool hasSource() const                          { return audio.getNumSamples() > 0; }
        double getDuration() const                      { return hasSource() ? audio.getNumSamples() / sourceRate : 0.0; }
        const juce::AudioBuffer<float>& getAudio() const { return audio; }
        double getSourceRate() const                    { return sourceRate; }
        const juce::String& getName() const             { return name; }
        const HostInfo& getSourceHost() const           { return sourceHost; }
        /** Peak per 10 ms of the source, for the waveform. */
        const std::vector<float>& getEnvelope() const   { return envelope; }
        static constexpr double envelopeSeconds = 0.01;

        static constexpr double maxSeconds = 600.0;      // recordings and files are cut after 10 minutes

        //--- analysis -------------------------------------------------------------------------------
        enum class Status { empty, analysing, ready, failed };
        Status getStatus() const                        { return status; }
        float getProgress() const                       { return progress.load(); }
        /** Time the last analysis took (seconds), for the status line and the report. */
        double getLastAnalysisSeconds() const           { return lastAnalysisSeconds; }

        //--- notes ----------------------------------------------------------------------------------
        const std::vector<Note>& getNotes() const       { return notes; }
        /** Replace the notes (an edit in the piano roll) - can be undone. */
        void editNotes (std::vector<Note> newNotes, const juce::String& actionName);
        juce::UndoManager& getUndoManager()             { return undo; }
        const juce::UndoManager& getUndoManager() const { return undo; }
        bool isEdited() const                           { return edited; }

        /** Parameters changed: detect the notes again from the stored analysis (debounced). */
        void settingsChanged()                          { if (! posterior.empty()) triggerAsyncUpdate(); }

        Key getDetectedKey() const                      { return detectedKey; }
        int getScaleRoot() const                        { return scaleRoot; }
        Scale getAppliedScale() const                   { return appliedScale; }

        //--- tempo and grid (seconds from the source start) ------------------------------------------
        HostInfo tempo() const;                         // tempo of the source, else of the host
        double beatSeconds() const                      { return 60.0 / tempo().bpm; }
        /** First grid line for a step in quarter notes (bar-aligned when the source was recorded with the host). */
        double gridOffset (double stepQuarters) const;
        double leadInSeconds() const;                   // from the bar start to the first sample

        //--- MIDI -----------------------------------------------------------------------------------
        MidiExportSettings exportSettings() const;
        bool exportMidi (const juce::File&) const;
        /** Writes the notes to a temporary .mid file for drag and drop (overwritten each time). */
        juce::File writeDragFile() const;
        juce::String suggestedMidiName() const;

        //--- preview --------------------------------------------------------------------------------
        struct Preview : juce::ReferenceCountedObject
        {
            using Ptr = juce::ReferenceCountedObjectPtr<Preview>;
            juce::AudioBuffer<float> original, synth;   // mono, same length, at 'rate'
            double rate = 44100.0;
        };
        /** Original + synth at the playback rate, rebuilt when notes, rate or pitch-bend setting change. */
        Preview::Ptr getPreview (double playbackRate);

        //--- state ----------------------------------------------------------------------------------
        std::unique_ptr<juce::XmlElement> toXml() const;
        void fromXml (const juce::XmlElement&);

    private:
        void handleAsyncUpdate() override;
        void startAnalysis();
        void analysisFinished (std::shared_ptr<Posteriorgram>, double seconds, int generation);
        void detectNotes (bool undoable);
        void applyNotes (std::vector<Note>, bool markEdited);
        void computeEnvelope();
        struct NotesAction;
        struct Worker;

        juce::AudioBuffer<float> audio;
        double sourceRate = 44100.0;
        juce::String name;
        HostInfo sourceHost;
        std::vector<float> envelope;
        mutable juce::MemoryBlock encodedAudio;   // FLAC of the source for the saved state (made once)

        Posteriorgram posterior;
        std::vector<Note> notes;
        bool edited = false, keepRestoredNotes = false;
        Key detectedKey;
        int scaleRoot = 0;
        Scale appliedScale = Scale::off;
        Settings lastSettings;

        Status status = Status::empty;
        std::atomic<float> progress { 0.0f };
        double lastAnalysisSeconds = 0.0;
        int generation = 0;
        std::unique_ptr<Worker> worker;

        juce::UndoManager undo;
        Preview::Ptr preview;
        int previewNotesVersion = -1, notesVersion = 0;
        bool previewBend = false;
        juce::AudioBuffer<float> resampledOriginal;
        double resampledRate = 0.0;

        JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
    };
}
