#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

//==============================================================================
/**
    Drag-out grip. Dragging it renders the audio to a WAV file and starts an external
    (OS-level) file drag, so it can be dropped on a DAW track. Right-click offers
    "Save WAV file..." for hosts that don't accept drags.
*/
class DragAudioHandle : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    DragAudioHandle();

    void setText (const juce::String& t)   { text = t; repaint(); }

    /** Writes the audio and returns the file (empty on failure). */
    std::function<juce::File()> createFile;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override   { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override    { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void showMenu();

    juce::String text { "Drag Audio Out" };
    bool hover = false, dragging = false, dragStarted = false;
    std::unique_ptr<juce::FileChooser> chooser;
};
