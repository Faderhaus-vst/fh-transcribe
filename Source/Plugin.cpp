#include "Plugin.h"
#include "Ui/ProEditor.h"
#include "Engine/DemoAudio.h"

using namespace juce;

namespace transcribe
{
    namespace
    {
        const char* analysisParams[] = { "sensitivity", "minLength", "lowNote", "highNote", "key", "scale", "quantize" };

        /** Note parameter 21..108 with names like the FL piano roll (C5 = 60). */
        std::unique_ptr<AudioParameterFloat> noteParam (const String& id, const String& name, int def)
        {
            return std::make_unique<pb::Translated<AudioParameterFloat>> (
                ParameterID { id, 1 }, name, NormalisableRange<float> (21.0f, 108.0f, 1.0f), (float) def,
                AudioParameterFloatAttributes()
                    .withStringFromValueFunction ([] (float v, int) { return noteName (roundToInt (v)); })
                    .withValueFromStringFunction ([] (const String& text)
                    {
                        const auto t = text.trim().toUpperCase();
                        for (int m = 21; m <= 108; ++m)
                            if (t == noteName (m).toUpperCase())
                                return (float) m;
                        return jlimit (21.0f, 108.0f, t.getFloatValue());
                    }));
        }
    }

    TranscribeProcessor::TranscribeProcessor()
        : pb::Processor (createLayout())
    {
        session.getSettings = [this] { return currentSettings(); };
        session.getHost = [this] { return hostInfo(); };
        session.addChangeListener (this);
        for (auto* id : analysisParams)
            params.addParameterListener (id, this);
        params.addParameterListener ("pitchBend", this);
    }

    TranscribeProcessor::~TranscribeProcessor()
    {
        stopTimer();
        for (auto* id : analysisParams)
            params.removeParameterListener (id, this);
        params.removeParameterListener ("pitchBend", this);
        session.removeChangeListener (this);
    }

    pb::Layout TranscribeProcessor::createLayout()
    {
        pb::Layout layout;
        layout.add (pb::percentParam ("sensitivity", "param.sensitivity", 0.5f));
        layout.add (pb::msParam ("minLength", "param.minLength", 10.0f, 1000.0f, 80.0f));
        layout.add (noteParam ("lowNote", "param.lowNote", 21));
        layout.add (noteParam ("highNote", "param.highNote", 108));

        StringArray keys { "choice.key.auto" };
        for (int pc = 0; pc < 12; ++pc)
            keys.add (pitchClassName (pc));
        layout.add (pb::choiceParam ("key", "param.key", keys, 0));
        layout.add (pb::choiceParam ("scale", "param.scale",
                                     { "choice.scale.off", "choice.scale.major", "choice.scale.minor",
                                       "choice.scale.majorPent", "choice.scale.minorPent" }, 0));
        layout.add (pb::choiceParam ("quantize", "param.quantize",
                                     { "choice.quantize.off", "1/4", "1/8", "1/16", "1/32", "1/8 T", "1/16 T" }, 0));
        layout.add (pb::boolParam ("pitchBend", "param.pitchBend", false));
        layout.add (pb::percentParam ("previewMix", "param.previewMix", 0.6f));
        return layout;
    }

    StringArray TranscribeProcessor::getEditorParameters() const { return {}; }   // eigener Editor (createEditor)

    // Akzent der Profi-Linie (palette.json): FH Transcribe
    Colour TranscribeProcessor::getPluginColour() const { return pb::pro::accentFor ("Transcribe").dark; }

