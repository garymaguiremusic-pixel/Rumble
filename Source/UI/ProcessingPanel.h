#pragma once

#include "Displays.h"

//==============================================================================
/** The processing stage after the chains: low pass, bass mono, width, low tone, drive,
    with the rumble spectrum and the stage's filter curve. */
class ProcessingPanel : public juce::Component
{
public:
    explicit ProcessingPanel (RumbleProcessor&);

    void refresh();
    void setPreview (const std::shared_ptr<const PreviewData>&);
    void pushLive (const float* samples, int n, double sampleRate)   { display.pushLive (samples, n, sampleRate); display.repaint(); }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    rumble::ProcessingParams currentParams() const;

    RumbleProcessor& processor;
    Bindings bindings;
    IconButton lockButton  { IconButton::Icon::Lock,  "Lock: processing keeps its settings when a Global or Chains preset is loaded", true };
    IconButton powerButton { IconButton::Icon::Power, "Processing on / off", true };
    VirusKnob lowpass  { VirusKnob::Size::Large, "Low-pass" };
    VirusKnob mono     { VirusKnob::Size::Large, "Mono" };
    VirusKnob width    { VirusKnob::Size::Large, "Width" };
    VirusKnob tone     { VirusKnob::Size::Large, "Tone" };
    VirusKnob toneFreq { VirusKnob::Size::Small, "Tone Hz" };
    VirusKnob drive    { VirusKnob::Size::Large, "Drive" };
    juce::ComboBox slopeBox, driveModeBox;
    SpectrumDisplay display { -90.0f, 6.0f, 4000.0f };
};
