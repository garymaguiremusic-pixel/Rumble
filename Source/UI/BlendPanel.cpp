#include "BlendPanel.h"

using namespace juce;

namespace
{
    // section rectangles (local coordinates, the panel is 1084 x 526)
    const Rectangle<float> envArea    { 0.0f,   0.0f,   600.0f, 268.0f };
    const Rectangle<float> scopeArea  { 608.0f, 0.0f,   476.0f, 268.0f };
    const Rectangle<float> punchArea  { 0.0f,   276.0f, 372.0f, 250.0f };
    const Rectangle<float> levelArea  { 380.0f, 276.0f, 216.0f, 250.0f };
    const Rectangle<float> clipArea   { 604.0f, 276.0f, 236.0f, 250.0f };
    const Rectangle<float> bandArea   { 848.0f, 276.0f, 236.0f, 250.0f };

    struct Shape { const char* name; float depth, attack, hold, release, curve; };
    const Shape shapes[] = {
        { "Tight",       100.0f, 1.0f,  30.0f, 120.0f,  40.0f },
        { "Punchy",      100.0f, 1.0f,  60.0f, 180.0f,  60.0f },
        { "Pumping",     100.0f, 4.0f,  80.0f, 320.0f, -30.0f },
        { "Long Tail",    90.0f, 1.0f,  20.0f, 500.0f,  20.0f },
        { "Gate Chop",   100.0f, 1.0f, 120.0f,  20.0f,   0.0f },
        { "Soft Duck",    60.0f, 10.0f, 20.0f, 200.0f,  30.0f },
        { "No Ducking",    0.0f, 1.0f,   0.0f,  50.0f,   0.0f },
    };

    bool isAudioFile (const String& path)
    {
        return File (path).hasFileExtension ("wav;aif;aiff;flac;ogg");
    }
}

void drawCardPanel (Graphics& g, Rectangle<float> b, const String& title, bool ledOn, bool showLed)
{
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (0.0f, 2.0f), 5.0f);
    g.setGradientFill (ColourGradient (VirusColours::panelTop, 0.0f, b.getY(), VirusColours::panelBottom, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 5.0f);
    g.setColour (VirusColours::bevelDark);
    g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);

    auto header = b.removeFromTop (28.0f);
    Path p;
    p.addRoundedRectangle (header.getX(), header.getY(), header.getWidth(), header.getHeight(), 5.0f, 5.0f, true, true, false, false);
    g.setGradientFill (ColourGradient (VirusColours::headerTop, 0.0f, header.getY(), VirusColours::headerBottom, 0.0f, header.getBottom(), false));
    g.fillPath (p);
    g.setColour (Colours::white.withAlpha (0.1f));
    g.drawHorizontalLine ((int) header.getY() + 1, header.getX() + 5.0f, header.getRight() - 5.0f);
    g.setColour (VirusColours::bevelDark);
    g.drawHorizontalLine ((int) header.getBottom(), header.getX(), header.getRight());

    float tx = header.getX() + 10.0f;
    if (showLed)
    {
        auto led = Rectangle<float> (header.getX() + 12.0f, header.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour (ledOn ? VirusColours::accent : Colour (0xff2a2a2c));
        g.fillEllipse (led);
        if (ledOn)
        {
            g.setColour (VirusColours::accent.withAlpha (0.3f));
            g.fillEllipse (led.expanded (3.0f));
        }
        tx += 16.0f;
    }
    g.setFont (CustomLookAndFeel::uiFont (13.0f, true));
    g.setColour (VirusColours::headerText);
    g.drawText (title, Rectangle<float> (tx, header.getY(), header.getRight() - tx, header.getHeight()), Justification::centredLeft);
}

