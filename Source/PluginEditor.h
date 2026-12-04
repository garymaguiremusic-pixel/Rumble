#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "UI/Shared/CustomLookAndFeel.h"
#include "UI/Shared/VirusComponents.h"
#include "UI/Widgets.h"
#include "UI/ChainCard.h"
#include "UI/ChainEditor.h"
#include "UI/ProcessingPanel.h"
#include "UI/BlendPanel.h"
#include "UI/LibraryPanel.h"
#include "UI/DragAudioHandle.h"

//==============================================================================
/** The whole user interface, laid out at its base size (1100 x 700). The editor below
    scales it to the window size. */
class RumblePanel : public juce::Component,
                    private juce::ChangeListener,
                    private juce::Timer
{
public:
    static constexpr int kBaseWidth = 1100, kBaseHeight = 700;

    explicit RumblePanel (RumbleProcessor&);
    ~RumblePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    void setTab (int tab);
    void openChainEditor (int slot);
    void openLibrary (rpreset::Level, int slot = 0);
    void closeOverlays();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refreshAll();
    void updateHint();
    void showSettingsMenu();
    void showStems();
    void setZoom (int percent);
    void createBackground();
    void drawWordmark (juce::Graphics&, juce::Rectangle<float>);
    void drawSectionBox (juce::Graphics&, juce::Rectangle<float>, bool selected);

    RumbleProcessor& processor;
    CustomLookAndFeel lnf;
    juce::Image background;
    Bindings bindings;

    // top bar
    IconButton undoButton    { IconButton::Icon::Undo,    "Undo (Ctrl+Z)" };
    IconButton redoButton    { IconButton::Icon::Redo,    "Redo (Ctrl+Shift+Z)" };
    PresetBar globalPreset;
    IconButton hitButton     { IconButton::Icon::Play,    "Play one hit (audition without MIDI)" };
    IconButton powerButton   { IconButton::Icon::Power,   "Power: off = silent", true };
    IconButton libraryButton { IconButton::Icon::Library, "Library: browse, load and manage presets" };
    IconButton settingsButton{ IconButton::Icon::Dots,    "Settings" };

    // section strip
    PresetBar chainsPreset, blendPreset;
    juce::TextButton chainsTab { "RUMBLE CHAINS" }, blendTab { "BLEND" };
    IconButton chainsLock  { IconButton::Icon::Lock,  "Lock: the chains keep their settings when a Global preset is loaded", true };
    IconButton chainsPower { IconButton::Icon::Power, "Chains on / off (off = punch only)", true };
    IconButton blendLock   { IconButton::Icon::Lock,  "Lock: the Blend settings stay when a Global preset is loaded", true };
    IconButton blendPower  { IconButton::Icon::Power, "Blend on / off: off = no ducking, clipper or phase (plain sum)", true };

    // pages
    std::array<std::unique_ptr<ChainCard>, rumble::kNumChains> cards;
    ProcessingPanel processing;
    BlendPanel blend;
    ChainEditor chainEditor;
    LibraryPanel library;

    // bottom bar
    DragAudioHandle masterDrag;
    juce::TextButton stemsButton { "STEMS" };
    juce::ComboBox hitRateBox, zoomBox;
    juce::TextButton tipsButton { "Tips" };
    HelpButton helpButton;
    HelpOverlay helpOverlay;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    std::shared_ptr<const PreviewData> preview;
    int lastPreviewVersion = -1, lastHitCount = 0, slowTick = 0;
    float hitFlash = 0.0f, outLevel = 0.0f;
    juce::String hint;
    std::vector<float> analyserScratch = std::vector<float> (4096);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RumblePanel)
};

//==============================================================================
/** Resizable editor (fixed aspect ratio, 60 % .. 200 %); remembers its size. */
class RumbleEditor : public juce::AudioProcessorEditor
{
public:
    explicit RumbleEditor (RumbleProcessor&);
    void resized() override;
    RumblePanel& getPanel() noexcept   { return panel; }

private:
    RumbleProcessor& processor;
    RumblePanel panel;
    bool sizeRestored = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RumbleEditor)
};
