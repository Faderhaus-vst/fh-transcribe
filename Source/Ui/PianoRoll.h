#pragma once

// The big display of FH Transcribe: piano roll over the waveform in the dark well.
//   - keyboard strip left (note names like FL Studio), bar/beat ruler on top, status line at the bottom
//   - notes in the plugin colour, brightness = velocity; selected notes lit
//   - edit: click selects (Shift adds), drag moves (time + pitch), drag the right edge changes the length,
//     drag on empty ground selects a range, double-click adds or deletes, Del deletes, Ctrl+Z / Ctrl+Y
//   - click in the ruler sets the play position; wheel scrolls pitch, Shift+wheel time, Ctrl+wheel zooms

#include "PbPlugin.h"
#include "../Plugin.h"

namespace transcribe
{
    class PianoRoll : public pb::Display,
                      private juce::ChangeListener
    {
    public:
        explicit PianoRoll (TranscribeProcessor&);
        ~PianoRoll() override;

        void paintContent (juce::Graphics&, juce::Rectangle<float> area, const ds::AluTheme&, juce::Colour pc) override;

        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        bool keyPressed (const juce::KeyPress&) override;

        void setDragHighlight (bool on)       { if (dragHighlight != on) { dragHighlight = on; repaint(); } }
        void setMessage (const juce::String& key) { messageKey = key; repaint(); }
        void fitView();

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;

        struct Layout { juce::Rectangle<float> keys, ruler, content, footer; };
        Layout layout() const;
        float xFor (double seconds, const Layout&) const;
        double timeAt (float x, const Layout&) const;
        float rowHeight (const Layout&) const;
        float yFor (int pitch, const Layout&) const;   // top of the row
        int pitchAt (float y, const Layout&) const;
        int noteAt (juce::Point<float>, bool& onRightEdge) const;
        double snap (double seconds) const;           // to the quantize grid if quantize is on
        double gridStep() const;                       // seconds of one quantize step (or 1/16)
        void commit (const juce::String& action);
        void clampView();

        juce::String statusText() const;
        juce::String hoverText() const;

        TranscribeProcessor& proc;
        Session& session;

        double viewStart = 0.0, viewLength = 8.0;
        float pitchLow = 36.0f, pitchHigh = 85.0f;    // visible rows [low, high)
        bool autoFit = true;

        std::vector<Note> working;                     // notes while dragging (else empty)
        std::vector<bool> selected;
        enum class Drag { none, move, resize, select, seek, scroll } drag = Drag::none;
        juce::Point<float> dragStart;
        double dragTimeOffset = 0.0;
        int dragPitchOffset = 0, dragAnchor = -1;
        juce::Rectangle<float> selectBox;
        int hovered = -1;
        bool hoverEdge = false, dragHighlight = false;
        juce::String messageKey;
        int lastNoteCount = -1;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRoll)
    };
}