//==============================================================================
BlendPanel::BlendPanel (RumbleProcessor& p) : processor (p), bindings (p), envelope (p), curve (p)
{
    // volume shaping ----------------------------------------------------------------
    const auto bandNames = rp::envNames();
    for (int b = 0; b < rumble::kNumEnvelopes; ++b)
    {
        auto& btn = bandButtons[(size_t) b];
        btn.setButtonText (bandNames[b].toUpperCase());
        btn.setRadioGroupId (0xb1e0);
        btn.setClickingTogglesState (true);
        btn.setTooltip (b == 0 ? String ("The ducking shape used when band mode is off")
                               : "The " + bandNames[b].toLowerCase() + " band's ducking shape (band mode)");
        btn.onClick = [this, b] { if (bandButtons[(size_t) b].getToggleState()) selectBand (b); };
        addAndMakeVisible (btn);
    }
    shapeBox.setTextWhenNothingSelected ("Shapes...");
    for (int i = 0; i < (int) std::size (shapes); ++i)
        shapeBox.addItem (shapes[i].name, i + 1);
    shapeBox.setTooltip ("Ready-made ducking shapes for the selected envelope");
    shapeBox.onChange = [this]
    {
        const int i = shapeBox.getSelectedItemIndex();
        shapeBox.setSelectedId (0, dontSendNotification);
        if (i >= 0) applyShape (i);
    };
    addAndMakeVisible (shapeBox);
    addAndMakeVisible (envelope);
    envCurve.getProperties().set ("bipolar", true);
    for (auto* k : { &envDepth, &envAttack, &envHold, &envRelease, &envCurve })
        addAndMakeVisible (k);
    selectBand (jlimit (0, rumble::kNumEnvelopes - 1, processor.envelopeBand));

    // scope + solo view ---------------------------------------------------------------
    const auto monNames = rp::monitorNames();
    for (int m = 0; m < (int) monitorButtons.size(); ++m)
    {
        auto& btn = monitorButtons[(size_t) m];
        btn.setButtonText (monNames[m].replace ("Rumble ", "R").toUpperCase());
        btn.setRadioGroupId (0x50e0);
        btn.setClickingTogglesState (true);
        btn.setTooltip ("Solo view: hear " + (m == 0 ? String ("everything") : monNames[m].toLowerCase() + " only")
                        + " (the output plays it too, so you can check each part)");
        btn.onClick = [this, m] { if (monitorButtons[(size_t) m].getToggleState()) setMonitor (m); };
        addAndMakeVisible (btn);
    }
    scope.setTooltip ("The output over one beat: punch (grey) and rumble (orange), with the ducking applied");
    addAndMakeVisible (scope);

    // punch ------------------------------------------------------------------------------
    bindings.combo (sourceBox, rp::ID::punchSource, "Punch source: the built-in kick synth, a loaded sample, or the sidechain input "
                                                   "(route a kick to the plugin's sidechain; each detected hit triggers the rumble)");
    addAndMakeVisible (sourceBox);
    loadButton.setTooltip ("Load a kick sample (WAV, AIFF, FLAC). You can also drop a file on this panel.");
    loadButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Load a kick sample", File::getSpecialLocation (File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [this] (const FileChooser& fc) { if (fc.getResult().existsAsFile()) loadSample (fc.getResult()); });
    };
    clearButton.setTooltip ("Remove the loaded sample");
    clearButton.onClick = [this] { processor.clearPunchSample(); refresh(); };
    addAndMakeVisible (loadButton);
    addAndMakeVisible (clearButton);

    bindings.knob (pitch, rp::ID::punchPitch, "Synth kick: end pitch (sample: playback tune follows it, 50 Hz = original)", Bindings::hz());
    bindings.knob (sweep, rp::ID::punchSweep, "Synth kick: pitch sweep depth", Bindings::unit ("st"));
    bindings.knob (sweepMs, rp::ID::punchSweepMs, "Synth kick: pitch sweep time", Bindings::unit ("ms"));
    bindings.knob (decay, rp::ID::punchDecay, "Punch decay (synth and sample)", Bindings::unit ("ms"));
    bindings.knob (click, rp::ID::punchClick, "Synth kick: click / attack transient", Bindings::unit ("%"));
    bindings.knob (pdrive, rp::ID::punchDrive, "Punch saturation", Bindings::unit ("%"));
    bindings.knob (vel, rp::ID::punchVel, "How much MIDI velocity changes the level", Bindings::unit ("%"));
    for (auto* k : { &pitch, &sweep, &sweepMs, &decay, &click, &pdrive, &vel })
        addAndMakeVisible (k);

    // levels --------------------------------------------------------------------------------
    bindings.toggle (blendPower, rp::ID::blendOn, "Blend on / off: off = no ducking, clipper or phase (plain sum)");
    addAndMakeVisible (blendPower);
    bindings.knob (punchLevel, rp::ID::punchLevel, "Punch level", Bindings::dbInf());
    bindings.knob (rumbleLevel, rp::ID::rumbleLevel, "Rumble level (all chains)", Bindings::dbInf());
    bindings.knob (mix, rp::ID::blendMix, "Balance between punch and rumble (50 % = both at their levels)", Bindings::unit ("%"));
    bindings.knob (phase, rp::ID::phase, "Phase rotation of the rumble against the punch (fixes thin low end without moving it in time)",
                   [] (double v) { return String (roundToInt (v)) + String (CharPointer_UTF8 ("\xc2\xb0")); });
    bindings.knob (output, rp::ID::output, "Output volume", [] (double v) { return (v > 0 ? "+" : "") + String (roundToInt (v)) + " dB"; });
    mix.getProperties().set ("bipolar", true);
    for (auto* k : { &punchLevel, &rumbleLevel, &mix, &phase, &output })
        addAndMakeVisible (k);

    // clipper -------------------------------------------------------------------------------
    bindings.toggle (clipPower, rp::ID::clipOn, "Clipper on / off (4x oversampled)");
    bindings.combo (clipModeBox, rp::ID::clipMode, "Clipper shape: Hard, Soft or your own Curve (draw it on the display)");
    bindings.knob (clipGain, rp::ID::clipGain, "Gain into the clipper", [] (double v) { return "+" + String (roundToInt (v)) + " dB"; });
    bindings.knob (clipCeiling, rp::ID::clipCeiling, "Clipper ceiling (the highest output level)", Bindings::unit ("dB"));
    for (Component* c : std::initializer_list<Component*> { &clipPower, &clipModeBox, &curve, &clipGain, &clipCeiling })
        addAndMakeVisible (c);

    // bands -----------------------------------------------------------------------------------
    bindings.toggle (bandPower, rp::ID::bandMode, "Band mode: splits the rumble into low / mid / high, each with its own ducking shape");
    bindings.combo (xoverPhaseBox, rp::ID::xoverPhase, "Crossover: Minimum phase (no latency) or Linear phase (no phase shift, adds latency)");
    bindings.knob (xoverLow, rp::ID::xoverLow, "Low / mid crossover", Bindings::hz());
    bindings.knob (xoverHigh, rp::ID::xoverHigh, "Mid / high crossover", Bindings::hz());
    bandSpectrum.setTooltip ("The rumble's spectrum with the two crossover points");
    bandSpectrum.drawOverlay = [this] (Graphics& g, Rectangle<float> a)
    {
        const bool on = processor.apvts.getRawParameterValue (rp::ID::bandMode)->load() > 0.5f;
        g.setFont (CustomLookAndFeel::uiFont (9.0f, true));
        const char* labels[] = { "LOW", "MID", "HIGH" };
        const float lo = processor.apvts.getRawParameterValue (rp::ID::xoverLow)->load();
        const float hi = processor.apvts.getRawParameterValue (rp::ID::xoverHigh)->load();
        const float xs[] = { a.getX(), bandSpectrum.xForFreq (lo, a), bandSpectrum.xForFreq (hi, a), a.getRight() };
        for (int i = 0; i < 3; ++i)
        {
            if (i > 0)
            {
                g.setColour (on ? VirusColours::accentLight : VirusColours::dimText);
                g.drawVerticalLine ((int) xs[i], a.getY(), a.getBottom());
            }
            g.setColour (on ? VirusColours::labelText : VirusColours::dimText);
            g.drawText (labels[i], Rectangle<float> (xs[i], a.getY() + 2.0f, xs[i + 1] - xs[i], 11.0f), Justification::centred);
        }
    };
    for (Component* c : std::initializer_list<Component*> { &bandPower, &xoverPhaseBox, &xoverLow, &xoverHigh, &bandSpectrum })
        addAndMakeVisible (c);

    refresh();
}