    std::vector<pb::Preset> TranscribeProcessor::getFactoryPresets() const
    {
        return {
            { "preset.cat.instruments", "preset.piano",      { { "sensitivity", 50 }, { "minLength", 60 } } },
            { "preset.cat.instruments", "preset.chordsPads", { { "sensitivity", 40 }, { "minLength", 150 } } },
            { "Gitarre",                "preset.guitar",     { { "sensitivity", 55 }, { "minLength", 50 }, { "lowNote", 40 }, { "highNote", 88 } } },
            { "Gitarre",                "preset.guitarBends",{ { "sensitivity", 55 }, { "minLength", 50 }, { "lowNote", 40 }, { "highNote", 88 }, { "pitchBend", 1 } } },
            { "preset.cat.instruments", "preset.bass",       { { "sensitivity", 45 }, { "minLength", 80 }, { "lowNote", 28 }, { "highNote", 67 } } },
            { "Gesang",                 "preset.vocals",     { { "sensitivity", 45 }, { "minLength", 100 }, { "lowNote", 40 }, { "highNote", 84 }, { "pitchBend", 1 } } },
            { "Gesang",                 "preset.humming",    { { "sensitivity", 40 }, { "minLength", 120 }, { "lowNote", 40 }, { "highNote", 79 }, { "scale", 1 }, { "quantize", 3 } } },
            { "preset.cat.workflow",    "preset.fastLines",  { { "sensitivity", 60 }, { "minLength", 30 } } },
            { "preset.cat.workflow",    "preset.cleanIdea",  { { "sensitivity", 45 }, { "minLength", 90 }, { "scale", 1 }, { "quantize", 3 } } },
            { "preset.cat.workflow",    "preset.everything", { { "sensitivity", 80 }, { "minLength", 20 } } },
        };
    }

