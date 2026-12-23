#include "Session.h"
#include "Engine/Resample.h"
#include "Engine/PreviewSynth.h"
#include "TranscribeModelData.h"

using namespace juce;

namespace transcribe
{
    namespace
    {
        /** One model for all instances (read-only after loading). */
        struct SharedModel
        {
            SharedModel() { model.load (TranscribeModelData::basicpitchnmp_bin, (size_t) TranscribeModelData::basicpitchnmp_binSize); }
            BasicPitchModel model;
        };

        String encodeFloats (const std::vector<float>& v)
        {
            return v.empty() ? String() : Base64::toBase64 (v.data(), v.size() * sizeof (float));
        }

        std::vector<float> decodeFloats (const String& s)
        {
            MemoryOutputStream out;
            if (s.isEmpty() || ! Base64::convertFromBase64 (out, s))
                return {};
            std::vector<float> v (out.getDataSize() / sizeof (float));
            std::memcpy (v.data(), out.getData(), v.size() * sizeof (float));
            return v;
        }
    }

    double quantizeStepQuarters (int index)
    {
        // Off, 1/4, 1/8, 1/16, 1/32, 1/8 T, 1/16 T
        static const double steps[] = { 0.0, 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
        return steps[jlimit (0, 6, index)];
    }

    //==============================================================================
    struct Session::Worker : public Thread
    {
        Worker (Session& s, std::vector<float> mono, double rate, int gen)
            : Thread ("FH Transcribe analysis"), session (&s), audio (std::move (mono)), sampleRate (rate), generation (gen),
              progress (&s.progress)
        {
        }

        ~Worker() override
        {
            cancel = true;
            stopThread (10000);
        }

        void run() override
        {
            const auto t0 = Time::getMillisecondCounterHiRes();
            Transcriber transcriber (model->model);
            auto result = std::make_shared<Posteriorgram> (
                transcriber.analyse (audio.data(), audio.size(), sampleRate, [this] (float p) { progress->store (p); }, &cancel));
            if (cancel)
                return;
            const double seconds = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            MessageManager::callAsync ([safe = session, result, seconds, gen = generation]
            {
                if (auto* s = safe.get())
                    s->analysisFinished (result, seconds, gen);
            });
        }

        WeakReference<Session> session;
        std::vector<float> audio;
        double sampleRate;
        int generation;
        std::atomic<float>* progress;
        std::atomic<bool> cancel { false };
        SharedResourcePointer<SharedModel> model;
    };

    //==============================================================================
    struct Session::NotesAction : public UndoableAction
    {
        NotesAction (Session& s, std::vector<Note> b, bool be, std::vector<Note> a, bool ae)
            : session (s), before (std::move (b)), after (std::move (a)), beforeEdited (be), afterEdited (ae) {}

        bool perform() override { session.applyNotes (after, afterEdited); return true; }
        bool undo() override    { session.applyNotes (before, beforeEdited); return true; }
        int getSizeInUnits() override { return (int) ((before.size() + after.size()) * sizeof (Note)) + 1; }

        Session& session;
        std::vector<Note> before, after;
        bool beforeEdited, afterEdited;
    };

    //==============================================================================
    Session::Session()
    {
        undo.setMaxNumberOfStoredUnits (8 * 1024 * 1024, 30);
    }

    Session::~Session()
    {
        worker.reset();
        cancelPendingUpdate();
        masterReference.clear();
    }

    bool Session::loadFile (const File& file, String& error)
    {
        AudioFormatManager formats;
        formats.registerBasicFormats();   // WAV, AIFF, FLAC, Ogg, MP3 (JUCE_USE_MP3AUDIOFORMAT), Windows Media
        std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        {
            error = "status.cannotRead";
            return false;
        }

        const auto length = (int) std::min<int64> (reader->lengthInSamples, (int64) (maxSeconds * reader->sampleRate));
        AudioBuffer<float> buffer ((int) jmax (1u, reader->numChannels), length);
        reader->read (&buffer, 0, length, 0, true, true);

        AudioBuffer<float> mono (1, length);
        mono.clear();
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            mono.addFrom (0, 0, buffer, ch, 0, length, 1.0f / (float) buffer.getNumChannels());

        setSource (std::move (mono), reader->sampleRate, file.getFileNameWithoutExtension(), HostInfo { -1.0, 4, 4, -1.0 });
        return true;
    }

    void Session::setSource (AudioBuffer<float>&& mono, double rate, const String& newName, HostInfo atStart)
    {
        worker.reset();
        audio = std::move (mono);
        sourceRate = rate;
        name = newName;
        sourceHost = atStart;
        encodedAudio.reset();
        resampledOriginal.setSize (0, 0);
        resampledRate = 0.0;
        posterior = {};
        notes.clear();
        edited = false;
        keepRestoredNotes = false;
        ++notesVersion;
        undo.clearUndoHistory();
        computeEnvelope();
        startAnalysis();
    }

    void Session::setSourceAndAnalyseNow (AudioBuffer<float>&& mono, double rate, const String& newName, HostInfo atStart)
    {
        setSource (std::move (mono), rate, newName, atStart);
        worker.reset();
        SharedResourcePointer<SharedModel> model;
        Transcriber transcriber (model->model);
        const auto t0 = Time::getMillisecondCounterHiRes();
        auto result = std::make_shared<Posteriorgram> (transcriber.analyse (audio.getReadPointer (0), (size_t) audio.getNumSamples(), sourceRate));
        analysisFinished (result, (Time::getMillisecondCounterHiRes() - t0) / 1000.0, generation);
    }

    void Session::clear()
    {
        worker.reset();
        audio.setSize (0, 0);
        name.clear();
        sourceHost = {};
        envelope.clear();
        encodedAudio.reset();
        resampledOriginal.setSize (0, 0);
        resampledRate = 0.0;
        posterior = {};
        notes.clear();
        edited = false;
        keepRestoredNotes = false;
        ++notesVersion;
        undo.clearUndoHistory();
        status = Status::empty;
        sendChangeMessage();
    }

    void Session::computeEnvelope()
    {
        envelope.clear();
        if (! hasSource())
            return;
        const int block = jmax (1, (int) (envelopeSeconds * sourceRate));
        const auto* x = audio.getReadPointer (0);
        for (int i = 0; i < audio.getNumSamples(); i += block)
        {
            float peak = 0.0f;
            for (int j = i; j < jmin (i + block, audio.getNumSamples()); ++j)
                peak = jmax (peak, std::abs (x[j]));
            envelope.push_back (peak);
        }
    }

    //==============================================================================
    void Session::startAnalysis()
    {
        worker.reset();
        if (! hasSource())
        {
            status = Status::empty;
            sendChangeMessage();
            return;
        }
        status = Status::analysing;
        progress = 0.0f;
        ++generation;
        std::vector<float> mono (audio.getReadPointer (0), audio.getReadPointer (0) + audio.getNumSamples());
        worker = std::make_unique<Worker> (*this, std::move (mono), sourceRate, generation);
        worker->startThread (Thread::Priority::normal);
        sendChangeMessage();
    }

    void Session::analysisFinished (std::shared_ptr<Posteriorgram> result, double seconds, int gen)
    {
        if (gen != generation)
            return;
        worker.reset();
        lastAnalysisSeconds = seconds;
        if (result == nullptr || result->empty())
        {
            status = Status::failed;
            sendChangeMessage();
            return;
        }
        posterior = std::move (*result);
        status = Status::ready;

        if (keepRestoredNotes)
        {
            // notes came from the saved project: keep them (and their edits), only learn the key again
            keepRestoredNotes = false;
            lastSettings = getSettings ? getSettings() : Settings {};
            detectedKey = detectKey (extractNotes (posterior, lastSettings.extract));
            scaleRoot = lastSettings.key >= 0 ? lastSettings.key : rootForScale (detectedKey, lastSettings.scale);
            appliedScale = lastSettings.scale;
            sendChangeMessage();
            return;
        }
        detectNotes (false);
    }

    void Session::handleAsyncUpdate()
    {
        if (! posterior.empty())
            detectNotes (true);
    }

    void Session::detectNotes (bool undoable)
    {
        const auto s = getSettings ? getSettings() : Settings {};
        lastSettings = s;

        auto found = extractNotes (posterior, s.extract);
        detectedKey = detectKey (found);
        scaleRoot = s.key >= 0 ? s.key : rootForScale (detectedKey, s.scale);
        appliedScale = s.scale;
        snapToScale (found, scaleRoot, s.scale, &posterior);

        const double step = quantizeStepQuarters (s.quantize);
        if (step > 0.0)
            quantize (found, step * beatSeconds(), gridOffset (step));

        if (undoable && (edited || ! notes.empty()))
        {
            undo.beginNewTransaction ("detect");
            undo.perform (new NotesAction (*this, notes, edited, std::move (found), false));
        }
        else
            applyNotes (std::move (found), false);
    }

    void Session::applyNotes (std::vector<Note> n, bool markEdited)
    {
        notes = std::move (n);
        edited = markEdited;
        ++notesVersion;
        sendChangeMessage();
    }

    void Session::editNotes (std::vector<Note> newNotes, const String& actionName)
    {
        undo.beginNewTransaction (actionName);
        undo.perform (new NotesAction (*this, notes, edited, std::move (newNotes), true));
    }

    //==============================================================================
    HostInfo Session::tempo() const
    {
        if (sourceHost.bpm > 0.0)
            return sourceHost;
        auto h = getHost ? getHost() : HostInfo {};
        h.ppq = -1.0;
        if (h.bpm <= 0.0) h.bpm = 120.0;
        return h;
    }

    double Session::gridOffset (double stepQuarters) const
    {
        const auto t = tempo();
        if (t.ppq < 0.0 || stepQuarters <= 0.0)
            return 0.0;
        const double toNext = std::fmod (stepQuarters - std::fmod (t.ppq, stepQuarters), stepQuarters);
        return toNext * 60.0 / t.bpm;
    }

    double Session::leadInSeconds() const
    {
        const auto t = tempo();
        if (t.ppq < 0.0)
            return 0.0;
        const double bar = t.numerator * 4.0 / jmax (1, t.denominator);
        return std::fmod (t.ppq, bar) * 60.0 / t.bpm;
    }

    MidiExportSettings Session::exportSettings() const
    {
        const auto t = tempo();
        MidiExportSettings m;
        m.bpm = t.bpm;
        m.numerator = t.numerator;
        m.denominator = t.denominator;
        m.pitchBend = getSettings ? getSettings().pitchBend : false;
        m.leadInSeconds = leadInSeconds();
        m.trackName = name.isNotEmpty() ? name : String ("FH Transcribe");
        return m;
    }

    bool Session::exportMidi (const File& f) const
    {
        return writeMidiFile (notes, exportSettings(), f);
    }

    String Session::suggestedMidiName() const
    {
        return File::createLegalFileName (name.isNotEmpty() ? name : String ("FH Transcribe")) + ".mid";
    }

    File Session::writeDragFile() const
    {
        auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("FH Transcribe");
        dir.createDirectory();
        auto f = dir.getChildFile (suggestedMidiName());
        return exportMidi (f) ? f : File();
    }

    //==============================================================================
    Session::Preview::Ptr Session::getPreview (double rate)
    {
        if (! hasSource() || rate <= 0.0)
            return nullptr;

        const bool bend = getSettings ? getSettings().pitchBend : false;
        if (preview != nullptr && previewNotesVersion == notesVersion && preview->rate == rate && previewBend == bend)
            return preview;

        if (resampledRate != rate || resampledOriginal.getNumSamples() == 0)
        {
            const auto r = resample (audio.getReadPointer (0), (size_t) audio.getNumSamples(), sourceRate, rate);
            resampledOriginal.setSize (1, jmax (1, (int) r.size()));
            resampledOriginal.clear();
            resampledOriginal.copyFrom (0, 0, r.data(), (int) r.size());
            resampledRate = rate;
        }

        Preview::Ptr p = new Preview();
        p->rate = rate;
        p->original.makeCopyOf (resampledOriginal);
        const auto synth = renderPreview (notes, rate, (size_t) resampledOriginal.getNumSamples(), bend);
        p->synth.setSize (1, (int) synth.size());
        p->synth.copyFrom (0, 0, synth.data(), (int) synth.size());

        preview = p;
        previewNotesVersion = notesVersion;
        previewBend = bend;
        return preview;
    }

    //==============================================================================
    std::unique_ptr<XmlElement> Session::toXml() const
    {
        auto xml = std::make_unique<XmlElement> ("SESSION");
        if (! hasSource())
            return xml;

        xml->setAttribute ("name", name);
        xml->setAttribute ("bpm", sourceHost.bpm);
        xml->setAttribute ("num", sourceHost.numerator);
        xml->setAttribute ("den", sourceHost.denominator);
        xml->setAttribute ("ppq", sourceHost.ppq);
        xml->setAttribute ("edited", edited);

        auto* n = xml->createNewChildElement ("NOTES");
        for (auto& note : notes)
        {
            auto* e = n->createNewChildElement ("N");
            e->setAttribute ("p", note.pitch);
            e->setAttribute ("s", note.start);
            e->setAttribute ("e", note.end);
            e->setAttribute ("v", note.velocity);
            e->setAttribute ("a", note.activation);
            if (! note.bend.empty())
            {
                e->setAttribute ("bo", note.bendOrigin);
                e->setAttribute ("b", encodeFloats (note.bend));
            }
        }

        // source audio as 16-bit FLAC (encoded once per source)
        if (encodedAudio.isEmpty())
        {
            std::unique_ptr<OutputStream> out = std::make_unique<MemoryOutputStream> (encodedAudio, false);
            FlacAudioFormat flac;
            auto writer = flac.createWriterFor (out, AudioFormatWriterOptions().withSampleRate (sourceRate).withNumChannels (1)
                                                         .withBitsPerSample (16).withQualityOptionIndex (5));
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }
        auto* a = xml->createNewChildElement ("AUDIO");
        a->setAttribute ("rate", sourceRate);
        a->addTextElement (Base64::toBase64 (encodedAudio.getData(), encodedAudio.getSize()));
        return xml;
    }

    void Session::fromXml (const XmlElement& xml)
    {
        const auto* a = xml.getChildByName ("AUDIO");
        if (a == nullptr)
        {
            clear();
            return;
        }

        MemoryOutputStream flacData;
        if (! Base64::convertFromBase64 (flacData, a->getAllSubText().trim()))
            return;
        auto block = flacData.getMemoryBlock();

        FlacAudioFormat flac;
        std::unique_ptr<AudioFormatReader> reader (flac.createReaderFor (new MemoryInputStream (block, true), true));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return;

        AudioBuffer<float> mono (1, (int) reader->lengthInSamples);
        reader->read (&mono, 0, mono.getNumSamples(), 0, true, false);
        const double rate = a->getDoubleAttribute ("rate", reader->sampleRate);
        reader.reset();

        HostInfo h;
        h.bpm = xml.getDoubleAttribute ("bpm", -1.0);
        h.numerator = xml.getIntAttribute ("num", 4);
        h.denominator = xml.getIntAttribute ("den", 4);
        h.ppq = xml.getDoubleAttribute ("ppq", -1.0);

        std::vector<Note> restored;
        if (auto* n = xml.getChildByName ("NOTES"))
            for (auto* e : n->getChildWithTagNameIterator ("N"))
            {
                Note note;
                note.pitch = e->getIntAttribute ("p", 60);
                note.start = e->getDoubleAttribute ("s");
                note.end = e->getDoubleAttribute ("e");
                note.velocity = (float) e->getDoubleAttribute ("v", 0.8);
                note.activation = (float) e->getDoubleAttribute ("a", 1.0);
                note.bendOrigin = e->getDoubleAttribute ("bo", note.start);
                note.bend = decodeFloats (e->getStringAttribute ("b"));
                restored.push_back (std::move (note));
            }

        setSource (std::move (mono), rate, xml.getStringAttribute ("name"), h);
        encodedAudio = block;
        notes = std::move (restored);
        edited = xml.getBoolAttribute ("edited");
        keepRestoredNotes = true;
        ++notesVersion;
        sendChangeMessage();
    }
}
