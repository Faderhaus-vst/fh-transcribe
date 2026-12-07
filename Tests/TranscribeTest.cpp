// Messprogramm für FH Transcribe: Notenerkennung an synthetischem Material, Modell gegen das Original,
// Tonart, Skala, Quantisierung, MIDI-Export, Laufzeit. Läuft vor jedem Release.
#include "Engine/BasicPitchModel.h"
#include "Engine/Transcriber.h"
#include "Engine/Notes.h"
#include "Engine/MidiExport.h"
#include "Engine/PreviewSynth.h"
#include "Engine/DemoAudio.h"
#include "TranscribeModelData.h"
#include "PbTest.h"
#include <chrono>

using namespace transcribe;

namespace
{
    constexpr double sr = 44100.0;

    struct Expected { int pitch; double start, length; float amp = 0.25f; };

    /** Instrument-like tone: 8 harmonics falling off, 5 ms attack, exponential decay, 30 ms release. */
    void addTone (std::vector<float>& x, const Expected& e)
    {
        const double hz = 440.0 * std::pow (2.0, (e.pitch - 69) / 12.0);
        const long s0 = (long) std::round (e.start * sr), n = (long) std::round (e.length * sr), rel = (long) (0.03 * sr);
        for (long i = 0; i < n + rel; ++i)
        {
            const long idx = s0 + i;
            if (idx < 0 || idx >= (long) x.size()) continue;
            const double t = (double) i / sr;
            double env = std::min (1.0, t / 0.005) * std::exp (-t / 1.6);
            if (i >= n) env *= 1.0 - (double) (i - n) / (double) rel;
            double v = 0.0;
            for (int h = 1; h <= 8 && hz * h < sr * 0.45; ++h)
                v += std::sin (juce::MathConstants<double>::twoPi * hz * h * t) / std::pow ((double) h, 1.3);
            x[(size_t) idx] += (float) (e.amp * env * v);
        }
    }

    std::vector<float> render (const std::vector<Expected>& notes, double seconds)
    {
        std::vector<float> x ((size_t) (seconds * sr), 0.0f);
        for (auto& e : notes) addTone (x, e);
        return x;
    }

    struct Score
    {
        int expected = 0, detected = 0, matched = 0;
        double meanOnsetMs = 0, maxOnsetMs = 0, meanSignedMs = 0;
        int extra = 0, missed = 0;
        juce::String details;
        float f1() const { return expected + detected == 0 ? 1.0f : 2.0f * matched / (float) (expected + detected); }
    };

    /** Match: same pitch, onset within 50 ms (mir_eval convention); onset error reported separately. */
    Score score (const std::vector<Expected>& truth, const std::vector<Note>& found)
    {
        Score s;
        s.expected = (int) truth.size();
        s.detected = (int) found.size();
        std::vector<bool> used (found.size(), false);
        for (auto& e : truth)
        {
            int best = -1;
            double bestErr = 0.05;
            for (size_t i = 0; i < found.size(); ++i)
                if (! used[i] && found[i].pitch == e.pitch && std::abs (found[i].start - e.start) <= bestErr)
                {
                    bestErr = std::abs (found[i].start - e.start);
                    best = (int) i;
                }
            if (best >= 0)
            {
                used[(size_t) best] = true;
                ++s.matched;
                const double err = (found[(size_t) best].start - e.start) * 1000.0;
                s.meanOnsetMs += std::abs (err);
                s.meanSignedMs += err;
                s.maxOnsetMs = std::max (s.maxOnsetMs, std::abs (err));
            }
            else
            {
                ++s.missed;
                s.details << " missing " << e.pitch << "@" << juce::String (e.start, 2);
            }
        }
        for (size_t i = 0; i < found.size(); ++i)
            if (! used[i])
            {
                ++s.extra;
                s.details << " extra " << found[i].pitch << "@" << juce::String (found[i].start, 2)
                          << "(" << juce::String (found[i].length(), 2) << "s)";
            }
        if (s.matched > 0) { s.meanOnsetMs /= s.matched; s.meanSignedMs /= s.matched; }
        return s;
    }

    juce::String describe (const Score& s)
    {
        return juce::String::formatted ("%d/%d erkannt, %d extra, F1 %.2f, Onset mittel %.1f ms (Vorzeichen %+.1f), max %.1f ms",
                                        s.matched, s.expected, s.extra, s.f1(), s.meanOnsetMs, s.meanSignedMs, s.maxOnsetMs)
             + s.details;
    }
}