    // Editor-Bild ohne Host (PB_DEMO=1): Demo-Audio, sofort erkannt, Kante bei 3,4 s; PB_DEMO_VIEW=edit zeigt die Piano-Roll.
    AudioProcessorEditor* TranscribeProcessor::createEditor()
    {
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}) == "1" && ! session.hasSource())
        {
            const auto demoAudio = demo::render (44100.0);
            AudioBuffer<float> mono (1, (int) demoAudio.size());
            mono.copyFrom (0, 0, demoAudio.data(), (int) demoAudio.size());
            session.setSourceAndAnalyseNow (std::move (mono), 44100.0, "Demo", HostInfo { 120.0, 4, 4, 0.0 });
            setPreviewPosition (3.4);
        }
        return new ProEditor (*this);
    }

    Settings TranscribeProcessor::currentSettings() const
    {
        Settings s;
        s.extract.sensitivity = param ("sensitivity");
        s.extract.minLengthMs = param ("minLength");
        const int lo = roundToInt (param ("lowNote")), hi = roundToInt (param ("highNote"));
        s.extract.lowMidi = jmin (lo, hi);
        s.extract.highMidi = jmax (lo, hi);
        s.key = roundToInt (param ("key")) - 1;
        s.scale = (Scale) roundToInt (param ("scale"));
        s.quantize = roundToInt (param ("quantize"));
        s.pitchBend = param ("pitchBend") > 0.5f;
        return s;
    }

    HostInfo TranscribeProcessor::hostInfo() const
    {
        HostInfo h;
        h.bpm = hostBpm.load() > 0.0 ? hostBpm.load() : 120.0;
        h.numerator = hostNum.load();
        h.denominator = hostDen.load();
        h.ppq = -1.0;
        return h;
    }

    void TranscribeProcessor::parameterChanged (const String& id, float)
    {
        // may arrive on any thread: hand over to the message thread
        if (id == "pitchBend")
            MessageManager::callAsync ([safe = WeakReference<pb::Processor> (this)]
            {
                if (auto* p = dynamic_cast<TranscribeProcessor*> (safe.get()))
                    if (p->isPreviewing()) p->publishPreview();
            });
        else
            MessageManager::callAsync ([safe = WeakReference<pb::Processor> (this)]
            {
                if (auto* p = dynamic_cast<TranscribeProcessor*> (safe.get()))
                    p->session.settingsChanged();
            });
    }

    void TranscribeProcessor::changeListenerCallback (ChangeBroadcaster*)
    {
        if (isPreviewing())
            publishPreview();
    }

    //==============================================================================
    void TranscribeProcessor::prepareDsp (double newRate, int, int)
    {
        rate = newRate;
        blend.reset (newRate, 0.03);
        blend.setCurrentAndTargetValue (param ("previewMix"));
    }

    void TranscribeProcessor::processDsp (AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples(), channels = buffer.getNumChannels();

        // host tempo and position
        bool playing = false;
        double ppq = -1.0;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
            {
                if (auto bpm = pos->getBpm()) hostBpm = *bpm;
                if (auto sig = pos->getTimeSignature()) { hostNum = sig->numerator; hostDen = sig->denominator; }
                playing = pos->getIsPlaying();
                if (auto p = pos->getPpqPosition()) ppq = *p;
            }
        hostPlaying = playing;
        hostPpq = ppq;

        // recording: mono mix of the input into the pre-allocated chunks
        int state = recordState.load();
        if (state == armed)
        {
            written = 0;
            recordOverflow = false;
            recordBpm = hostBpm.load();
            recordPpq = playing ? ppq : -1.0;
            recordTrim = 0;
            recordNum = hostNum.load();
            recordDen = hostDen.load();
            recordState = state = recording;
        }
        if (state == recording)
        {
            // recording started before the host played: from the play start on, the MIDI lines up with the bars
            if (recordPpq.load() < 0.0 && playing && ppq >= 0.0)
            {
                recordTrim = written.load();
                recordPpq = ppq;
                if (hostBpm.load() > 0.0) recordBpm = hostBpm.load();
            }
            long long pos = written.load();
            const int available = allocatedChunks.load (std::memory_order_acquire);
            const float scale = 1.0f / (float) jmax (1, channels);
            for (int i = 0; i < n; ++i, ++pos)
            {
                const auto chunk = (int) (pos / chunkSize);
                if (chunk >= available || chunk >= maxChunks || pos >= (long long) (Session::maxSeconds * rate))
                {
                    recordOverflow = true;
                    recordState = stopping;
                    break;
                }
                float v = 0.0f;
                for (int ch = 0; ch < channels; ++ch)
                    v += buffer.getSample (ch, i);
                chunks[(size_t) chunk][(size_t) (pos % chunkSize)] = v * scale;
            }
            written.store (pos, std::memory_order_release);
        }

        // preview: replaces the input while it plays
        if (previewing.load())
        {
            const SpinLock::ScopedTryLockType lock (previewLock);
            if (lock.isLocked() && previewData != nullptr)
            {
                blend.setTargetValue (param ("previewMix"));
                auto pos = previewPos.load();
                const auto* orig = previewData->original.getReadPointer (0);
                const auto* synth = previewData->synth.getReadPointer (0);
                const long long length = previewData->original.getNumSamples();
                for (int i = 0; i < n; ++i, ++pos)
                {
                    const float b = blend.getNextValue();
                    const float v = pos < length ? (1.0f - b) * orig[pos] + b * synth[pos] : 0.0f;
                    for (int ch = 0; ch < channels; ++ch)
                        buffer.setSample (ch, i, v);
                }
                previewPos = pos;
                if (pos >= length)
                    previewing = false;
            }
            else
                buffer.clear();
        }
    }

    //==============================================================================
    void TranscribeProcessor::allocateChunksAhead (double seconds)
    {
        const auto needed = (long long) written.load() + (long long) (seconds * rate);
        while (allocatedChunks.load() < maxChunks && (long long) allocatedChunks.load() * chunkSize < needed)
        {
            const int i = allocatedChunks.load();
            if (chunks[(size_t) i] == nullptr)
                chunks[(size_t) i].reset (new float[chunkSize]);
            allocatedChunks.store (i + 1, std::memory_order_release);
        }
    }

    void TranscribeProcessor::startRecording()
    {
        if (isRecording())
            return;
        stopPreview();
        written = 0;
        allocateChunksAhead (8.0);
        recordState = armed;
        startTimerHz (20);
    }

    void TranscribeProcessor::stopRecording()
    {
        if (recordState.load() == armed)
        {
            recordState = idle;
            return;
        }
        if (recordState.load() == recording || recordState.load() == stopping)
        {
            recordState = idle;
            finishRecording();
        }
    }

    bool TranscribeProcessor::isRecording() const
    {
        const int s = recordState.load();
        return s == armed || s == recording;
    }

    double TranscribeProcessor::recordedSeconds() const
    {
        return recordState.load() == recording ? (double) written.load() / rate : 0.0;
    }

    void TranscribeProcessor::finishRecording()
    {
        // the audio thread no longer writes (state idle); samples [0, written) are complete
        const auto end = std::min<long long> (written.load (std::memory_order_acquire), (long long) allocatedChunks.load() * chunkSize);
        const auto first = std::max<long long> (0, std::min<long long> (end, recordTrim.load()));
        const auto total = (int) (end - first);
        if (total < (int) (0.2 * rate))
            return;   // too short to be meant

        AudioBuffer<float> mono (1, total);
        for (int done = 0; done < total;)
        {
            const long long src = first + done;
            const int chunk = (int) (src / chunkSize), offset = (int) (src % chunkSize);
            const int count = jmin (chunkSize - offset, total - done);
            mono.copyFrom (0, done, chunks[(size_t) chunk].get() + offset, count);
            done += count;
        }

        HostInfo h;
        h.bpm = recordBpm.load();
        h.numerator = recordNum.load();
        h.denominator = recordDen.load();
        h.ppq = recordPpq.load();
        session.setSource (std::move (mono), rate, Time::getCurrentTime().formatted ("%H-%M-%S"), h);
    }

    void TranscribeProcessor::timerCallback()
    {
        const int state = recordState.load();
        if (state == recording || state == armed)
            allocateChunksAhead (8.0);
        if (state == stopping)
        {
            recordState = idle;
            finishRecording();
        }

        // free old preview buffers once the audio thread surely no longer uses them
        const double now = Time::getMillisecondCounterHiRes();
        retired.erase (std::remove_if (retired.begin(), retired.end(), [now] (auto& r) { return now - r.second > 2000.0; }), retired.end());

        if (recordState.load() == idle && retired.empty())
            stopTimer();
    }

    //==============================================================================
    void TranscribeProcessor::publishPreview()
    {
        auto p = session.getPreview (rate);
        Session::Preview::Ptr old;
        {
            const SpinLock::ScopedLockType lock (previewLock);
            old = previewData;
            previewData = p;
        }
        if (old != nullptr && old != p)
        {
            retired.push_back ({ old, Time::getMillisecondCounterHiRes() });
            startTimerHz (20);
        }
    }

    void TranscribeProcessor::startPreview (double fromSeconds)
    {
        if (! session.hasSource() || isRecording())
            return;
        publishPreview();
        setPreviewPosition (fromSeconds >= session.getDuration() - 0.05 ? 0.0 : fromSeconds);
        previewing = true;
    }

    void TranscribeProcessor::stopPreview()
    {
        previewing = false;
    }

    double TranscribeProcessor::previewSeconds() const
    {
        return (double) previewPos.load() / rate;
    }

    void TranscribeProcessor::setPreviewPosition (double seconds)
    {
        previewPos = (long long) (jmax (0.0, seconds) * rate);
    }

    //==============================================================================
    void TranscribeProcessor::getStateInformation (MemoryBlock& dest)
    {
        MemoryBlock base;
        pb::Processor::getStateInformation (base);
        auto xml = getXmlFromBinary (base.getData(), (int) base.getSize());
        if (xml == nullptr)
        {
            dest = base;
            return;
        }
        while (auto* old = xml->getChildByName ("SESSION"))
            xml->removeChildElement (old, true);
        xml->addChildElement (session.toXml().release());
        copyXmlToBinary (*xml, dest);
    }

    void TranscribeProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        auto xml = getXmlFromBinary (data, sizeInBytes);
        if (xml == nullptr)
            return;

        // the session (audio + notes) is not part of the parameter tree
        std::shared_ptr<XmlElement> sessionXml;
        if (auto* s = xml->getChildByName ("SESSION"))
        {
            sessionXml = std::make_shared<XmlElement> (*s);
            xml->removeChildElement (s, true);
        }
        MemoryBlock rest;
        copyXmlToBinary (*xml, rest);
        pb::Processor::setStateInformation (rest.getData(), (int) rest.getSize());

        if (sessionXml != nullptr)
            MessageManager::callAsync ([safe = WeakReference<pb::Processor> (this), sessionXml]
            {
                if (auto* p = dynamic_cast<TranscribeProcessor*> (safe.get()))
                    p->session.fromXml (*sessionXml);
            });
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new transcribe::TranscribeProcessor(); }
