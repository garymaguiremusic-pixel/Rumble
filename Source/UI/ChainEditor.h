#pragma once

#include "Widgets.h"

//==============================================================================
/** One module of the chain being edited: drag its header to reorder, bypass, remove,
    and one knob per parameter (whole steps, mouse wheel = 1). */
class ModuleCard : public juce::Component
{
public:
    static constexpr int kWidth = 128;

    ModuleCard (RumbleProcessor&, int slot, int index, const rumble::ModuleSpec&);

    void updateValues (const rumble::ModuleSpec&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    std::function<void (ModuleCard&, int dx)> onDragMove;
    std::function<void (ModuleCard&, int dx)> onDragEnd;

    const int index;

private:
    RumbleProcessor& processor;
    const int slot;
    const rumble::ModuleType type;
    IconButton bypassButton { IconButton::Icon::Power, "Module on / off (bypass)", true };
    IconButton removeButton { IconButton::Icon::Close, "Remove this module" };
    std::vector<std::unique_ptr<VirusKnob>> knobs;
    bool dragging = false;
};

//==============================================================================
/** Edits one rumble chain's modules. Shown over the chains page. */
class ChainEditor : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    explicit ChainEditor (RumbleProcessor&);

    void setSlot (int slot);
    int getSlot() const noexcept   { return slot; }
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onClose;

private:
    void rebuild();
    void layoutCards (int draggingIndex = -1, int dragX = 0);
    int targetIndexFor (int x) const;

    RumbleProcessor& processor;
    int slot = 0;
    std::vector<rumble::ModuleSpec> shown;
    std::vector<std::unique_ptr<ModuleCard>> cards;
    std::array<juce::TextButton, rumble::kNumChains> slotButtons;
    std::array<juce::TextButton, rumble::kNumModuleTypes> addButtons;
    juce::TextButton randomButton { "RANDOM" }, doneButton { "DONE" };
    int dropIndex = -1;
};