int main()
{
    pbtest::Report r ("FH Transcribe");

    BasicPitchModel model;
    r.check (model.load (TranscribeModelData::basicpitchnmp_bin, (size_t) TranscribeModelData::basicpitchnmp_binSize),
             "Modellgewichte geladen (35699 Werte)");
    Transcriber transcriber (model);

    //--- 1. Unser Netz gegen das Original (onnxruntime, Tools/make_reference.py) --------------------------
    {
        juce::File ref (juce::String (PB_TRANSCRIBE_TEST_DATA) + "/reference-window.bin");
        juce::MemoryBlock mb;
        const bool haveRef = ref.loadFileAsData (mb) && mb.getSize() == 12 + 2 * 172 * 88 * 4;
        r.check (haveRef, "Referenzdatei des Originalmodells vorhanden");
        if (haveRef)
        {
            std::vector<float> x (ModelConstants::windowSamples);
            for (int i = 0; i < ModelConstants::windowSamples; ++i)
            {
                const double t = i / 22050.0, tp = juce::MathConstants<double>::twoPi;
                x[(size_t) i] = (float) (0.3 * std::sin (tp * 261.63 * t) + 0.2 * std::sin (tp * 329.63 * t) * (t > 0.5 ? 1 : 0)
                                         + 0.2 * std::sin (tp * 392.0 * t) * (t < 1.2 ? 1 : 0)
                                         + 0.15 * std::sin (tp * 110.0 * t) + 0.07 * std::sin (tp * 220.0 * t));
            }
            BasicPitchModel::Output out;
            const auto t0 = std::chrono::steady_clock::now();
            model.run (x.data(), out);
            const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
            const auto* refNote = reinterpret_cast<const float*> (static_cast<const char*> (mb.getData()) + 12);
            const auto* refOnset = refNote + 172 * 88;
            float maxNote = 0, maxOnset = 0;
            for (int i = 0; i < 172 * 88; ++i)
            {
                maxNote = std::max (maxNote, std::abs (out.note[(size_t) i] - refNote[i]));
                maxOnset = std::max (maxOnset, std::abs (out.onset[(size_t) i] - refOnset[i]));
            }
            r.check (maxNote < 0.01f && maxOnset < 0.01f,
                     juce::String::formatted ("Netz = Original: max. Abweichung Note %.5f, Onset %.5f (Grenze 0,01); ein Fenster %.0f ms",
                                              maxNote, maxOnset, ms));
        }
    }

    ExtractSettings defaults;
    auto analyse = [&] (const std::vector<float>& x, const ExtractSettings& es = ExtractSettings {})
    {
        const auto pg = transcriber.analyse (x.data(), x.size(), sr);
        auto notes = extractNotes (pg, es);
        if (juce::SystemStats::getEnvironmentVariable ("PB_TRANSCRIBE_DUMP", {}) == "1")
            for (auto& n : notes)
            {
                float amp = 0;
                const int f0 = (int) (n.start / Posteriorgram::frameSeconds), f1 = (int) (n.end / Posteriorgram::frameSeconds);
                for (int f = f0; f < f1; ++f) amp += pg.noteAt (f, n.pitch - 21);
                std::printf ("    %3d %6.3f %6.3f v%.2f amp%.2f\n", n.pitch, n.start, n.end, n.velocity, amp / std::max (1, f1 - f0));
            }
        return notes;
    };

    double onsetSum = 0, onsetMax = 0;
    int onsetCount = 0, totalExpected = 0, totalMatched = 0, totalDetected = 0;
    auto summary = [&] (const Score& s)
    {
        onsetSum += s.meanOnsetMs * s.matched;
        onsetCount += s.matched;
        onsetMax = std::max (onsetMax, s.maxOnsetMs);
        totalExpected += s.expected;
        totalMatched += s.matched;
        totalDetected += s.detected;
    };

    //--- 2. Einzelne Töne über den ganzen Bereich -------------------------------------------------------
    {
        std::vector<Expected> truth;
        double t = 0.3;
        for (int p : { 40, 45, 48, 52, 55, 60, 62, 64, 67, 69, 72, 76, 79, 84, 88 })
        {
            truth.push_back ({ p, t, 0.5 });
            t += 0.8;
        }
        const auto found = analyse (render (truth, t + 0.5));
        const auto s = score (truth, found);
        summary (s);
        r.check (s.matched == s.expected && s.extra == 0, "Einzeltöne E2-E6: " + describe (s));
    }

    //--- 3. Akkorde: C-Dur, F-Dur mit Bass, G7 ---------------------------------------------------------
    std::vector<Expected> chords;
    {
        for (int p : { 60, 64, 67 })      chords.push_back ({ p, 0.30, 1.4, 0.2f });
        for (int p : { 53, 65, 69, 72 })  chords.push_back ({ p, 2.00, 1.4, 0.18f });
        for (int p : { 55, 59, 62, 65 })  chords.push_back ({ p, 3.70, 1.2, 0.18f });
        for (int p : { 48, 60, 64, 67 })  chords.push_back ({ p, 5.20, 1.5, 0.18f });
        const auto found = analyse (render (chords, 7.2));
        const auto s = score (chords, found);
        summary (s);
        r.check (s.matched >= s.expected - 1 && s.extra <= 1, "Akkorde (C, F/A, G7, C): " + describe (s));

        const auto key = detectKey (found);
        r.check (key.root == 0 && ! key.minor, juce::String ("Tonart erkannt: ") + pitchClassName (key.root) + (key.minor ? " Moll" : " Dur"));
    }

    //--- 4. Melodie mit Pausen (100 BPM, Achtel = 0,3 s) ------------------------------------------------
    std::vector<Expected> melody;
    {
        const double e = 0.3;
        struct Step { int pitch; double beats, rest; };
        const Step steps[] = { { 67, 1, 0 }, { 69, 1, 0 }, { 71, 2, 1 }, { 72, 1, 0 }, { 71, 1, 0 }, { 69, 2, 2 },
                               { 67, 1, 0.5 }, { 64, 1, 0 }, { 62, 3, 1 }, { 60, 1, 0 }, { 62, 1, 0 }, { 64, 4, 0 } };
        double t = 0.4;
        for (auto& st : steps)
        {
            melody.push_back ({ st.pitch, t, st.beats * e * 0.92, 0.3f });
            t += (st.beats + st.rest) * e;
        }
        const auto found = analyse (render (melody, t + 0.6));
        const auto s = score (melody, found);
        summary (s);
        r.check (s.matched == s.expected && s.extra == 0, "Melodie mit Pausen: " + describe (s));

        // Notenlängen: Ende innerhalb von 80 ms
        double maxEndErr = 0, sumEndErr = 0;
        int n = 0;
        for (auto& m : melody)
            for (auto& f : found)
                if (f.pitch == m.pitch && std::abs (f.start - m.start) < 0.05)
                {
                    const double err = f.end - (m.start + m.length);
                    maxEndErr = std::max (maxEndErr, std::abs (err));
                    sumEndErr += err;
                    ++n;
                }
        r.check (maxEndErr < 0.08, juce::String::formatted ("Melodie: Notenende max. %.0f ms daneben, im Mittel %+.0f ms (Grenze 80)",
                                                            maxEndErr * 1000, n > 0 ? sumEndErr / n * 1000 : 0.0));
    }

    //--- 5. Demo: Akkorde + Melodie gleichzeitig, Vibrato auf langen Tönen -----------------------------
    {
        std::vector<Expected> truth;
        for (auto& ev : demo::score())
            truth.push_back ({ ev.pitch, ev.start, ev.length, ev.amp });
        const auto x = demo::render (sr);
        const auto found = analyse (x);
        const auto s = score (truth, found);
        if (juce::SystemStats::getEnvironmentVariable ("PB_TRANSCRIBE_DUMP", {}) == "1")
        {
            const auto pg = transcriber.analyse (x.data(), x.size(), sr);
            for (auto& n : found)
            {
                const int f = (int) std::round (n.start / Posteriorgram::frameSeconds), p = n.pitch - 21;
                bool real = false;
                for (auto& e : truth) real |= e.pitch == n.pitch && std::abs (e.start - n.start) < 0.05;
                float on = 0;
                for (int k = f - 2; k <= f + 2; ++k) if (k >= 0 && k < pg.frames) on = std::max (on, pg.onsetAt (k, p));
                std::printf ("    %s %3d %5.2f on %.2f  N-3 %.2f N-2 %.2f N0 %.2f N+3 %.2f  act %.2f lvl %.1f/%.1f\n", real ? "REAL " : "EXTRA", n.pitch, n.start, on,
                             f >= 3 ? pg.noteAt (f - 3, p) : 0.f, f >= 2 ? pg.noteAt (f - 2, p) : 0.f, pg.noteAt (f, p),
                             f + 3 < pg.frames ? pg.noteAt (f + 3, p) : 0.f, n.activation,
                             f >= 3 ? pg.levelDb[(size_t) f - 3] : 0.f, pg.levelDb[(size_t) std::min (pg.frames - 1, f + 2)]);
            }
        }
        summary (s);
        r.check (s.matched >= s.expected - 1 && s.extra <= 2, "Akkorde + Melodie mit Vibrato: " + describe (s));
    }

    //--- 5b. Tonwiederholungen: gleiche Tonhöhe direkt hintereinander (Neuanschlag muss erkannt werden) -----
    {
        std::vector<Expected> truth;
        for (int i = 0; i < 4; ++i) truth.push_back ({ 72, 0.3 + i * 0.5, 0.47, 0.25f });   // kurze Lücke
        for (int i = 0; i < 4; ++i) truth.push_back ({ 64, 2.5 + i * 0.4, 0.40, 0.25f });   // ganz ohne Lücke
        const auto found = analyse (render (truth, 4.6));
        const auto s = score (truth, found);
        summary (s);
        r.check (s.matched == s.expected && s.extra == 0, "Tonwiederholungen (mit/ohne Lücke): " + describe (s));
    }

    //--- 5c. Vibrato +-0,5 Halbtöne: eine Note, Pitch Bend folgt -------------------------------------
    {
        std::vector<float> x ((size_t) (2.5 * sr), 0.0f);
        const double hz = 440.0;
        double phase = 0.0;
        for (size_t i = (size_t) (0.3 * sr); i < (size_t) (2.1 * sr); ++i)
        {
            const double t = (double) i / sr - 0.3;
            const double semis = 0.5 * std::sin (juce::MathConstants<double>::twoPi * 5.0 * t) * std::min (1.0, t * 3.0);
            phase += juce::MathConstants<double>::twoPi * hz * std::pow (2.0, semis / 12.0) / sr;
            double v = 0;
            for (int h = 1; h <= 5; ++h) v += std::sin (phase * h) / (h * h);
            x[i] = (float) (0.3 * v * std::min (1.0, t / 0.01) * std::min (1.0, (1.8 - t) / 0.03));
        }
        const auto found = analyse (x);
        if (juce::SystemStats::getEnvironmentVariable ("PB_TRANSCRIBE_DUMP", {}) == "1")
            for (auto& n : found)
                std::printf ("    vib %d %.3f-%.3f act %.2f on %.2f bends %d\n", n.pitch, n.start, n.end, n.activation, n.onsetStrength, (int) n.bend.size());
        float lo = 0, hi = 0;
        if (found.size() == 1)
            for (double t = found[0].start + 0.5; t < found[0].end - 0.1; t += 0.005)
            {
                lo = std::min (lo, found[0].bendAt (t));
                hi = std::max (hi, found[0].bendAt (t));
            }
        r.check (found.size() == 1 && found[0].pitch == 69 && hi > 0.3f && hi < 0.7f && lo < -0.3f && lo > -0.7f,
                 juce::String::formatted ("Vibrato +-0,5 HT: %d Note(n), Bend gemessen %+.2f .. %+.2f HT", (int) found.size(), lo, hi));
    }

    //--- 5d. 48 kHz statt 44,1 kHz --------------------------------------------------------------------
    {
        std::vector<Expected> truth;
        for (int i = 0; i < 6; ++i) truth.push_back ({ 50 + i * 5, 0.3 + i * 0.6, 0.45 });
        std::vector<float> x ((size_t) (4.2 * 48000.0), 0.0f);
        for (auto& e : truth)
        {
            const double f = 440.0 * std::pow (2.0, (e.pitch - 69) / 12.0);
            for (size_t i = 0; i < (size_t) (e.length * 48000.0); ++i)
            {
                const double t = (double) i / 48000.0;
                double v = 0;
                for (int h = 1; h <= 6; ++h) v += std::sin (juce::MathConstants<double>::twoPi * f * h * t) / std::pow ((double) h, 1.3);
                x[(size_t) (e.start * 48000.0) + i] += (float) (0.25 * v * std::min (1.0, t / 0.005) * std::exp (-t / 1.6));
            }
        }
        const auto pg = transcriber.analyse (x.data(), x.size(), 48000.0);
        const auto notes48 = extractNotes (pg, defaults);
        const auto s = score (truth, notes48);
        if (juce::SystemStats::getEnvironmentVariable ("PB_TRANSCRIBE_DUMP", {}) == "1")
            for (auto& n : notes48)
            {
                double sum = 0; int c = 0;
                for (auto b : n.bend) { sum += b; ++c; }
                std::printf ("    static %d mean bend %+.3f\n", n.pitch, c ? sum / c : 0.0);
            }
        summary (s);
        r.check (s.matched == s.expected && s.extra == 0, "48 kHz Eingang: " + describe (s));

        double worst = 0.0;
        for (auto& n : notes48)
        {
            double sum = 0.0;
            for (auto b : n.bend) sum += b;
            if (! n.bend.empty()) worst = std::max (worst, std::abs (sum / (double) n.bend.size()));
        }
        r.check (worst < 0.1, juce::String::formatted ("Pitch Bend stimmt bei festen Tönen: max. mittlere Abweichung %.3f HT (Grenze 0,1)", worst));
    }

    r.check (onsetCount > 0 && onsetSum / onsetCount <= 10.0,
             juce::String::formatted ("Gesamt: %d/%d Noten richtig (Tonhöhe exakt), %d erkannt; Onset-Fehler mittel %.1f ms, max %.1f ms",
                                      totalMatched, totalExpected, totalDetected, onsetCount > 0 ? onsetSum / onsetCount : 0.0, onsetMax));

    //--- 6. Stille, Rauschen ----------------------------------------------------------------------------
    {
        std::vector<float> silence ((size_t) (3 * sr), 0.0f);
        r.check (analyse (silence).empty(), "Stille: keine Noten");

        juce::Random rng (7);
        std::vector<float> hiss ((size_t) (3 * sr));
        for (auto& v : hiss) v = (rng.nextFloat() * 2 - 1) * 1.0e-5f;   // -100 dBFS Rauschen
        r.check (analyse (hiss).empty(), "Leises Rauschen (-100 dBFS): keine Noten");
    }

    //--- 7. Regler: Tonbereich, Mindestlänge, Empfindlichkeit -----------------------------------------
    {
        const auto x = render (chords, 7.2);
        const auto pg = transcriber.analyse (x.data(), x.size(), sr);
        ExtractSettings es;
        es.lowMidi = 58;
        bool allAbove = true;
        for (auto& n : extractNotes (pg, es)) allAbove &= n.pitch >= 58;
        r.check (allAbove, "Tonbereich ab A#3: keine Basstöne");

        es = {};
        es.minLengthMs = 2000;
        r.check (extractNotes (pg, es).empty(), "Mindestlänge 2 s: keine Noten (alle kürzer)");

        es = {};
        es.sensitivity = 0.0f;
        const auto few = extractNotes (pg, es).size();
        es.sensitivity = 1.0f;
        const auto many = extractNotes (pg, es).size();
        r.check (many >= few, juce::String::formatted ("Empfindlichkeit: 0 %% -> %d Noten, 100 %% -> %d Noten", (int) few, (int) many));
    }

    //--- 8. Skala und Quantisierung ---------------------------------------------------------------------
    {
        std::vector<Note> notes { { 61, 0.0, 0.5 }, { 64, 0.52, 1.0 }, { 66, 1.13, 1.4 } };   // C#, E, F#
        snapToScale (notes, 0, Scale::major, nullptr);
        r.check (notes[0].pitch == 60 && notes[1].pitch == 64 && notes[2].pitch == 65, "Skala C-Dur: C# -> C, E bleibt, F# -> F");

        const Key am { 9, true, 1.0f };
        r.check (rootForScale (am, Scale::major) == 0 && rootForScale (am, Scale::minor) == 9, "a-Moll erkannt: Dur-Skala = C, Moll-Skala = A");

        std::vector<Note> q { { 60, 0.27, 0.49 }, { 62, 0.61, 0.66 } };
        quantize (q, 0.25, 0.0);   // 1/16 bei 60 BPM
        r.check (std::abs (q[0].start - 0.25) < 1e-9 && std::abs (q[0].end - 0.5) < 1e-9
                 && std::abs (q[1].start - 0.5) < 1e-9 && std::abs (q[1].end - 0.75) < 1e-9,
                 "Quantisieren: Start/Ende aufs Raster, mindestens ein Schritt");

        std::vector<Note> o { { 60, 0.12, 0.40 } };
        quantize (o, 0.25, 0.1);   // Raster beginnt 0,1 s nach dem Anfang
        r.check (std::abs (o[0].start - 0.1) < 1e-9 && std::abs (o[0].end - 0.35) < 1e-9, "Quantisieren mit Rasterversatz");
    }

    //--- 9. MIDI-Export ---------------------------------------------------------------------------------
    {
        std::vector<Note> notes { { 60, 0.0, 0.5, 1.0f }, { 64, 0.5, 1.0, 0.5f }, { 67, 0.5, 1.5, 0.25f } };
        notes[2].bend = { 0.0f, 0.25f, 0.5f, 0.5f };
        notes[2].bendOrigin = 0.5;
        MidiExportSettings ms;
        ms.bpm = 120;
        ms.pitchBend = true;
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pb-transcribe-test.mid");
        const bool written = writeMidiFile (notes, ms, f);
        juce::MidiFile back;
        juce::FileInputStream in (f);
        const bool read = written && in.openedOk() && back.readFrom (in);
        int ons = 0, bends = 0;
        bool timesOk = false, channelsOk = false;
        if (read && back.getNumTracks() == 1)
        {
            int ch64 = 0, ch67 = 0;
            for (auto* ev : *back.getTrack (0))
            {
                auto& m = ev->message;
                if (m.isNoteOn())
                {
                    ++ons;
                    if (m.getNoteNumber() == 64) { ch64 = m.getChannel(); timesOk = std::abs (m.getTimeStamp() - 960.0) < 0.5; }
                    if (m.getNoteNumber() == 67) ch67 = m.getChannel();
                }
                if (m.isPitchWheel()) ++bends;
            }
            channelsOk = ch64 != ch67;
        }
        f.deleteFile();
        r.check (read && ons == 3 && timesOk, "MIDI-Datei: 3 Noten, 0,5 s bei 120 BPM = 960 Ticks");
        r.check (bends >= 3 && channelsOk, juce::String::formatted ("MIDI mit Pitch Bend: %d Bend-Ereignisse, überlappende Noten auf eigenen Kanälen", bends));

        const auto preview = renderPreview (notes, 48000, 48000 * 2, true);
        float peak = 0;
        bool finite = true;
        for (auto v : preview) { peak = std::max (peak, std::abs (v)); finite &= std::isfinite (v); }
        r.check (finite && peak > 0.05f && peak <= 1.0f, juce::String::formatted ("Vorhör-Synth: Spitze %.2f, kein Clipping", peak));
    }

    //--- 10. Laufzeit: eine Minute polyphones Material ---------------------------------------------------
    {
        std::vector<Expected> minute;
        for (double t = 0.0; t < 60.0; t += 7.2)
            for (auto e : chords) { e.start += t; minute.push_back (e); }
        for (double t = 3.0; t < 60.0; t += 6.0)
            for (auto e : melody) { e.start = e.start * 0.5 + t; e.length *= 0.5; e.pitch += 12; minute.push_back (e); }
        const auto x = render (minute, 60.0);
        const auto t0 = std::chrono::steady_clock::now();
        const auto pg = transcriber.analyse (x.data(), x.size(), sr);
        const auto t1 = std::chrono::steady_clock::now();
        const auto notes = extractNotes (pg, defaults);
        const auto t2 = std::chrono::steady_clock::now();
        const auto pgSingle = transcriber.analyse (x.data(), x.size(), sr, {}, nullptr, 1);
        const auto t3 = std::chrono::steady_clock::now();
        const double analysis = std::chrono::duration<double> (t1 - t0).count();
        const double extraction = std::chrono::duration<double, std::milli> (t2 - t1).count();
        const double single = std::chrono::duration<double> (t3 - t2).count();
        r.check (analysis < 20.0 && pgSingle.frames == pg.frames,
                 juce::String::formatted ("Laufzeit je Minute Audio: %.2f s (alle Kerne), %.2f s (1 Kern); Noten aus dem Ergebnis: %.0f ms (%d Noten)",
                                          analysis, single, extraction, (int) notes.size()));
    }

    return r.finish();
}
