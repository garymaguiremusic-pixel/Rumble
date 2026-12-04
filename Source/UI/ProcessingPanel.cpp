#include "ProcessingPanel.h"

using namespace juce;

ProcessingPanel::ProcessingPanel (RumbleProcessor& p) : processor (p), bindings (p)
{
    addAndMakeVisible (lockButton);
    addAndMakeVisible (powerButton);
    lockButton.setClickingTogglesState (true);
    lockButton.onClick = [this] { processor.setLocked (RumbleProcessor::Lock::Processing, lockButton.getToggleState()); };
    bindings.toggle (powerButton, rp::ID::procOn, "Processing on / off");

    bindings.knob (lowpass, rp::ID::procLowpass, "Low-pass: removes the top of the rumble (all chains together)", Bindings::hz());
    bindings.knob (mono, rp::ID::procMono, "Bass mono: the rumble is mono below this frequency (keeps the low end solid)", Bindings::hz());
    bindings.knob (width, rp::ID::procWidth, "Width: stereo width above the mono frequency (100 % = unchanged)", Bindings::unit ("%"));
    bindings.knob (tone, rp::ID::procTone, "Tone: low shelf, more or less sub", [] (double v) { return (v > 0 ? "+" : "") + String (roundToInt (v)) + " dB"; });
    bindings.knob (toneFreq, rp::ID::procToneFreq, "Tone frequency: where the low shelf sits", Bindings::hz());
    bindings.knob (drive, rp::ID::procDrive, "Drive: saturates the whole rumble", Bindings::unit ("%"));
    tone.getProperties().set ("bipolar", true);
    for (auto* k : { &lowpass, &mono, &width, &tone, &drive })
        k->setLabelBelow (true);
    for (auto* k : { &lowpass, &mono, &width, &tone, &toneFreq, &drive })
        addAndMakeVisible (k);

    bindings.combo (slopeBox, rp::ID::procSlope, "Low-pass slope");
    bindings.combo (driveModeBox, rp::ID::procDriveMode, "Drive character");
    addAndMakeVisible (slopeBox);
    addAndMakeVisible (driveModeBox);

    addAndMakeVisible (display);
    display.setTooltip ("The rumble's spectrum (orange), the live output (white) and the processing curve (low-pass and tone). "
                        "The dashed line is the bass mono frequency.");
    display.drawOverlay = [this] (Graphics& g, Rectangle<float> a)
    {
        const auto params = currentParams();
        auto yFor = [a] (double db) { return a.getY() + a.getHeight() * 0.2f - (float) db * a.getHeight() * 0.75f / 48.0f; };

        Path curve;
        for (int i = 0; i <= 200; ++i)
        {
            const double f = 20.0 * std::pow (4000.0 / 20.0, i / 200.0);
            const double db = rumble::ProcessingStage::responseDb (params, f, 48000.0);
            const float x = display.xForFreq (f, a), y = jlimit (a.getY(), a.getBottom(), yFor (db));
            if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
        }
        g.setColour (VirusColours::accentLight.withAlpha (params.on ? 0.9f : 0.3f));
        g.strokePath (curve, PathStrokeType (1.6f));

        // bass mono line
        const float mx = display.xForFreq (params.monoHz, a);
        Path dash;
        dash.startNewSubPath (mx, a.getY() + 12.0f);
        dash.lineTo (mx, a.getBottom());
        Path dashed;
        const float lengths[] = { 3.0f, 3.0f };
        PathStrokeType (1.0f).createDashedStroke (dashed, dash, lengths, 2);
        g.setColour (VirusColours::lightGrey.withAlpha (0.6f));
        g.fillPath (dashed);
        g.setFont (CustomLookAndFeel::uiFont (9.0f, true));
        g.drawText ("MONO", Rectangle<float> (mx - 30.0f, a.getY() + 1.0f, 60.0f, 11.0f), Justification::centred);
    };
    refresh();
}