void BlendPanel::selectBand (int band)
{
    processor.envelopeBand = band;
    bandButtons[(size_t) band].setToggleState (true, dontSendNotification);
    envAttachments.clear();
    VirusKnob* knobs[] = { &envDepth, &envAttack, &envHold, &envRelease, &envCurve };
    const char* tips[] = { "Depth: how far the rumble is turned down under the punch",
                           "Attack: how quickly it ducks", "Hold: how long it stays down",
                           "Release: how long it takes to come back", "Curve: the shape of the release (negative = slow start)" };
    const char* units[] = { "%", "ms", "ms", "ms", "" };
    for (int i = 0; i < 5; ++i)
    {
        knobs[i]->extraTooltip = tips[i];
        knobs[i]->describeValue = Bindings::unit (units[i]);
        envAttachments.push_back (std::make_unique<KnobAttachment> (*processor.apvts.getParameter (rp::envId (band, rp::kEnvParts[i])), *knobs[i]));
    }
    envelope.repaint();
    repaint();
}

void BlendPanel::applyShape (int shape)
{
    const auto& s = shapes[shape];
    const float values[] = { s.depth, s.attack, s.hold, s.release, s.curve };
    for (int i = 0; i < 5; ++i)
        if (auto* param = processor.apvts.getParameter (rp::envId (processor.envelopeBand, rp::kEnvParts[i])))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (values[i]));
            param->endChangeGesture();
        }
    envelope.repaint();
}

