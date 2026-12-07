#include "PianoRoll.h"

using namespace juce;
using pb::tr;

namespace transcribe
{
    namespace
    {
        constexpr float keysW = 40.0f, rulerH = 20.0f, footerH = 20.0f, edgeGrab = 6.0f;

        bool isBlack (int pitch)
        {
            const int pc = ((pitch % 12) + 12) % 12;
            return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        }

        String formatTime (double seconds)
        {
            seconds = jmax (0.0, seconds);
            const int m = (int) (seconds / 60.0);
            return String (m) + ":" + String (seconds - m * 60.0, 2).paddedLeft ('0', 5);
        }

        Font scaleFont()   { return Font (ds::alu::scaleFont()); }
        Font readoutFont() { return Font (ds::alu::readoutFont()); }
    }

    PianoRoll::PianoRoll (TranscribeProcessor& p) : proc (p), session (p.session)
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (true);
        session.addChangeListener (this);
        fitView();
    }

    PianoRoll::~PianoRoll()
    {
        session.removeChangeListener (this);
    }

    //==============================================================================
    PianoRoll::Layout PianoRoll::layout() const
    {
        Layout l;
        auto r = wellArea().reduced (1.0f);
        l.footer = r.removeFromBottom (footerH);
        l.ruler = r.removeFromTop (rulerH).withTrimmedLeft (keysW);
        l.keys = r.removeFromLeft (keysW);
        l.content = r;
        return l;
    }

    float PianoRoll::xFor (double t, const Layout& l) const
    {
        return l.content.getX() + (float) ((t - viewStart) / viewLength) * l.content.getWidth();
    }

    double PianoRoll::timeAt (float x, const Layout& l) const
    {
        return viewStart + (double) ((x - l.content.getX()) / jmax (1.0f, l.content.getWidth())) * viewLength;
    }

    float PianoRoll::rowHeight (const Layout& l) const
    {
        return l.content.getHeight() / jmax (1.0f, pitchHigh - pitchLow);
    }

    float PianoRoll::yFor (int pitch, const Layout& l) const
    {
        return l.content.getY() + (pitchHigh - 1.0f - (float) pitch) * rowHeight (l);
    }

    int PianoRoll::pitchAt (float y, const Layout& l) const
    {
        return (int) std::floor (pitchHigh - (y - l.content.getY()) / rowHeight (l));
    }

    double PianoRoll::gridStep() const
    {
        const double q = quantizeStepQuarters (roundToInt (proc.params.getRawParameterValue ("quantize")->load()));
        return (q > 0.0 ? q : 0.25) * session.beatSeconds();
    }

    double PianoRoll::snap (double t) const
    {
        const double q = quantizeStepQuarters (roundToInt (proc.params.getRawParameterValue ("quantize")->load()));
        if (q <= 0.0)
            return t;
        const double step = q * session.beatSeconds(), offset = session.gridOffset (q);
        return offset + std::round ((t - offset) / step) * step;
    }

    int PianoRoll::noteAt (Point<float> pos, bool& onRightEdge) const
    {
        const auto l = layout();
        const auto& notes = working.empty() ? session.getNotes() : working;
        const float rh = rowHeight (l);
        onRightEdge = false;
        for (int i = (int) notes.size() - 1; i >= 0; --i)
        {
            const auto& n = notes[(size_t) i];
            const float x0 = xFor (n.start, l), x1 = jmax (x0 + 3.0f, xFor (n.end, l));
            const float y = yFor (n.pitch, l);
            if (pos.y >= y && pos.y < y + rh && pos.x >= x0 - 1.0f && pos.x <= x1 + 2.0f)
            {
                onRightEdge = pos.x >= x1 - jmin (edgeGrab, (x1 - x0) * 0.4f);
                return i;
            }
        }
        return -1;
    }

    void PianoRoll::fitView()
    {
        const double d = session.getDuration();
        viewStart = 0.0;
        viewLength = jmax (2.0, d > 0.0 ? d * 1.02 : 8.0);

        const auto& notes = session.getNotes();
        if (! notes.empty())
        {
            int lo = 127, hi = 0;
            for (auto& n : notes) { lo = jmin (lo, n.pitch); hi = jmax (hi, n.pitch); }
            float low = (float) lo - 4.0f, high = (float) hi + 5.0f;
            if (high - low < 24.0f)
            {
                const float mid = (low + high) * 0.5f;
                low = mid - 12.0f;
                high = mid + 12.0f;
            }
            pitchLow = std::round (low);
            pitchHigh = std::round (high);
        }
        else
        {
            pitchLow = 36.0f;
            pitchHigh = 85.0f;
        }
        clampView();
        repaint();
    }

    void PianoRoll::clampView()
    {
        const double d = jmax (2.0, session.getDuration() * 1.02);
        viewLength = jlimit (0.25, jmax (d, 2.0), viewLength);
        viewStart = jlimit (0.0, jmax (0.0, d - viewLength), viewStart);
        const float rows = jlimit (12.0f, 88.0f, pitchHigh - pitchLow);
        pitchLow = jlimit (21.0f, 109.0f - rows, pitchLow);
        pitchHigh = pitchLow + rows;
    }

    void PianoRoll::changeListenerCallback (ChangeBroadcaster*)
    {
        const auto& notes = session.getNotes();
        if (selected.size() != notes.size())
            selected.assign (notes.size(), false);

        // a new source or the first notes of it: show everything
        const int count = (int) notes.size();
        if (session.getStatus() == Session::Status::analysing || (lastNoteCount <= 0 && count > 0))
            fitView();
        lastNoteCount = session.getStatus() == Session::Status::analysing ? -1 : count;
        repaint();
    }

    //==============================================================================
    void PianoRoll::paintContent (Graphics& g, Rectangle<float>, const ds::AluTheme& t, Colour pc)
    {
        const auto l = layout();
        const float rh = rowHeight (l);
        const auto& notes = working.empty() ? session.getNotes() : working;
        const bool hasSource = session.hasSource();

        //--- rows: black keys darker, lines at B/C and E/F -------------------------------------------
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (l.content.toNearestInt());
            for (int p = (int) std::floor (pitchLow); p < (int) std::ceil (pitchHigh); ++p)
            {
                const float y = yFor (p, l);
                if (isBlack (p))
                {
                    g.setColour (t.cellFillOn);
                    g.fillRect (l.content.getX(), y, l.content.getWidth(), rh);
                }
                const int pcl = ((p % 12) + 12) % 12;
                if (pcl == 0 || pcl == 5)
                {
                    g.setColour (pcl == 0 ? t.gridStrong : t.grid);
                    g.fillRect (l.content.getX(), y + rh - 1.0f, l.content.getWidth(), 1.0f);
                }
            }
        }

        //--- time grid and ruler -------------------------------------------------------------------
        const auto tempo = session.tempo();
        const double beat = 60.0 / tempo.bpm;
        const double bar = beat * tempo.numerator * 4.0 / jmax (1, tempo.denominator);
        const double leadIn = session.leadInSeconds();
        const float pxPerSecond = l.content.getWidth() / (float) viewLength;
        double step = beat / 4.0;
        for (double cand : { beat / 4.0, beat / 2.0, beat, bar, bar * 2.0, bar * 4.0, bar * 8.0, bar * 16.0 })
        {
            step = cand;
            if (cand * pxPerSecond >= 14.0f)
                break;
        }
        const double barStep = jmax (bar, step);
        int barLabelEvery = 1;
        while (barStep * barLabelEvery / bar * bar * pxPerSecond < 30.0 && barLabelEvery < 256)
            barLabelEvery *= 2;
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (l.content.toNearestInt().getUnion (l.ruler.toNearestInt()));
            g.setFont (scaleFont());
            const double first = std::floor ((viewStart + leadIn) / step) * step - leadIn;
            for (double tt = first; tt <= viewStart + viewLength + step; tt += step)
            {
                const float x = xFor (tt, l);
                const double barPos = (tt + leadIn) / bar;
                const bool isBar = std::abs (barPos - std::round (barPos)) < 1.0e-6;
                g.setColour (isBar ? t.gridStrong : t.grid);
                g.fillRect (x, l.content.getY(), 1.0f, l.content.getHeight());
                const int barNumber = (int) std::round (barPos) + 1;
                if (isBar && (barNumber - 1) % barLabelEvery == 0 && barNumber >= 1)
                {
                    g.setColour (t.gridStrong);
                    g.fillRect (x, l.ruler.getBottom() - 6.0f, 1.0f, 6.0f);
                    g.setColour (t.scale);
                    g.drawText (String (barNumber), Rectangle<float> (x + 3.0f, l.ruler.getY(), 40.0f, l.ruler.getHeight()),
                                Justification::centredLeft, false);
                }
            }
        }
        g.setColour (t.gridStrong);
        g.fillRect (l.ruler.getX(), l.ruler.getBottom() - 1.0f, l.ruler.getWidth(), 1.0f);
        g.fillRect (l.keys.getRight() - 1.0f, l.ruler.getY(), 1.0f, l.keys.getBottom() - l.ruler.getY());
        g.fillRect (l.footer.getX(), l.footer.getY(), l.footer.getWidth(), 1.0f);

        //--- waveform behind the notes --------------------------------------------------------------
        const auto& env = session.getEnvelope();
        if (! env.empty())
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (l.content.toNearestInt());
            float peak = 1.0e-4f;
            for (auto v : env) peak = jmax (peak, v);
            const float mid = l.content.getCentreY(), half = l.content.getHeight() * 0.42f;
            Path wave;
            const int x0 = (int) l.content.getX(), x1 = (int) l.content.getRight();
            std::vector<float> top;
            for (int x = x0; x <= x1; ++x)
            {
                const double ta = timeAt ((float) x, l), tb = timeAt ((float) x + 1.0f, l);
                const int a = jmax (0, (int) (ta / Session::envelopeSeconds)), b = jmin ((int) env.size(), (int) (tb / Session::envelopeSeconds) + 1);
                float v = 0.0f;
                for (int i = a; i < b; ++i) v = jmax (v, env[(size_t) i]);
                top.push_back (std::sqrt (v / peak) * half);
            }
            wave.startNewSubPath ((float) x0, mid);
            for (size_t i = 0; i < top.size(); ++i) wave.lineTo ((float) x0 + (float) i, mid - top[i]);
            for (size_t i = top.size(); i-- > 0;) wave.lineTo ((float) x0 + (float) i, mid + top[i]);
            wave.closeSubPath();
            g.setColour (t.reference);
            g.fillPath (wave);
        }

        //--- notes -----------------------------------------------------------------------------------
        const bool showBend = proc.params.getRawParameterValue ("pitchBend")->load() > 0.5f;
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (l.content.toNearestInt());
            g.setFont (Font (ds::alu::font (jlimit (9.0f, 11.0f, rh - 2.0f), ds::Weight::semiBold)));
            for (size_t i = 0; i < notes.size(); ++i)
            {
                const auto& n = notes[i];
                const float x0 = xFor (n.start, l), x1 = jmax (x0 + 3.0f, xFor (n.end, l));
                if (x1 < l.content.getX() || x0 > l.content.getRight())
                    continue;
                const float y = yFor (n.pitch, l);
                if (y > l.content.getBottom() || y + rh < l.content.getY())
                    continue;
                const auto r = Rectangle<float> (x0, y + 1.0f, x1 - x0, jmax (2.0f, rh - 2.0f));
                const bool sel = i < selected.size() && selected[i];
                const float radius = jmin (3.0f, r.getHeight() * 0.3f);

                g.setColour (pc.withAlpha (sel ? 0.95f : 0.30f + 0.50f * n.velocity));
                g.fillRoundedRectangle (r, radius);
                g.setColour (sel ? t.readout : pc);
                g.drawRoundedRectangle (r.reduced (0.5f), radius, sel ? 1.5f : 1.0f);
                if ((int) i == hovered && ! sel)
                {
                    g.setColour (t.readout.withAlpha (0.25f));
                    g.fillRoundedRectangle (r, radius);
                }

                if (showBend && ! n.bend.empty() && x1 - x0 > 6.0f)
                {
                    Path curve;
                    const float cy = r.getCentreY();
                    bool started = false;
                    for (float x = jmax (x0, l.content.getX()); x <= jmin (x1, l.content.getRight()); x += 2.0f)
                    {
                        const float yy = cy - n.bendAt (timeAt (x, l)) * rh;
                        if (! started) { curve.startNewSubPath (x, yy); started = true; }
                        else curve.lineTo (x, yy);
                    }
                    g.setColour (sel ? t.wellTop : t.readout.withAlpha (0.8f));
                    g.strokePath (curve, PathStrokeType (1.2f));
                }

                if (rh >= 11.0f && x1 - x0 >= 26.0f)
                {
                    g.setColour (sel || n.velocity > 0.55f ? t.wellTop : t.readout);
                    g.drawText (noteName (n.pitch), r.reduced (4.0f, 0.0f), Justification::centredLeft, false);
                }
            }
        }

        //--- keyboard strip --------------------------------------------------------------------------
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (l.keys.toNearestInt());
            const auto scale = session.getAppliedScale();
            const int root = session.getScaleRoot();
            g.setFont (scaleFont());
            for (int p = (int) std::floor (pitchLow); p < (int) std::ceil (pitchHigh); ++p)
            {
                const float y = yFor (p, l);
                if (isBlack (p))
                {
                    g.setColour (t.cellFillOn);
                    g.fillRect (l.keys.getX(), y, l.keys.getWidth() * 0.62f, rh);
                }
                if (scale != Scale::off && inScale (p, root, scale) && rh >= 5.0f)
                {
                    const bool isRoot = ((p - root) % 12 + 12) % 12 == 0;
                    g.setColour (pc.withAlpha (isRoot ? 0.9f : 0.45f));
                    g.fillEllipse (l.keys.getRight() - 9.0f, y + rh * 0.5f - 2.0f, 4.0f, 4.0f);
                }
                if (((p % 12) + 12) % 12 == 0 && rh * 12.0f >= 40.0f)
                {
                    g.setColour (t.scale);
                    g.drawText (noteName (p), Rectangle<float> (l.keys.getX() + 4.0f, y + rh - 14.0f, keysW - 14.0f, 14.0f),
                                Justification::centredLeft, false);
                    g.setColour (t.grid);
                    g.fillRect (l.keys.getX(), y + rh - 1.0f, l.keys.getWidth(), 1.0f);
                }
            }
        }

        //--- play position ---------------------------------------------------------------------------
        if (hasSource)
        {
            const float x = xFor (proc.previewSeconds(), l);
            if (x >= l.content.getX() && x <= l.content.getRight())
            {
                if (proc.isPreviewing())
                {
                    Path line;
                    line.startNewSubPath (x, l.ruler.getY());
                    line.lineTo (x, l.content.getBottom());
                    ds::alu::strokeGlow (g, line, pc, 1.5f, 2.2f);
                }
                else
                {
                    g.setColour (t.scale);
                    g.fillRect (x - 0.5f, l.content.getY(), 1.0f, l.content.getHeight());
                }
                Path marker;
                marker.addTriangle (x - 5.0f, l.ruler.getY() + 3.0f, x + 5.0f, l.ruler.getY() + 3.0f, x, l.ruler.getY() + 10.0f);
                g.setColour (proc.isPreviewing() ? pc : t.scale);
                g.fillPath (marker);
            }
        }

        //--- selection box ---------------------------------------------------------------------------
        if (drag == Drag::select && ! selectBox.isEmpty())
        {
            g.setColour (pc.withAlpha (0.10f));
            g.fillRect (selectBox);
            g.setColour (pc.withAlpha (0.7f));
            g.drawRect (selectBox, 1.0f);
        }

        //--- overlays: recording, analysing, empty -----------------------------------------------------
        const auto centre = l.content.getCentre();
        if (proc.isRecording())
        {
            g.setFont (readoutFont());
            const auto text = tr ("status.recording", formatTime (proc.recordedSeconds()));
            const float w = (float) GlyphArrangement::getStringWidthInt (g.getCurrentFont(), text) + 22.0f;
            ds::alu::drawLed (g, { centre.x - w * 0.5f + 4.0f, centre.y }, true, t.negative, t);
            g.setColour (t.readout);
            g.drawText (text, Rectangle<float> (centre.x - w * 0.5f + 16.0f, centre.y - 10.0f, w, 20.0f), Justification::centredLeft, false);
        }
        else if (session.getStatus() == Session::Status::analysing)
        {
            const auto progressBar = Rectangle<float> (260.0f, 6.0f).withCentre ({ centre.x, centre.y + 12.0f });
            g.setColour (t.ledOff);
            g.fillRoundedRectangle (progressBar, 3.0f);
            Path fill;
            fill.addRoundedRectangle (progressBar.withWidth (jmax (6.0f, progressBar.getWidth() * session.getProgress())), 3.0f);
            ds::alu::fillGlow (g, fill, pc, 3.0f);
            g.setFont (readoutFont());
            g.setColour (t.readout);
            g.drawText (tr ("status.analysing", roundToInt (session.getProgress() * 100.0f)),
                        Rectangle<float> (centre.x - 200.0f, centre.y - 18.0f, 400.0f, 20.0f), Justification::centred, false);
        }
        else if (! hasSource)
        {
            g.setFont (readoutFont());
            g.setColour (t.readout);
            g.drawText (tr ("status.empty"), Rectangle<float> (l.content.getX(), centre.y - 22.0f, l.content.getWidth(), 20.0f),
                        Justification::centred, false);
            g.setFont (scaleFont());
            g.setColour (t.scale);
            g.drawText (tr ("status.emptyHint"), Rectangle<float> (l.content.getX(), centre.y + 2.0f, l.content.getWidth(), 18.0f),
                        Justification::centred, false);
        }
        else if (session.getStatus() == Session::Status::ready && notes.empty())
        {
            g.setFont (readoutFont());
            g.setColour (t.scale);
            g.drawText (tr ("status.noNotes"), l.content, Justification::centred, false);
        }
        else if (session.getStatus() == Session::Status::failed)
        {
            g.setFont (readoutFont());
            g.setColour (t.negative);
            g.drawText (tr ("status.failed"), l.content, Justification::centred, false);
        }

        //--- footer: status left, hover or hint right ---------------------------------------------------
        g.setFont (scaleFont());
        const auto left = statusText();
        const auto right = hoverText();
        const auto footer = l.footer.reduced (8.0f, 0.0f).withTrimmedTop (1.0f);
        g.setColour (messageKey.isNotEmpty() ? t.negative : t.scale);
        g.drawText (left, footer, Justification::centredLeft, true);
        g.setColour (t.scale);
        g.drawText (right, footer.withTrimmedLeft (jmin (footer.getWidth() * 0.6f,
                                                         (float) GlyphArrangement::getStringWidthInt (scaleFont(), left) + 24.0f)),
                    Justification::centredRight, true);

        if (dragHighlight)
        {
            Path frame;
            frame.addRoundedRectangle (wellArea().reduced (2.0f), 7.0f);
            ds::alu::strokeGlow (g, frame, pc, 2.0f, 2.2f);
        }
    }

    String PianoRoll::statusText() const
    {
        if (messageKey.isNotEmpty())
            return tr (messageKey);
        if (! session.hasSource())
            return {};
        const auto dot = String::fromUTF8 ("  \xc2\xb7  ");
        String s = session.getName() + dot + formatTime (session.getDuration());
        if (session.getStatus() == Session::Status::ready)
        {
            s << dot << tr ("status.notes", (int) session.getNotes().size());
            const auto key = session.getDetectedKey();
            s << dot << tr (key.minor ? "status.keyMinor" : "status.keyMajor", pitchClassName (key.root));
            if (session.isEdited())
                s << dot << tr ("status.edited");
            s << dot << tr ("status.analysisTime", String (session.getLastAnalysisSeconds(), 1));
        }
        return s;
    }

    String PianoRoll::hoverText() const
    {
        const auto& notes = working.empty() ? session.getNotes() : working;
        if (hovered >= 0 && hovered < (int) notes.size())
        {
            const auto& n = notes[(size_t) hovered];
            return tr ("status.noteInfo", noteName (n.pitch), formatTime (n.start), String (n.length(), 2),
                       jlimit (1, 127, roundToInt (1.0f + 126.0f * n.velocity)));
        }
        return session.getNotes().empty() ? String() : tr ("status.editHint");
    }

    //==============================================================================
    void PianoRoll::mouseDown (const MouseEvent& e)
    {
        messageKey.clear();
        const auto l = layout();
        const auto pos = e.position;
        dragStart = pos;
        drag = Drag::none;

        if (e.mods.isMiddleButtonDown())
        {
            drag = Drag::scroll;
            dragTimeOffset = viewStart;
            return;
        }
        if (l.ruler.contains (pos))
        {
            drag = Drag::seek;
            proc.setPreviewPosition (jlimit (0.0, session.getDuration(), timeAt (pos.x, l)));
            repaint();
            return;
        }
        if (! l.content.contains (pos))
            return;

        const auto& notes = session.getNotes();
        if (selected.size() != notes.size())
            selected.assign (notes.size(), false);

        bool edge = false;
        const int idx = noteAt (pos, edge);

        if (e.mods.isPopupMenu())
        {
            // right-click deletes, like the FL piano roll
            if (idx >= 0)
            {
                auto copy = notes;
                copy.erase (copy.begin() + idx);
                selected.assign (copy.size(), false);
                hovered = -1;
                session.editNotes (std::move (copy), "delete");
            }
            return;
        }

        if (idx >= 0)
        {
            if (e.mods.isShiftDown())
                selected[(size_t) idx] = ! selected[(size_t) idx];
            else if (! selected[(size_t) idx])
            {
                std::fill (selected.begin(), selected.end(), false);
                selected[(size_t) idx] = true;
            }
            if (selected[(size_t) idx])
            {
                drag = edge ? Drag::resize : Drag::move;
                dragAnchor = idx;
            }
        }
        else
        {
            if (! e.mods.isShiftDown())
                std::fill (selected.begin(), selected.end(), false);
            drag = Drag::select;
            selectBox = {};
        }
        repaint();
    }

    void PianoRoll::mouseDrag (const MouseEvent& e)
    {
        const auto l = layout();
        const auto pos = e.position;
        const auto& notes = session.getNotes();

        switch (drag)
        {
            case Drag::seek:
                proc.setPreviewPosition (jlimit (0.0, session.getDuration(), timeAt (pos.x, l)));
                break;

            case Drag::scroll:
                viewStart = dragTimeOffset - (double) (pos.x - dragStart.x) / l.content.getWidth() * viewLength;
                clampView();
                break;

            case Drag::move:
            {
                if (e.getDistanceFromDragStart() < 3 && working.empty())
                    return;
                const auto& anchor = notes[(size_t) dragAnchor];
                const double wanted = anchor.start + (timeAt (pos.x, l) - timeAt (dragStart.x, l));
                const double delta = jmax (-anchor.start, snap (wanted) - anchor.start);
                const int dp = pitchAt (pos.y, l) - pitchAt (dragStart.y, l);
                working = notes;
                for (size_t i = 0; i < working.size(); ++i)
                    if (selected[i])
                    {
                        working[i].start += delta;
                        working[i].end += delta;
                        working[i].bendOrigin += delta;
                        working[i].pitch = jlimit (0, 127, working[i].pitch + dp);
                    }
                break;
            }

            case Drag::resize:
            {
                const auto& anchor = notes[(size_t) dragAnchor];
                const double minLen = 0.02;
                const double newEnd = jmax (anchor.start + minLen, snap (anchor.end + (timeAt (pos.x, l) - timeAt (dragStart.x, l))));
                const double delta = newEnd - anchor.end;
                working = notes;
                for (size_t i = 0; i < working.size(); ++i)
                    if (selected[i])
                        working[i].end = jmax (working[i].start + minLen, working[i].end + delta);
                break;
            }

            case Drag::select:
            {
                selectBox = Rectangle<float> (dragStart, pos).getIntersection (l.content);
                const float rh = rowHeight (l);
                for (size_t i = 0; i < notes.size(); ++i)
                {
                    const auto& n = notes[i];
                    const Rectangle<float> r (xFor (n.start, l), yFor (n.pitch, l), jmax (3.0f, xFor (n.end, l) - xFor (n.start, l)), rh);
                    if (r.intersects (selectBox))
                        selected[i] = true;
                    else if (! e.mods.isShiftDown())
                        selected[i] = false;
                }
                break;
            }

            case Drag::none:
                break;
        }
        repaint();
    }

    void PianoRoll::mouseUp (const MouseEvent&)
    {
        if ((drag == Drag::move || drag == Drag::resize) && ! working.empty())
            commit (drag == Drag::move ? "move" : "resize");
        working.clear();
        drag = Drag::none;
        selectBox = {};
        repaint();
    }

    void PianoRoll::commit (const String& action)
    {
        auto notes = std::move (working);
        working.clear();
        session.editNotes (std::move (notes), action);
    }

    void PianoRoll::mouseMove (const MouseEvent& e)
    {
        bool edge = false;
        const int idx = layout().content.contains (e.position) ? noteAt (e.position, edge) : -1;
        setMouseCursor (idx >= 0 ? (edge ? MouseCursor::LeftRightResizeCursor : MouseCursor::DraggingHandCursor)
                                 : MouseCursor::NormalCursor);
        if (idx != hovered || edge != hoverEdge)
        {
            hovered = idx;
            hoverEdge = edge;
            repaint();
        }
    }

    void PianoRoll::mouseExit (const MouseEvent&)
    {
        if (hovered >= 0) { hovered = -1; repaint(); }
    }

    void PianoRoll::mouseDoubleClick (const MouseEvent& e)
    {
        const auto l = layout();
        if (! l.content.contains (e.position) || ! session.hasSource())
            return;
        bool edge = false;
        const int idx = noteAt (e.position, edge);
        auto notes = session.getNotes();
        if (idx >= 0)
        {
            notes.erase (notes.begin() + idx);
            selected.assign (notes.size(), false);
            hovered = -1;
            session.editNotes (std::move (notes), "delete");
        }
        else
        {
            Note n;
            n.pitch = jlimit (0, 127, pitchAt (e.position.y, l));
            n.start = jmax (0.0, snap (timeAt (e.position.x, l)));
            n.end = n.start + gridStep();
            n.velocity = 0.8f;
            n.bendOrigin = n.start;
            notes.push_back (n);
            selected.assign (notes.size(), false);
            selected.back() = true;
            session.editNotes (std::move (notes), "add");
        }
    }

    void PianoRoll::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
    {
        const auto l = layout();
        const float dy = w.deltaY != 0.0f ? w.deltaY : w.deltaX;
        if (e.mods.isCtrlDown() || e.mods.isCommandDown())
        {
            const double anchor = timeAt (e.position.x, l);
            const double factor = std::pow (1.25, -dy * 4.0);
            viewLength *= factor;
            clampView();
            viewStart = anchor - (anchor - viewStart) * (viewLength / (viewLength / factor));
            viewStart = anchor - (double) ((e.position.x - l.content.getX()) / l.content.getWidth()) * viewLength;
        }
        else if (e.mods.isAltDown())
        {
            const float rows = jlimit (12.0f, 88.0f, (pitchHigh - pitchLow) * (float) std::pow (1.2, -dy * 4.0));
            const float mid = (pitchLow + pitchHigh) * 0.5f;
            pitchLow = std::round (mid - rows * 0.5f);
            pitchHigh = pitchLow + std::round (rows);
        }
        else if (e.mods.isShiftDown() || (w.deltaX != 0.0f && std::abs (w.deltaX) > std::abs (w.deltaY)))
            viewStart -= (double) dy * viewLength * 0.4;
        else
        {
            const float shift = std::round (dy * 12.0f);
            pitchLow += shift == 0.0f ? (dy > 0 ? 1.0f : -1.0f) : shift;
            pitchHigh += shift == 0.0f ? (dy > 0 ? 1.0f : -1.0f) : shift;
        }
        clampView();
        repaint();
    }

    bool PianoRoll::keyPressed (const KeyPress& key)
    {
        auto& undo = session.getUndoManager();
        const auto mods = key.getModifiers();
        const auto& notes = session.getNotes();
        if (selected.size() != notes.size())
            selected.assign (notes.size(), false);
        const bool any = std::find (selected.begin(), selected.end(), true) != selected.end();

        if (key == KeyPress::deleteKey || key == KeyPress::backspaceKey)
        {
            if (! any) return true;
            std::vector<Note> keep;
            for (size_t i = 0; i < notes.size(); ++i)
                if (! selected[i]) keep.push_back (notes[i]);
            selected.assign (keep.size(), false);
            hovered = -1;
            session.editNotes (std::move (keep), "delete");
            return true;
        }
        if (mods.isCommandDown() && key.getKeyCode() == 'A')
        {
            std::fill (selected.begin(), selected.end(), true);
            repaint();
            return true;
        }
        if (mods.isCommandDown() && key.getKeyCode() == 'Z')
        {
            mods.isShiftDown() ? undo.redo() : undo.undo();
            return true;
        }
        if (mods.isCommandDown() && key.getKeyCode() == 'Y')
        {
            undo.redo();
            return true;
        }
        if ((key.getKeyCode() == KeyPress::upKey || key.getKeyCode() == KeyPress::downKey) && any)
        {
            const int dp = (key.getKeyCode() == KeyPress::upKey ? 1 : -1) * (mods.isShiftDown() ? 12 : 1);
            auto copy = notes;
            for (size_t i = 0; i < copy.size(); ++i)
                if (selected[i]) copy[i].pitch = jlimit (0, 127, copy[i].pitch + dp);
            session.editNotes (std::move (copy), "transpose");
            return true;
        }
        if (key == KeyPress::escapeKey)
        {
            std::fill (selected.begin(), selected.end(), false);
            repaint();
            return true;
        }
        return false;
    }
}
