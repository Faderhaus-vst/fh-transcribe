#pragma once

// FH Transcribe im Look der FH Profi-Linie, Sonderstil "Prisma" (kit/FhPro.h). Vorlage: profi-linie-handoff, Abschnitt
// "FH Transcribe", mockups/quelle/Transcribe.dc.html (Maße in Design-Pixeln des Inhalts 960 x 520).
//
//   Anzeige  Audio fließt von links in die Prisma-Kante (x = 480) und kommt rechts als MIDI-Noten heraus. Die Kante ist
//            die Abspielposition der Quelle (Aufnahme oder Datei): links das, was gleich kommt (Wellenform, Nebel auf
//            der Tonhöhe der kommenden Noten), rechts die erkannten Noten, die Zeit läuft nach rechts weg.
//            Waagerecht ziehen / Mausrad = Position, Audiodateien hineinziehen. Werkzeugleiste in der Kopfzeile der
//            Anzeige: Aufnehmen, Abspielen, Öffnen | Prisma/Bearbeiten, Löschen. "Bearbeiten" zeigt die Piano-Roll
//            (Noten verschieben, Länge, neu/löschen) im FH-Look.
//   Konsole  Sensitivity (Ring), Min Length, Key, Scale, Note Range (88 Tasten, zwei Griffe = Lowest/Highest Note),
//            Quantize, PITCH BEND, Preview Mix, MIDI-Clip-Karte (ziehen = MIDI in die DAW, Klick = exportieren)

#include "FhPro.h"
#include "PianoRoll.h"

namespace transcribe
{
    namespace pro = pb::pro;
    using juce::Colour;
    using juce::Point;
    using juce::Rectangle;

    inline bool isBlackKey (int n)   { const int pc = ((n % 12) + 12) % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }

    inline juce::String clockText (double seconds)
    {
        const int s = (int) seconds;
        return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }

    //==============================================================================
    /** Kleiner Knopf der Werkzeugleiste (20 hoch, Text 9,5/700 Großbuchstaben, optional Punkt/Symbol). */
    class ToolButton : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        enum class Icon { none, dot, play, stop };
        std::function<void()> onClick;
        juce::String textKey;
        Icon icon = Icon::none;
        bool on = false;

