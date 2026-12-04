#pragma once

#include "Displays.h"

/** Rounded panel with a header bar (the card look shared by the Blend tab's sections). */
void drawCardPanel (juce::Graphics&, juce::Rectangle<float>, const juce::String& title, bool ledOn, bool showLed = true);

//==============================================================================
/** The Blend tab: volume shaping (ducking), output scope with the solo view, the punch,
    levels and phase, the clipper and band mode. */
class BlendPanel : public juce::Component,
                   public juce::FileDragAndDropTarget
{
public:
    explicit BlendPanel (RumbleProcessor&);

    void refresh();
    void setPreview (const std::shared_ptr<const PreviewData>&);

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void selectBand (int band);
    void applyShape (int shape);
    void loadSample (const juce::File&);
    void setMonitor (int m);

    RumbleProcessor& processor;
    Bindings bindings;
    std::shared_ptr<const PreviewData> preview;

    // volume shaping
    std::array<juce::TextButton, rumble::kNumEnvelopes> bandButtons;
    juce::ComboBox shapeBox;
    EnvelopeEditor envelope;
    VirusKnob envDepth   { VirusKnob::Size::Small, "Depth" };
    VirusKnob envAttack  { VirusKnob::Size::Small, "Attack" };
    VirusKnob envHold    { VirusKnob::Size::Small, "Hold" };
    VirusKnob envRelease { VirusKnob::Size::Small, "Release" };
    VirusKnob envCurve   { VirusKnob::Size::Small, "Curve" };
    std::vector<std::unique_ptr<KnobAttachment>> envAttachments;

    // output scope + solo view
    std::array<juce::TextButton, 6> monitorButtons;
    ScopeDisplay scope;

    // punch
    juce::ComboBox sourceBox;
    juce::TextButton loadButton { "Load..." }, clearButton { "Clear" };
    VirusKnob pitch   { VirusKnob::Size::Small, "Pitch" };
    VirusKnob sweep   { VirusKnob::Size::Small, "Sweep" };
    VirusKnob sweepMs { VirusKnob::Size::Small, "Sweep T" };
    VirusKnob decay   { VirusKnob::Size::Small, "Decay" };
    VirusKnob click   { VirusKnob::Size::Small, "Click" };
    VirusKnob pdrive  { VirusKnob::Size::Small, "Drive" };
    VirusKnob vel     { VirusKnob::Size::Small, "Velocity" };
    std::unique_ptr<juce::FileChooser> chooser;

    // levels
    IconButton blendPower { IconButton::Icon::Power, "Blend on / off: off = no ducking, clipper or phase (plain sum)", true };
    VirusKnob punchLevel  { VirusKnob::Size::Small, "Punch" };
    VirusKnob rumbleLevel { VirusKnob::Size::Small, "Rumble" };
    VirusKnob mix         { VirusKnob::Size::Small, "Blend" };
    VirusKnob phase       { VirusKnob::Size::Small, "Phase" };
    VirusKnob output      { VirusKnob::Size::Small, "Output" };

    // clipper
    IconButton clipPower { IconButton::Icon::Power, "Clipper on / off (4x oversampled)", true };
    juce::ComboBox clipModeBox;
    CurveEditor curve;
    VirusKnob clipGain    { VirusKnob::Size::Small, "Gain" };
    VirusKnob clipCeiling { VirusKnob::Size::Small, "Ceiling" };

    // bands
    IconButton bandPower { IconButton::Icon::Power, "Band mode: separate ducking for low, mid and high", true };
    juce::ComboBox xoverPhaseBox;
    VirusKnob xoverLow  { VirusKnob::Size::Small, "Low X" };
    VirusKnob xoverHigh { VirusKnob::Size::Small, "High X" };
    SpectrumDisplay bandSpectrum { -90.0f, 6.0f, 16000.0f };
};