rumble::ProcessingParams ProcessingPanel::currentParams() const
{
    auto v = [this] (const char* id) { return processor.apvts.getRawParameterValue (id)->load(); };
    rumble::ProcessingParams p;
    p.on = v (rp::ID::procOn) > 0.5f;
    p.lowPassHz = v (rp::ID::procLowpass);
    p.slope = (int) v (rp::ID::procSlope);
    p.monoHz = v (rp::ID::procMono);
    p.width = v (rp::ID::procWidth);
    p.toneDb = v (rp::ID::procTone);
    p.toneHz = v (rp::ID::procToneFreq);
    p.drive = v (rp::ID::procDrive);
    p.driveMode = (int) v (rp::ID::procDriveMode);
    return p;
}

void ProcessingPanel::refresh()
{
    lockButton.setToggleState (processor.isLocked (RumbleProcessor::Lock::Processing), dontSendNotification);
    display.repaint();
    repaint();
}

void ProcessingPanel::setPreview (const std::shared_ptr<const PreviewData>& p)
{
    if (p != nullptr)
        display.setSpectrum (p->spectrumRumble);
}

void ProcessingPanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (0.0f, 2.0f), 5.0f);
    g.setGradientFill (ColourGradient (VirusColours::panelTop, 0.0f, 0.0f, VirusColours::panelBottom, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 5.0f);
    g.setColour (VirusColours::bevelDark);
    g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);

    auto header = b.removeFromTop (28.0f);
    Path p;
    p.addRoundedRectangle (header.getX(), header.getY(), header.getWidth(), header.getHeight(), 5.0f, 5.0f, true, true, false, false);
    g.setGradientFill (ColourGradient (VirusColours::headerTop, 0.0f, 0.0f, VirusColours::headerBottom, 0.0f, header.getBottom(), false));
    g.fillPath (p);
    g.setColour (VirusColours::bevelDark);
    g.drawHorizontalLine ((int) header.getBottom(), header.getX(), header.getRight());

    const bool on = processor.apvts.getRawParameterValue (rp::ID::procOn)->load() > 0.5f;
    auto led = Rectangle<float> (12.0f, 10.0f, 8.0f, 8.0f);
    g.setColour (on ? VirusColours::accent : Colour (0xff2a2a2c));
    g.fillEllipse (led);
    g.setFont (CustomLookAndFeel::uiFont (13.0f, true));
    g.setColour (VirusColours::headerText);
    g.drawText ("PROCESSING", Rectangle<float> (26.0f, 0.0f, 200.0f, 28.0f), Justification::centredLeft);
    g.setFont (CustomLookAndFeel::uiFont (10.5f));
    g.setColour (VirusColours::labelText.withAlpha (0.75f));
    g.drawText ("all chains together, before the blend", Rectangle<float> (130.0f, 0.0f, 300.0f, 28.0f), Justification::centredLeft);

    CustomLookAndFeel::drawSmallLabel (g, "Slope", { 12.0f, 150.0f, 96.0f, 14.0f });
    CustomLookAndFeel::drawSmallLabel (g, "Mode", { 512.0f, 150.0f, 96.0f, 14.0f });
}

void ProcessingPanel::resized()
{
    powerButton.setBounds (getWidth() - 28, 4, 20, 20);
    lockButton.setBounds (getWidth() - 52, 4, 20, 20);

    const int y = 36, w = 96, h = 106;
    lowpass.setBounds (12, y, w, h);
    mono.setBounds (112, y, w, h);
    width.setBounds (212, y, w, h);
    tone.setBounds (312, y, w, h);
    toneFreq.setBounds (412, y + 24, w, 70);
    drive.setBounds (512, y, w, h);

    slopeBox.setBounds (16, 166, 88, 22);
    driveModeBox.setBounds (516, 166, 88, 22);
    display.setBounds (624, 36, getWidth() - 624 - 10, getHeight() - 46);
}