void BlendPanel::loadSample (const File& f)
{
    String error;
    if (processor.loadPunchSample (f, error))
    {
        if (auto* src = processor.apvts.getParameter (rp::ID::punchSource))
            src->setValueNotifyingHost (src->convertTo0to1 (1.0f));   // switch to Sample
    }
    else
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Load sample", error);
    }
    refresh();
}

void BlendPanel::setMonitor (int m)
{
    if (auto* param = processor.apvts.getParameter (rp::ID::monitor))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) m));
        param->endChangeGesture();
    }
    scope.setData (preview, m);
}

void BlendPanel::refresh()
{
    const int m = (int) processor.apvts.getRawParameterValue (rp::ID::monitor)->load();
    if (! monitorButtons[(size_t) jlimit (0, 5, m)].getToggleState())
        monitorButtons[(size_t) jlimit (0, 5, m)].setToggleState (true, dontSendNotification);
    for (int c = 0; c < rumble::kNumChains; ++c)
        monitorButtons[(size_t) (3 + c)].setEnabled (processor.getChain (c).active);

    const bool bandOn = processor.apvts.getRawParameterValue (rp::ID::bandMode)->load() > 0.5f;
    for (int b = 0; b < rumble::kNumEnvelopes; ++b)
        bandButtons[(size_t) b].setAlpha ((b == 0) != bandOn ? 1.0f : 0.5f);

    const int source = (int) processor.apvts.getRawParameterValue (rp::ID::punchSource)->load();
    for (auto* k : { &sweep, &sweepMs, &click })
        k->setFaded (source != 0);
    clearButton.setEnabled (processor.getPunchSampleName().isNotEmpty());

    envelope.repaint();
    curve.repaint();
    bandSpectrum.repaint();
    repaint();
}

void BlendPanel::setPreview (const std::shared_ptr<const PreviewData>& p)
{
    preview = p;
    scope.setData (p, (int) processor.apvts.getRawParameterValue (rp::ID::monitor)->load());
    envelope.setPreview (p);
    if (p != nullptr)
        bandSpectrum.setSpectrum (p->spectrumRumble);
}

void BlendPanel::paint (Graphics& g)
{
    const bool blendOn = processor.apvts.getRawParameterValue (rp::ID::blendOn)->load() > 0.5f;
    drawCardPanel (g, envArea, "VOLUME SHAPING", blendOn);
    drawCardPanel (g, scopeArea, "OUTPUT  /  SOLO VIEW", false, false);
    drawCardPanel (g, punchArea, "PUNCH", true, false);
    drawCardPanel (g, levelArea, "LEVELS", blendOn);
    drawCardPanel (g, clipArea, "CLIPPER", processor.apvts.getRawParameterValue (rp::ID::clipOn)->load() > 0.5f);
    drawCardPanel (g, bandArea, "BANDS", processor.apvts.getRawParameterValue (rp::ID::bandMode)->load() > 0.5f);

    // punch source status
    const int source = (int) processor.apvts.getRawParameterValue (rp::ID::punchSource)->load();
    String status;
    if (source == 0)
        status = "Built-in kick synth. Play any MIDI note.";
    else if (source == 1)
        status = processor.getPunchSampleName().isNotEmpty() ? "Sample: " + processor.getPunchSampleName()
                                                              : String ("No sample loaded. Load one or drop a file here.");
    else
        status = processor.isSidechainConnected() ? String ("Sidechain: each kick on the input triggers the rumble.")
                                                  : String ("Sidechain: route a kick to the plugin's sidechain input.");
    g.setFont (CustomLookAndFeel::uiFont (10.5f));
    g.setColour (source == 1 && processor.getPunchSampleName().isEmpty() ? VirusColours::accent : VirusColours::labelText);
    g.drawFittedText (status, punchArea.toNearestInt().removeFromBottom (24).reduced (10, 0), Justification::centredLeft, 1, 0.8f);

    if (processor.apvts.getRawParameterValue (rp::ID::xoverPhase)->load() > 0.5f)
    {
        g.setFont (CustomLookAndFeel::uiFont (9.5f));
        g.setColour (VirusColours::dimText);
        g.drawText ("linear phase adds latency", bandArea.toNearestInt().removeFromBottom (16).reduced (8, 0), Justification::centredRight);
    }
}

