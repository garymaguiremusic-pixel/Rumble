#pragma once

#include "Displays.h"

//==============================================================================
/** The module icons of a chain in a row ("FX strip"); click to edit the chain. */
class FxStrip : public juce::Component,
                public juce::SettableTooltipClient
{
public:
    void setModules (const std::vector<rumble::ModuleSpec>& m)   { modules = m; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent& e) override              { if (onClick && e.mouseWasClicked()) onClick(); }
    void mouseEnter (const juce::MouseEvent&) override             { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override              { hover = false; repaint(); }

    std::function<void()> onClick;

private:
    std::vector<rumble::ModuleSpec> modules;
    bool hover = false;
};

//==============================================================================
/** One rumble chain card: header buttons, chain preset, waveform, four macros, FX strip.
    An empty slot shows "+ Add chain". */
class ChainCard : public juce::Component
{
public:
    static constexpr int kWidth = 356, kHeight = 306;

    ChainCard (RumbleProcessor&, int slot);

    void refresh();
    void setPreview (const std::shared_ptr<const PreviewData>&);
    void refreshPresetName()   { preset.refresh(); }

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (int)> onEdit;
    std::function<void()> onOpenLibrary;

private:
    void showMenu();

    RumbleProcessor& processor;
    const int slot;
    Bindings bindings;

    juce::TextButton randomButton { "RANDOM" };
    IconButton soloButton  { IconButton::Icon::Solo,  "Solo: hear only this chain (with the punch)", true };
    IconButton lockButton  { IconButton::Icon::Lock,  "Lock: this chain keeps its settings when a Global or Chains preset is loaded", true };
    IconButton powerButton { IconButton::Icon::Power, "Chain on / off", true };
    IconButton closeButton { IconButton::Icon::Close, "Remove this chain" };
    IconButton menuButton  { IconButton::Icon::Dots,  "More: edit, copy, paste, init" };
    PresetBar preset;
    WaveDisplay wave;
    VirusKnob space  { VirusKnob::Size::Large, "Space" };
    VirusKnob drive  { VirusKnob::Size::Large, "Drive" };
    VirusKnob tone   { VirusKnob::Size::Large, "Tone" };
    VirusKnob level  { VirusKnob::Size::Large, "Level" };
    FxStrip strip;
    juce::TextButton editButton { "EDIT" };
    juce::TextButton addButton { "+  Add chain" };
    bool active = false;
};
