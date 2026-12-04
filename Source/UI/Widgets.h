#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "Shared/CustomLookAndFeel.h"
#include "Shared/VirusComponents.h"

//==============================================================================
/** Small square button with a vector icon (lock, power, solo ...). Toggle buttons light up
    orange when on, like the rest of the Virus-style buttons. */
class IconButton : public juce::Button
{
public:
    enum class Icon { Lock, Power, Solo, Close, Dots, Dice, Save, Prev, Next, Edit, Plus, Folder, Star, Play, Undo, Redo, Library, Bypass };

    IconButton (Icon i, const juce::String& tooltip = {}, bool toggle = false);
    void setIcon (Icon i)                 { icon = i; repaint(); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    static void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);

private:
    Icon icon;
};

//==============================================================================
/** Draws the module-type icon used in the FX strips and module cards. */
void drawModuleIcon (juce::Graphics&, rumble::ModuleType, juce::Rectangle<float>, juce::Colour);
juce::Colour moduleColour (rumble::ModuleType);

//==============================================================================
/** "< name >  [save]" preset selector for one preset level. Clicking the name opens the list
    (factory, user, favourites); the arrows step through it; save asks for a name. */
class PresetBar : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    PresetBar (RumbleProcessor&, rpreset::Level, int slot = 0);

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    std::function<void()> onOpenLibrary;

    /** Shows the "Save preset" name prompt for a level (shared with the library). */
    static void askToSave (RumbleProcessor&, rpreset::Level, int slot, juce::Component* parent);

private:
    void showMenu();

    RumbleProcessor& processor;
    rpreset::Level level;
    int slot;
    IconButton prev { IconButton::Icon::Prev, "Previous preset" };
    IconButton next { IconButton::Icon::Next, "Next preset" };
    IconButton save { IconButton::Icon::Save, "Save as a new preset" };
    juce::String name;
    bool dirty = false;
    juce::Rectangle<int> nameArea;
};

//==============================================================================
/** Text label drawn in the Virus small-label style (for knob captions etc). */
class CaptionLabel : public juce::Component
{
public:
    explicit CaptionLabel (juce::String t, juce::Justification j = juce::Justification::centred) : text (std::move (t)), just (j) {}
    void setText (const juce::String& t) { text = t; repaint(); }
    void paint (juce::Graphics& g) override { CustomLookAndFeel::drawSmallLabel (g, text, getLocalBounds().toFloat(), just); }

private:
    juce::String text;
    juce::Justification just;
};

//==============================================================================
/** Helpers for binding controls to the processor's parameters. */
struct Bindings
{
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    explicit Bindings (RumbleProcessor& p) : processor (p) {}

    void knob (VirusKnob&, const juce::String& paramId, const juce::String& tooltip,
               std::function<juce::String (double)> describe = nullptr);
    void combo (juce::ComboBox&, const juce::String& paramId, const juce::String& tooltip);
    void toggle (juce::Button&, const juce::String& paramId, const juce::String& tooltip);

    static std::function<juce::String (double)> unit (const juce::String& u);
    static std::function<juce::String (double)> dbInf();
    static std::function<juce::String (double)> hz();

    RumbleProcessor& processor;
    std::vector<std::unique_ptr<KnobAttachment>> knobs;
    std::vector<std::unique_ptr<ComboAttachment>> combos;
    std::vector<std::unique_ptr<ButtonAttachment>> buttons;
};