void BlendPanel::resized()
{
    // volume shaping
    int x = 168;
    for (auto& b : bandButtons)
    {
        b.setBounds (x, 3, 54, 22);
        x += 58;
    }
    shapeBox.setBounds ((int) envArea.getRight() - 128, 3, 120, 22);
    envelope.setBounds (8, 34, (int) envArea.getWidth() - 16, 160);
    x = 40;
    for (auto* k : { &envDepth, &envAttack, &envHold, &envRelease, &envCurve })
    {
        k->setBounds (x, 196, 72, 70);
        x += 110;
    }

    // scope
    x = (int) scopeArea.getX() + 172;
    for (auto& b : monitorButtons)
    {
        b.setBounds (x, 3, 48, 22);
        x += 50;
    }
    scope.setBounds (scopeArea.toNearestInt().withTrimmedTop (34).reduced (8, 0).withTrimmedBottom (8));

    // punch
    const int py = (int) punchArea.getY();
    sourceBox.setBounds (90, py + 3, 100, 22);
    loadButton.setBounds (196, py + 3, 80, 22);
    clearButton.setBounds (282, py + 3, 80, 22);
    x = 14;
    for (auto* k : { &pitch, &sweep, &sweepMs, &decay })
    {
        k->setBounds (x, py + 36, 76, 72);
        x += 88;
    }
    x = 14 + 44;
    for (auto* k : { &click, &pdrive, &vel })
    {
        k->setBounds (x, py + 114, 76, 72);
        x += 88;
    }

    // levels
    const int lx = (int) levelArea.getX();
    blendPower.setBounds ((int) levelArea.getRight() - 28, py + 4, 20, 20);
    punchLevel.setBounds (lx + 6, py + 40, 68, 72);
    rumbleLevel.setBounds (lx + 74, py + 40, 68, 72);
    mix.setBounds (lx + 142, py + 40, 68, 72);
    phase.setBounds (lx + 40, py + 130, 68, 72);
    output.setBounds (lx + 108, py + 130, 68, 72);

    // clipper
    const int cx = (int) clipArea.getX();
    clipPower.setBounds ((int) clipArea.getRight() - 28, py + 4, 20, 20);
    clipModeBox.setBounds (cx + 96, py + 3, 80, 22);
    curve.setBounds (cx + 10, py + 38, 140, 140);
    clipGain.setBounds (cx + 158, py + 36, 70, 72);
    clipCeiling.setBounds (cx + 158, py + 112, 70, 72);

    // bands
    const int bx = (int) bandArea.getX();
    bandPower.setBounds ((int) bandArea.getRight() - 28, py + 4, 20, 20);
    xoverPhaseBox.setBounds (bx + 84, py + 3, 92, 22);
    xoverLow.setBounds (bx + 30, py + 34, 76, 72);
    xoverHigh.setBounds (bx + 130, py + 34, 76, 72);
    bandSpectrum.setBounds (bx + 8, py + 112, 220, 116);
}

bool BlendPanel::isInterestedInFileDrag (const StringArray& files)
{
    return files.size() == 1 && isAudioFile (files[0]);
}

void BlendPanel::filesDropped (const StringArray& files, int, int)
{
    if (files.size() == 1 && isAudioFile (files[0]))
        loadSample (File (files[0]));
}