        float preferredWidth() const
        {
            return 10.0f + (icon != Icon::none ? 12.0f : 0.0f) + pro::textWidth (font(), pro::upper (pb::tr (textKey))) + 10.0f;
        }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool enabled = isEnabled();
            if (on)
            {
                g.setColour (look.A (look.dark ? 0.16f : 0.12f));
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            }
            else if (enabled && isMouseOver())
            {
                g.setColour (T.ctrl);
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            }
            g.setColour (on ? look.acc() : T.line2);
            g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
            const auto ink = ! enabled ? T.faint.withAlpha (0.6f) : on ? (look.dark ? look.acc() : T.text) : T.muted;
            float x = 10.0f;
            const float cy = r.getCentreY();
            if (icon == Icon::dot)
            {
                g.setColour (on ? Colour (0xffff5b4f) : (enabled ? Colour (0xffe5484d) : ink));
                g.fillEllipse (Rectangle<float> (7.0f, 7.0f).withCentre ({ x + 3.5f, cy }));
                x += 12.0f;
            }
            else if (icon == Icon::play)
            {
                juce::Path p;
                p.addTriangle (x, cy - 4.0f, x, cy + 4.0f, x + 7.0f, cy);
                g.setColour (ink);
                g.fillPath (p);
                x += 12.0f;
            }
            else if (icon == Icon::stop)
            {
                g.setColour (ink);
                g.fillRoundedRectangle (Rectangle<float> (x, cy - 3.5f, 7.0f, 7.0f), 1.0f);
                x += 12.0f;
            }
            pro::drawText (g, pro::upper (pb::tr (textKey)), { x, 0.0f, (float) getWidth() - x - 6.0f, (float) getHeight() }, font(), ink,
                           juce::Justification::centredLeft);
        }

        void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
        void mouseExit (const juce::MouseEvent&) override   { repaint(); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mouseWasClicked() && isEnabled() && onClick)
                onClick();
        }

    private:
        static juce::Font font()   { return pro::font (9.5f, pro::Weight::bold, 0.12f); }
    };

    //==============================================================================
    /** Prisma-Anzeige (Kasten 16, 14, 928 x 316, Kante bei x = 480). */
    class Prism : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Prism (TranscribeProcessor& p) : proc (p), session (p.session) {}

        static constexpr float edgeX = 480.0f, pxPerSecond = 86.0f, left = 28.0f, right = 910.0f, top = 44.0f, rowsH = 270.0f;

        /** Position der Kante in Sekunden der Quelle. */
        double now() const   { return proc.previewSeconds(); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const auto& notes = session.getNotes();
            const double t = now();
            const float se = proc.params.getRawParameterValue ("sensitivity")->load();

            // Kasten der Anzeige
            const auto panel = Rectangle<float> (16.0f, 14.0f, 928.0f, 316.0f);
            g.setColour (look.dark ? Colour (10, 12, 14).withAlpha (0.55f) : juce::Colours::white.withAlpha (0.75f));
            g.fillRoundedRectangle (panel, 12.0f);
            g.setColour (T.line2);
            g.drawRoundedRectangle (panel.reduced (0.5f), 12.0f, 1.0f);
            if (editing)
            {
                drawCaptions (g, look);
                return;
            }

            // Notenzeilen: 25 Töne um die Mitte der erkannten Noten
            int lo = 48, hi = 72;
            if (! notes.empty())
            {
                std::vector<int> pitches;
                for (auto& n : notes) pitches.push_back (n.pitch);
                std::nth_element (pitches.begin(), pitches.begin() + (long) pitches.size() / 2, pitches.end());
                const int mid = pitches[pitches.size() / 2];
                lo = juce::jlimit (21, 84, mid - 12);
                hi = lo + 24;
            }
            const float rowH = rowsH / (float) (hi - lo + 1);
            const auto ny = [&] (int n) { return top + ((float) (hi - n) + 0.5f) * rowH; };
            const auto xPast = [&] (double s) { return edgeX + (float) (t - s) * pxPerSecond; };
            const auto xFuture = [&] (double s) { return edgeX - (float) (s - t) * pxPerSecond; };

            // rechts: Notenzeilen (schwarze Tasten dunkler, C heller)
            for (int n = lo; n <= hi; ++n)
            {
                const bool c = ((n % 12) + 12) % 12 == 0;
                if (! isBlackKey (n) && ! c)
                    continue;
                g.setColour (isBlackKey (n) ? (look.dark ? juce::Colours::black.withAlpha (0.22f) : juce::Colours::black.withAlpha (0.035f))
                                            : (look.dark ? juce::Colours::white.withAlpha (0.05f) : juce::Colours::white.withAlpha (0.9f)));
                g.fillRect (Rectangle<float> (edgeX + 12.0f, ny (n) - rowH * 0.5f, right - edgeX - 12.0f, rowH));
            }

            // Raster: Quantize-Schritt (sonst Schläge), Takte kräftiger
            if (session.hasSource())
            {
                const int q = juce::roundToInt (proc.params.getRawParameterValue ("quantize")->load());
                const double stepQ = q > 0 ? quantizeStepQuarters (q) : 1.0;
                const double beat = session.beatSeconds(), step = stepQ * beat;
                const double offset = session.gridOffset (stepQ);
                const int perBar = juce::jmax (1, session.tempo().numerator);
                if (step > 0.02)
                    for (double b = offset + std::floor ((t - 5.4 - offset) / step) * step; b <= t; b += step)
                    {
                        const float x = xPast (b);
                        if (x <= edgeX + 12.0f || x >= right)
                            continue;
                        const double beats = (b - session.gridOffset (1.0)) / beat;
                        const bool bar = std::abs (beats / perBar - std::round (beats / perBar)) < 1.0e-3;
                        g.setColour (T.grid);
                        g.fillRect (Rectangle<float> (x - (bar ? 0.7f : 0.4f), top, bar ? 1.4f : 0.8f, rowsH));
                    }
            }

            // links: Nebel auf der Tonhöhe der kommenden Noten (transparent -> Akzent zur Kante hin)
            for (auto& n : notes)
            {
                if (n.end <= t || n.pitch < lo || n.pitch > hi)
                    continue;
                const float x0 = juce::jmax (left, xFuture (n.end)), x1 = juce::jmin (edgeX, xFuture (juce::jmax (t, n.start)));
                if (x1 <= x0 + 1.0f)
                    continue;
                const auto r = Rectangle<float> (x0, ny (n.pitch) - rowH * 0.5f - 2.0f, x1 - x0, rowH + 4.0f);
                g.setGradientFill (juce::ColourGradient::horizontal (acc.withAlpha (0.0f), x0 - (edgeX - x1), acc.withAlpha (0.10f + 0.28f * n.velocity), x1));
                g.fillRoundedRectangle (r, rowH * 0.5f + 2.0f);
            }

            // links: Wellenform der Quelle (Hüllfläche blass, Linie grau), Mitte y = 180
            if (session.hasSource())
            {
                const auto& env = session.getEnvelope();
                const auto envAt = [&] (double s)
                {
                    const int i = (int) (s / Session::envelopeSeconds);
                    return i >= 0 && i < (int) env.size() ? env[(size_t) i] : 0.0f;
                };
                juce::Path wave, upper, lower;
                std::vector<Point<float>> lowerPts;
                bool first = true;
                for (float x = left; x <= edgeX - 6.0f; x += 2.0f)
                {
                    const double tau = t + (edgeX - x) / pxPerSecond;
                    const float a = juce::jmin (1.3f, envAt (tau) * 1.6f) * 40.0f + 2.0f;
                    const float y = 180.0f + a * (0.72f * std::sin (x * 0.21f + (float) t * 5.0f) + 0.28f * std::sin (x * 0.67f + (float) t * 2.3f));
                    if (first) { wave.startNewSubPath (x, y); upper.startNewSubPath (x, 180.0f - a); first = false; }
                    else       { wave.lineTo (x, y); upper.lineTo (x, 180.0f - a); }
                    lowerPts.push_back ({ x, 180.0f + a });
                }
                for (auto it = lowerPts.rbegin(); it != lowerPts.rend(); ++it)
                    upper.lineTo (*it);
                upper.closeSubPath();
                g.setColour (look.dark ? Colour (200, 206, 214).withAlpha (0.07f) : Colour (60, 66, 74).withAlpha (0.06f));
                g.fillPath (upper);
                g.setColour (look.dark ? Colour (200, 206, 214).withAlpha (0.55f) : Colour (60, 66, 74).withAlpha (0.5f));
                g.strokePath (wave, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // rechts: Notenblöcke (Deckkraft nach Anschlag), der gerade entstehende mit hellem Rand
            std::vector<int> active;
            for (int i = 0; i < (int) notes.size(); ++i)
            {
                const auto& n = notes[(size_t) i];
                if (n.start <= t && n.end >= t)
                    active.push_back (n.pitch);
                if (n.start > t || n.pitch < lo || n.pitch > hi)
                    continue;
                const float x0 = juce::jmax (edgeX + 3.0f, xPast (juce::jmin (t, n.end))), x1 = juce::jmin (right, xPast (n.start));
                if (x1 <= x0 + 1.0f)
                    continue;
                const auto r = Rectangle<float> (x0, ny (n.pitch) - rowH * 0.5f + 1.0f, x1 - x0, rowH - 2.0f);
                g.setColour (acc.withAlpha (0.5f + 0.5f * n.velocity));
                g.fillRoundedRectangle (r, 3.0f);
                if (n.end >= t)
                {
                    g.setColour (juce::Colours::white);
                    g.drawRoundedRectangle (r, 3.0f, 1.2f);
                }
            }

            // Prisma: schmales Sechseck, Füllung und Schein nach Sensitivity, Kernlinie, Lichtpunkte je Ton
            juce::Path hex;
            hex.startNewSubPath (480.0f, 36.0f);
            hex.lineTo (492.0f, 48.0f); hex.lineTo (492.0f, 306.0f); hex.lineTo (480.0f, 318.0f);
            hex.lineTo (468.0f, 306.0f); hex.lineTo (468.0f, 48.0f); hex.closeSubPath();
            g.setColour (acc.withAlpha (0.06f + 0.12f * se));
            g.fillPath (hex);
            g.setColour (acc.withAlpha (0.55f));
            g.strokePath (hex, juce::PathStrokeType (1.0f));
            g.setColour (acc.withAlpha (0.08f + 0.3f * se));
            g.fillRect (Rectangle<float> (474.0f, 48.0f, 12.0f, 258.0f));
            const auto core = look.dark ? juce::Colours::white : acc;
            g.setColour (core);
            g.drawLine (480.0f, 44.0f, 480.0f, 310.0f, 2.4f);
            int shown = 0;
            for (int pitch : active)
            {
                if (pitch < lo || pitch > hi || shown++ >= 3)
                    continue;
                g.setColour (acc.withAlpha (0.3f));
                g.fillEllipse (Rectangle<float> (22.0f, 22.0f).withCentre ({ 480.0f, ny (pitch) }));
                g.setColour (core);
                g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ 480.0f, ny (pitch) }));
            }

            // Beschriftung: AUDIO IN, MIDI OUT, C-Zeilen
            drawCaptions (g, look);
            for (int n = lo; n <= hi; ++n)
                if (((n % 12) + 12) % 12 == 0)
                    pro::drawText (g, noteName (n), { 934.0f - 40.0f, ny (n) - 6.0f, 40.0f, pro::lineHeight (9.0f) },
                                   pro::font (9.0f, pro::Weight::bold, 0.0f, true), T.faint, juce::Justification::centredRight);

            // Zustände ohne Noten: Aufnahme, Erkennung, leer
            const auto box = Rectangle<float> (left, top, right - left, rowsH);
            const auto statusF = pro::font (13.0f, pro::Weight::bold);
            if (proc.isRecording())
                statusLine (g, pb::tr ("status.recording", clockText (proc.recordedSeconds())), {}, look, true);
            else if (session.getStatus() == Session::Status::analysing)
            {
                statusLine (g, pb::tr ("status.analysing", juce::roundToInt (session.getProgress() * 100.0f)), {}, look, false);
                const auto bar = Rectangle<float> (260.0f, 6.0f).withCentre ({ 240.0f, 196.0f });
                g.setColour (T.track);
                g.fillRoundedRectangle (bar, 3.0f);
                g.setColour (acc);
                g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * session.getProgress())), 3.0f);
            }
            else if (! session.hasSource())
                statusLine (g, pb::tr ("status.empty"), pb::tr ("status.emptyHint"), look, false);
            else if (session.getStatus() == Session::Status::failed)
                statusLine (g, pb::tr ("status.failed"), {}, look, false);
            else if (session.getStatus() == Session::Status::ready && notes.empty())
                pro::drawText (g, pb::tr ("status.noNotes"), box.withLeft (edgeX + 20.0f).reduced (10.0f, 0.0f), statusF, T.muted);
            (void) statusF;

            if (dropHighlight)
            {
                g.setColour (acc);
                g.drawRoundedRectangle (Rectangle<float> (16.0f, 14.0f, 928.0f, 316.0f).reduced (2.0f), 11.0f, 2.0f);
            }
        }

        bool dropHighlight = false, editing = false;

        /** Höchster Ton, der gerade an der Kante klingt (-1 = keiner). */
        int nowNote() const
        {
            const double t = now();
            int n = -1;
            for (auto& note : session.getNotes())
                if (note.start <= t && note.end >= t)
                    n = juce::jmax (n, note.pitch);
            return n;
        }

        void mouseDown (const juce::MouseEvent&) override   { dragStart = now(); }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! session.hasSource() || proc.isRecording())
                return;
            const float fine = e.mods.isShiftDown() ? pro::interact::fineFactor : 1.0f;
            proc.setPreviewPosition (juce::jlimit (0.0, session.getDuration(), dragStart - (double) e.getDistanceFromDragStartX() * fine / pxPerSecond));
            repaint();
        }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (! session.hasSource() || proc.isRecording())
                return;
            const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY;
            proc.setPreviewPosition (juce::jlimit (0.0, session.getDuration(), now() - (double) d * (e.mods.isShiftDown() ? 0.5 : 2.0)));
            repaint();
        }

        juce::String getTooltip() override   { return pb::tr ("tip.prism"); }

    private:
        static void drawCaptions (juce::Graphics& g, const pro::Look& look)
        {
            const auto capF = pro::font (9.5f, pro::Weight::bold, 0.14f);
            pro::drawText (g, pro::upper (pb::tr ("label.audioIn")), { 32.0f, 24.0f, 120.0f, pro::lineHeight (9.5f) }, capF, look.tokens().muted,
                           juce::Justification::centredLeft);
            pro::drawText (g, pro::upper (pb::tr ("label.midiOut")), { 928.0f - 120.0f, 24.0f, 120.0f, pro::lineHeight (9.5f) }, capF,
                           look.tokens().muted, juce::Justification::centredRight);
        }

        /** Statuszeile links über der Wellenform (Mitte der Audio-Seite). */
        void statusLine (juce::Graphics& g, const juce::String& line, const juce::String& sub, const pro::Look& look, bool rec)
        {
            const auto& T = look.tokens();
            const auto f = pro::font (13.0f, pro::Weight::bold);
            const float w = pro::textWidth (f, line);
            float x = 254.0f - w * 0.5f;
            if (rec)
            {
                g.setColour (Colour (0xffff5b4f));
                g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre ({ x - 4.0f, 172.0f }));
                x += 8.0f;
            }
            pro::drawText (g, line, { x, 172.0f - pro::lineHeight (13.0f) * 0.5f - (sub.isEmpty() ? 0.0f : 8.0f), w + 2.0f, pro::lineHeight (13.0f) }, f, T.text);
            if (sub.isNotEmpty())
                pro::drawText (g, sub, { 40.0f, 180.0f, 420.0f, pro::lineHeight (11.0f) }, pro::font (11.0f, pro::Weight::semiBold), T.muted);
        }

        TranscribeProcessor& proc;
        Session& session;
        double dragStart = 0.0;
    };

    //==============================================================================
    /** Chip "NOW E4" über der Kante. */
    class NowChip : public juce::Component
    {
    public:
        NowChip()   { setInterceptsMouseClicks (false, false); }
        int note = -1;

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto r = getLocalBounds().toFloat().reduced (4.0f, 4.0f);
            juce::Path p;
            p.addRoundedRectangle (r, 13.0f);
            juce::DropShadow (look.A (0.25f), 12, { 0, 0 }).drawForPath (g, p);
            g.setColour (look.dark ? Colour (0xff1b1e22) : juce::Colours::white);
            g.fillPath (p);
            g.setColour (look.A (0.6f));
            g.strokePath (p, juce::PathStrokeType (1.0f));
            const auto cap = pro::upper (pb::tr ("label.now"));
            const auto cf = pro::font (10.5f, pro::Weight::bold, 0.13f);
            const auto nf = pro::font (13.0f, pro::Weight::bold);
            const auto text = note >= 0 ? noteName (note) : juce::String::fromUTF8 ("\xe2\x80\x93");
            const float cw = pro::textWidth (cf, cap), nw = pro::textWidth (nf, text);
            float x = r.getCentreX() - (cw + 8.0f + nw) * 0.5f;
            pro::drawText (g, cap, { x, r.getY(), cw + 1.0f, r.getHeight() }, cf, T.muted, juce::Justification::centredLeft);
            x += cw + 8.0f;
            pro::drawText (g, text, { x, r.getY(), nw + 2.0f, r.getHeight() }, nf, look.dark ? look.acc() : T.text, juce::Justification::centredLeft);
        }
    };

    //==============================================================================
    /** Bearbeiten-Ansicht: die Piano-Roll (Bedienung unverändert), im FH-Look übermalt. */
    class EditView : public juce::Component
    {
    public:
        explicit EditView (TranscribeProcessor& p) : roll (p)   { addAndMakeVisible (roll); }

        PianoRoll roll;

        void resized() override   { roll.setBounds (getLocalBounds()); }

        void paintOverChildren (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            // Farben der Piano-Roll auf die Tokens der Profi-Linie
            auto t = ds::AluTheme::get (look.dark);
            t.readout = T.text;
            t.scale = T.faint;
            t.grid = T.grid;
            t.gridStrong = T.grid2;
            t.reference = look.dark ? Colour (200, 206, 214).withAlpha (0.10f) : Colour (60, 66, 74).withAlpha (0.10f);
            t.cellFillOn = look.dark ? juce::Colours::white.withAlpha (0.05f) : juce::Colours::white.withAlpha (0.9f);
            t.wellTop = look.dark ? Colour (0xff121417) : juce::Colours::white;
            t.ledOff = T.track;
            const auto b = getLocalBounds().toFloat();
            g.setColour (look.dark ? Colour (0xff121417) : Colour (0xfff3f4f6));
            g.fillRect (b);
            g.setColour (look.dark ? Colour (10, 12, 14).withAlpha (0.55f) : juce::Colours::white.withAlpha (0.75f));
            g.fillRect (b);
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (getLocalBounds());
            roll.paintContent (g, b, t, look.acc());
        }
    };

    //==============================================================================
    /** Note Range: 88 Tasten (A1-C9 in FL-Namen, Parameter 21..108) mit zwei Griffen. 316 x 52. */
    class NoteRange : public juce::Component,
                      public juce::SettableTooltipClient,
                      private juce::AudioProcessorParameter::Listener,
                      private juce::AsyncUpdater
    {
    public:
        explicit NoteRange (juce::AudioProcessorValueTreeState& p) : low (p, "lowNote"), high (p, "highNote")
        {
            for (auto* r : { &low, &high })
                if (r->get() != nullptr)
                    r->get()->addListener (this);
            pb::setTooltipKey (*this, "tip.range");
            for (int n = 21; n <= 108; ++n)
                if (! isBlackKey (n))
                    whites.push_back (n);
        }

        ~NoteRange() override
        {
            cancelPendingUpdate();
            for (auto* r : { &low, &high })
                if (r->get() != nullptr)
                    r->get()->removeListener (this);
        }

        static constexpr float W = 316.0f;

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const int ln = juce::roundToInt (low.plain()), hn = juce::roundToInt (high.plain());
            const int lo = juce::jmin (ln, hn), hi = juce::jmax (ln, hn);
            const float kw = W / (float) whites.size();

            const auto capF = pro::font (10.5f, pro::Weight::bold, 0.13f);
            pro::drawText (g, pro::upper (pb::tr ("label.noteRange")), { 0.0f, 0.0f, 200.0f, pro::lineHeight (10.5f) }, capF, T.muted,
                           juce::Justification::centredLeft);
            pro::drawText (g, noteName (lo) + juce::String::fromUTF8 (" \xe2\x80\x93 ") + noteName (hi), { W - 150.0f, -1.0f, 150.0f, pro::lineHeight (11.5f) },
                           pro::font (11.5f, pro::Weight::bold, 0.0f, true), look.dark ? acc : T.text, juce::Justification::centredRight);

            for (size_t i = 0; i < whites.size(); ++i)
            {
                const int n = whites[i];
                const bool in = n >= lo && n <= hi;
                const auto r = Rectangle<float> ((float) i * kw, 18.0f, kw - 0.8f, 26.0f);
                g.setColour (in ? (look.dark ? Colour (0xffc9ced5) : juce::Colours::white) : (look.dark ? Colour (0xff3a3f46) : Colour (0xffc9cdd3)));
                g.fillRoundedRectangle (r, 1.0f);
                if (n % 12 == 0)
                {
                    g.setColour (look.dark ? Colour (0xff8a9099) : Colour (0xff9aa0a8));
                    g.fillRect (r.withTop (r.getBottom() - 3.0f));
                }
            }
            for (int n = 21; n <= 108; ++n)
                if (isBlackKey (n))
                {
                    g.setColour (look.dark ? Colour (17, 19, 22).withAlpha (0.85f) : Colour (42, 46, 52).withAlpha (0.75f));
                    g.fillRect (Rectangle<float> (xOf (n) - kw * 0.25f, 18.0f, kw * 0.5f, 13.0f));
                }
            const float x1 = xOf (lo), x2 = xOf (hi + 1);
            g.setColour (acc);
            g.fillRoundedRectangle ({ x1, 46.0f, juce::jmax (2.0f, x2 - x1), 3.0f }, 1.5f);
            for (int h = 0; h < 2; ++h)
            {
                const float x = h == 0 ? x1 : x2;
                const auto r = Rectangle<float> (x - 5.0f, 12.0f, 10.0f, 38.0f);
                g.setColour (look.dark ? Colour (0xff16181b) : juce::Colours::white);
                g.fillRoundedRectangle (r.expanded (2.0f), 7.0f);
                g.setColour (acc);
                g.fillRoundedRectangle (r, 5.0f);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const int ln = juce::roundToInt (low.plain()), hn = juce::roundToInt (high.plain());
            const float d1 = std::abs (e.position.x - xOf (juce::jmin (ln, hn))), d2 = std::abs (e.position.x - xOf (juce::jmax (ln, hn) + 1));
            dragging = d1 <= d2 ? &low : &high;
            if (ln > hn)
                dragging = dragging == &low ? &high : &low;
            dragging->begin();
            mouseDrag (e);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging == nullptr)
                return;
            int n = noteAt (e.position.x);
            if (dragging == &low)  n = juce::jmin (n, juce::roundToInt (high.plain()));
            else                   n = juce::jmax (n - 1, juce::roundToInt (low.plain()));
            dragging->setPlain ((float) juce::jlimit (21, 108, n));
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging != nullptr)
                dragging->end();
            dragging = nullptr;
        }

        void mouseDoubleClick (const juce::MouseEvent&) override
        {
            low.reset();
            high.reset();
        }

    private:
        float xOf (int n) const
        {
            const float kw = W / (float) whites.size();
            for (size_t i = 0; i < whites.size(); ++i)
                if (whites[i] >= n)
                    return (float) i * kw;
            return W;
        }

        int noteAt (float x) const
        {
            const float kw = W / (float) whites.size();
            const int i = juce::jlimit (0, (int) whites.size(), juce::roundToInt (x / kw));
            return i >= (int) whites.size() ? 109 : whites[(size_t) i];
        }

        void parameterValueChanged (int, float) override  { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override {}
        void handleAsyncUpdate() override                  { repaint(); }

        pro::ParamRef low, high;
        pro::ParamRef* dragging = nullptr;
        std::vector<int> whites;
    };

    //==============================================================================
    /** MIDI-Clip-Karte: Mini-Vorschau der erkannten Noten, Notenzahl, "Drag into your DAW". Ziehen = MIDI-Datei in
        die DAW, Klick = als Datei speichern. */
    class ClipCard : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit ClipCard (TranscribeProcessor& p) : proc (p)
        {
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            pb::setTooltipKey (*this, "tip.clip");
        }

        std::function<void()> onExport;

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const auto& notes = proc.session.getNotes();
            const bool has = ! notes.empty();
            const auto r = getLocalBounds().toFloat().reduced (1.0f, 1.0f).withTrimmedBottom (6.0f);
            juce::Path p;
            p.addRoundedRectangle (r, 14.0f);
            juce::DropShadow (juce::Colours::black.withAlpha (look.dark ? 0.45f : 0.08f), 18, { 0, 6 }).drawForPath (g, p);
            g.setColour (look.dark ? Colour (0xff1b1e22) : juce::Colours::white);
            g.fillPath (p);
            g.setColour (look.A (isMouseOver() && has ? 0.8f : 0.45f));
            g.strokePath (p, juce::PathStrokeType (1.0f));

            const auto in = r.reduced (14.0f, 12.0f);
            // Griffpunkte
            g.setColour (T.muted);
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 2; ++col)
                    g.fillEllipse (Rectangle<float> (2.8f, 2.8f).withCentre ({ in.getX() + 3.0f + 6.0f * (float) col, in.getY() + 3.0f + 5.0f * (float) row }));
            const auto capF = pro::font (10.5f, pro::Weight::bold, 0.13f);
            pro::drawText (g, pro::upper (pb::tr ("label.midiClip")), { in.getX() + 20.0f, in.getY(), 110.0f, 16.0f }, capF, T.muted,
                           juce::Justification::centredLeft);
            pro::drawText (g, pb::tr ("status.notes", (int) notes.size()), { in.getRight() - 80.0f, in.getY(), 80.0f, 16.0f },
                           pro::font (11.0f, pro::Weight::bold, 0.0f, true), T.muted, juce::Justification::centredRight);

            // Mini-Vorschau 184 x 54
            const auto prev = Rectangle<float> (in.getX(), in.getY() + 24.0f, in.getWidth(), 54.0f);
            g.setColour (look.dark ? juce::Colours::black.withAlpha (0.35f) : juce::Colours::black.withAlpha (0.04f));
            g.fillRoundedRectangle (prev, 6.0f);
            if (has)
            {
                double t0 = notes.front().start, t1 = notes.front().end;
                int p0 = 127, p1 = 0;
                for (auto& n : notes)
                {
                    t0 = juce::jmin (t0, n.start); t1 = juce::jmax (t1, n.end);
                    p0 = juce::jmin (p0, n.pitch); p1 = juce::jmax (p1, n.pitch);
                }
                const double len = juce::jmax (0.1, t1 - t0);
                const float span = (float) juce::jmax (1, p1 - p0);
                g.setColour (acc);
                for (auto& n : notes)
                {
                    const float x = prev.getX() + 4.0f + (float) ((n.start - t0) / len) * (prev.getWidth() - 8.0f);
                    const float w = juce::jmax (3.0f, (float) (n.length() / len) * (prev.getWidth() - 8.0f));
                    const float y = prev.getY() + 4.0f + (1.0f - (float) (n.pitch - p0) / span) * 43.0f;
                    g.fillRoundedRectangle ({ x, y, w, 3.0f }, 1.5f);
                }
            }
            pro::drawText (g, pb::tr (has ? "label.dragIntoDaw" : "label.noClip"), { in.getX(), prev.getBottom() + 8.0f, in.getWidth(), pro::lineHeight (11.5f) },
                           pro::font (11.5f, pro::Weight::semiBold), T.muted, juce::Justification::centredLeft);
        }

        void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
        void mouseExit (const juce::MouseEvent&) override   { repaint(); }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (started || e.getDistanceFromDragStart() < 6 || proc.session.getNotes().empty())
                return;
            started = true;
            const auto file = proc.session.writeDragFile();
            if (file.existsAsFile())
                juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! started && e.mouseWasClicked() && ! proc.session.getNotes().empty() && onExport)
                onExport();
            started = false;
        }

    private:
        TranscribeProcessor& proc;
        bool started = false;
    };

    //==============================================================================
    class ProEditor : public pro::Editor,
                      public juce::FileDragAndDropTarget
    {
    public:
        explicit ProEditor (TranscribeProcessor& p)
            : pro::Editor (p, pro::accentFor ("Transcribe")), proc (p), prism (p), edit (p), clip (p),
              sensitivity (p.params, "sensitivity"), minLength (p.params, "minLength", 64), previewMix (p.params, "previewMix", 56),
              key (p.params, "key", "param.key"), scale (p.params, "scale", "param.scale"), quantize (p.params, "quantize", "param.quantize"),
              pitchBend (p.params, "pitchBend", "param.pitchBend"), range (p.params)
        {
            auto& c = content();
            c.addAndMakeVisible (prism);
            c.addChildComponent (edit);
            c.addAndMakeVisible (nowChip);
            for (juce::Component* comp : std::initializer_list<juce::Component*> { &record, &play, &open, &viewPrism, &viewEdit, &clear, &clip,
                                                                                   &sensitivity, &minLength, &previewMix, &key, &scale, &quantize,
                                                                                   &pitchBend, &range })
                c.addAndMakeVisible (comp);

            record.icon = ToolButton::Icon::dot;
            play.icon = ToolButton::Icon::play;
            record.textKey = "label.record";
            play.textKey = "label.play";
            open.textKey = "label.open";
            clear.textKey = "label.clear";
            viewPrism.textKey = "label.viewPrism";
            viewEdit.textKey = "label.viewEdit";
            viewPrism.on = true;
            pb::setTooltipKey (record, "tip.record");
            pb::setTooltipKey (play, "tip.play");
            pb::setTooltipKey (open, "tip.open");
            pb::setTooltipKey (clear, "tip.clear");
            pb::setTooltipKey (viewEdit, "tip.viewEdit");
            pb::setTooltipKey (viewPrism, "tip.viewPrism");

            record.onClick = [this]
            {
                proc.isRecording() ? proc.stopRecording() : proc.startRecording();
                edit.roll.setMessage ({});
                updateKeys();
            };
            play.onClick = [this]
            {
                proc.isPreviewing() ? proc.stopPreview() : proc.startPreview (proc.previewSeconds());
                updateKeys();
            };
            open.onClick = [this] { openFile(); };
            clear.onClick = [this]
            {
                proc.stopPreview();
                proc.session.clear();
                proc.setPreviewPosition (0.0);
            };
            viewPrism.onClick = [this] { showEdit (false); };
            viewEdit.onClick = [this] { showEdit (true); };
            clip.onExport = [this] { exportMidi(); };

            sensitivity.setTooltipKey ("tip.sensitivity");
            minLength.setTooltipKey ("tip.minLength");
            previewMix.setTooltipKey ("tip.previewMix");
            pitchBend.setTooltipKey ("tip.pitchBend");
            for (auto* d : { &key, &scale, &quantize })
                d->setFontSize (13.5f);

            proc.session.addChangeListener (&sessionListener);
            setHintKey ("hint.prism");
            if (juce::SystemStats::getEnvironmentVariable ("PB_DEMO_VIEW", {}) == "edit")
                showEdit (true);
            layoutContent();
            updateKeys();
            tick();
        }

        ~ProEditor() override   { proc.session.removeChangeListener (&sessionListener); }

        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            for (auto& f : files)
                if (juce::File (f).hasFileExtension ("wav;mp3;flac;aif;aiff;ogg"))
                    return true;
            return false;
        }
        void fileDragEnter (const juce::StringArray&, int, int) override   { setDrop (true); }
        void fileDragExit (const juce::StringArray&) override              { setDrop (false); }
        void filesDropped (const juce::StringArray& files, int, int) override
        {
            setDrop (false);
            for (auto& f : files)
                if (juce::File (f).hasFileExtension ("wav;mp3;flac;aif;aiff;ogg"))
                {
                    loadFile (juce::File (f));
                    return;
                }
        }

    protected:
        void layoutContent() override
        {
            prism.setBounds (0, 0, designW, 340);
            edit.setBounds (17, 44, 926, 285);
            nowChip.setBounds (480 - 60, 2 - 4, 120, 34);

            // Werkzeugleiste in der Kopfzeile der Anzeige (y 19..39)
            constexpr int ty = 19, th = 20;
            const auto audioW = (int) std::ceil (pro::textWidth (pro::font (9.5f, pro::Weight::bold, 0.14f), pro::upper (pb::tr ("label.audioIn"))));
            int x = 32 + audioW + 14;
            for (auto* b : { &record, &play, &open })
            {
                const int w = (int) std::ceil (b->preferredWidth());
                b->setBounds (x, ty, w, th);
                x += w + 6;
            }
            const auto midiW = (int) std::ceil (pro::textWidth (pro::font (9.5f, pro::Weight::bold, 0.14f), pro::upper (pb::tr ("label.midiOut"))));
            int xr = 928 - midiW - 14;
            for (auto* b : { &clear, &viewEdit, &viewPrism })
            {
                const int w = (int) std::ceil (b->preferredWidth());
                xr -= w;
                b->setBounds (xr, ty, w, th);
                xr -= b == &clear ? 14 : 4;
            }

            // Konsole
            sensitivity.setTopCentre (96, 410 - 56);
            minLength.setTopCentre (226, 414 - 38);
            previewMix.setTopCentre (676, 414 - 34);
            key.setBounds (300, 356, 134, 30);
            scale.setBounds (440, 356, 160, 30);
            quantize.setBounds (300, 468, 158, 30);
            const auto pw = pitchBend.preferredSize();
            pitchBend.setBounds (470, 471, pw.x, pw.y);
            range.setBounds (300, 404, (int) NoteRange::W, 52);
            clip.setBounds (730, 352, 212, 132);
        }

        void tick() override
        {
            updateKeys();
            const bool busy = proc.isRecording() || proc.isPreviewing() || proc.session.getStatus() == Session::Status::analysing;
            if (prism.isVisible())
                prism.repaint();
            else if (busy)
                edit.repaint();
            if (nowChip.note != prism.nowNote())
            {
                nowChip.note = prism.nowNote();
                nowChip.repaint();
            }
            clip.repaint();
        }

    private:
        struct SessionListener final : public juce::ChangeListener
        {
            explicit SessionListener (ProEditor& e) : editor (e) {}
            void changeListenerCallback (juce::ChangeBroadcaster*) override   { editor.sessionChanged(); }
            ProEditor& editor;
        };

        void sessionChanged()
        {
            updateKeys();
            clip.repaint();
            prism.repaint();
        }

        void showEdit (bool e)
        {
            edit.setVisible (e);
            nowChip.setVisible (! e);
            prism.editing = e;
            viewEdit.on = e;
            viewPrism.on = ! e;
            viewEdit.repaint();
            viewPrism.repaint();
            setHintKey (e ? "status.editHint" : "hint.prism");
            prism.repaint();
        }

        void setDrop (bool on)
        {
            prism.dropHighlight = on;
            edit.roll.setDragHighlight (on);
            prism.repaint();
        }

        void updateKeys()
        {
            const bool recording = proc.isRecording();
            const auto& s = proc.session;
            record.on = recording;
            record.textKey = recording ? "label.stop" : "label.record";
            play.on = proc.isPreviewing();
            play.icon = proc.isPreviewing() ? ToolButton::Icon::stop : ToolButton::Icon::play;
            play.textKey = proc.isPreviewing() ? "label.stop" : "label.play";
            play.setEnabled (s.hasSource() && ! recording);
            open.setEnabled (! recording);
            clear.setEnabled (s.hasSource() && ! recording);
            for (auto* b : { &record, &play, &open, &clear })
                b->repaint();
            const auto key2 = record.textKey + play.textKey;
            if (key2 != lastKeys)
            {
                lastKeys = key2;
                layoutContent();
            }
        }

        void loadFile (const juce::File& f)
        {
            if (proc.isRecording())
                return;
            proc.stopPreview();
            proc.setPreviewPosition (0.0);
            juce::String error;
            edit.roll.setMessage (proc.session.loadFile (f, error) ? juce::String() : error);
        }

        void openFile()
        {
            chooser = std::make_unique<juce::FileChooser> (pb::tr ("dialog.open"), juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                           "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<ProEditor> (this)] (const juce::FileChooser& fc)
                                  {
                                      if (safe != nullptr && fc.getResult().existsAsFile())
                                          safe->loadFile (fc.getResult());
                                  });
        }

        void exportMidi()
        {
            const auto start = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (proc.session.suggestedMidiName());
            chooser = std::make_unique<juce::FileChooser> (pb::tr ("dialog.export"), start, "*.mid");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [safe = juce::Component::SafePointer<ProEditor> (this)] (const juce::FileChooser& fc)
                                  {
                                      if (safe == nullptr || fc.getResult() == juce::File())
                                          return;
                                      if (! safe->proc.session.exportMidi (fc.getResult().withFileExtension ("mid")))
                                          safe->edit.roll.setMessage ("status.exportFailed");
                                  });
        }

        TranscribeProcessor& proc;
        Prism prism;
        EditView edit;
        NowChip nowChip;
        ToolButton record, play, open, clear, viewPrism, viewEdit;
        ClipCard clip;
        pro::RingKnob sensitivity;
        pro::Knob minLength, previewMix;
        pro::Dropdown key, scale, quantize;
        pro::GlowTag pitchBend;
        NoteRange range;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::String lastKeys;
        SessionListener sessionListener { *this };
    };
}
