#include "PluginEditor.h"

using namespace juce;
using rpreset::Level;

#ifndef RUMBLE_BUILD_ID
 #define RUMBLE_BUILD_ID "dev"
#endif

namespace
{
    constexpr int kWidth = RumblePanel::kBaseWidth, kHeight = RumblePanel::kBaseHeight;
    constexpr int kTopStripH = 44;
    constexpr int kBottomBarY = 660;

    const Rectangle<float> inBox     { 8.0f,    56.0f, 30.0f,  58.0f };
    const Rectangle<float> chainsBox { 48.0f,   52.0f, 496.0f, 66.0f };
    const Rectangle<float> blendBox  { 556.0f,  52.0f, 496.0f, 66.0f };
    const Rectangle<float> outBox    { 1062.0f, 56.0f, 30.0f,  58.0f };
    const Rectangle<int>   contentArea { 8, 126, 1084, 526 };
    const int zoomLevels[] = { 75, 100, 125, 150, 200 };

    StringArray helpLines()
    {
        return {
            "Play a MIDI note: TechnoRumble plays the PUNCH (a kick) and builds the RUMBLE from it with up to three chains.",
            "RUMBLE CHAINS tab:  each card is a chain of modules (Reverb, Delay, Distortion, EQ/Filter, Gain) fed by the punch.",
            "RANDOM builds a new chain, loudness-matched to the others.  EDIT (or click the waveform) to add, remove and reorder modules.",
            "SPACE / DRIVE / TONE are macros: they move every module in the chain that responds (dimmed when none does). LEVEL = volume.",
            "PROCESSING:  low-pass, bass mono, width, low tone and drive on all chains together.",
            "BLEND tab:  VOLUME SHAPING ducks the rumble under the punch - drag the points; in band mode Low / Mid / High each get a shape.",
            "PUNCH:  built-in kick synth, a loaded sample (drop a file on the panel), or the sidechain input (a kick on another track).",
            "SOLO VIEW (above the output display) lets you hear the punch, the rumble or one chain alone.",
            "CLIPPER:  4x oversampled Hard / Soft clipping, or draw your own curve.  PHASE rotates the rumble against the punch.",
            "PRESETS on four levels: Global (top bar), Chains, Chain (each card) and Blend. LOCK keeps a section when a bigger preset loads.",
            "MASTER: drag the kick onto a DAW track as audio.  STEMS: punch, rumble and each chain on their own.",
            "Knobs move in steps of 1 (drag or mouse wheel); Shift drags slower; double-click resets. The window can be resized (corner).",
            "",
            "Click anywhere to close."
        };
    }


    //==========================================================================
    /** The STEMS call-out: one drag handle per part. */
    class StemsComponent : public Component
    {
    public:
        explicit StemsComponent (RumbleProcessor& p)
        {
            const RumbleProcessor::ExportItem items[] = { RumbleProcessor::ExportItem::Punch, RumbleProcessor::ExportItem::Rumble,
                                                          RumbleProcessor::ExportItem::Rumble1, RumbleProcessor::ExportItem::Rumble2,
                                                          RumbleProcessor::ExportItem::Rumble3 };
            for (auto item : items)
            {
                auto h = std::make_unique<DragAudioHandle>();
                h->setText (RumbleProcessor::exportName (item));
                h->createFile = [&p, item] { return p.renderExport (item); };
                const int chain = (int) item - (int) RumbleProcessor::ExportItem::Rumble1;
                h->setEnabled (chain < 0 || p.getChain (chain).active);
                if (! h->isEnabled()) h->setAlpha (0.4f);
                addAndMakeVisible (*h);
                handles.push_back (std::move (h));
            }
            setSize (180, (int) handles.size() * 32 + 30);
        }

        void paint (Graphics& g) override
        {
            g.setFont (CustomLookAndFeel::uiFont (11.0f, true));
            g.setColour (VirusColours::labelText);
            g.drawText ("DRAG A STEM TO YOUR DAW", getLocalBounds().removeFromTop (24), Justification::centred);
        }

        void resized() override
        {
            int y = 26;
            for (auto& h : handles)
            {
                h->setBounds (6, y, getWidth() - 12, 26);
                y += 32;
            }
        }

    private:
        std::vector<std::unique_ptr<DragAudioHandle>> handles;
    };
}

//==============================================================================
RumblePanel::RumblePanel (RumbleProcessor& p)
    : processor (p), bindings (p),
      globalPreset (p, Level::Global), chainsPreset (p, Level::Chains), blendPreset (p, Level::Blend),
      processing (p), blend (p), chainEditor (p), library (p),
      helpOverlay ("TechnoRumble - Quick Help", helpLines())
{
    setLookAndFeel (&lnf);
    setOpaque (true);
    setWantsKeyboardFocus (true);
    createBackground();

    // top bar ---------------------------------------------------------------------------
    undoButton.onClick = [this] { processor.undo(); };
    redoButton.onClick = [this] { processor.redo(); };
    hitButton.onClick = [this] { processor.previewHit(); };
    bindings.toggle (powerButton, rp::ID::power, "Power: off = silent");
    libraryButton.onClick = [this] { library.isVisible() ? closeOverlays() : openLibrary (Level::Global); };
    settingsButton.onClick = [this] { showSettingsMenu(); };
    for (auto* b : { &undoButton, &redoButton, &hitButton, &powerButton, &libraryButton, &settingsButton })
        addAndMakeVisible (b);
    addAndMakeVisible (globalPreset);

    // section strip -------------------------------------------------------------------------
    for (auto* t : { &chainsTab, &blendTab })
    {
        t->setRadioGroupId (0x7ab5);
        t->setClickingTogglesState (true);
        addAndMakeVisible (t);
    }
    chainsTab.setTooltip ("The rumble chains and the processing stage");
    blendTab.setTooltip ("Punch, volume shaping, levels, clipper, phase and bands");
    chainsTab.onClick = [this] { if (chainsTab.getToggleState()) setTab (0); };
    blendTab.onClick = [this] { if (blendTab.getToggleState()) setTab (1); };

    chainsLock.setClickingTogglesState (true);
    chainsLock.onClick = [this] { processor.setLocked (RumbleProcessor::Lock::Chains, chainsLock.getToggleState()); };
    blendLock.setClickingTogglesState (true);
    blendLock.onClick = [this] { processor.setLocked (RumbleProcessor::Lock::Blend, blendLock.getToggleState()); };
    bindings.toggle (chainsPower, rp::ID::chainsOn, "Chains on / off (off = punch only)");
    bindings.toggle (blendPower, rp::ID::blendOn, "Blend on / off: off = no ducking, clipper or phase (plain sum)");
    for (auto* b : { &chainsLock, &chainsPower, &blendLock, &blendPower })
        addAndMakeVisible (b);
    for (auto* pb : { &chainsPreset, &blendPreset, &globalPreset })
        pb->onOpenLibrary = [this, pb] { openLibrary (pb == &chainsPreset ? Level::Chains : pb == &blendPreset ? Level::Blend : Level::Global); };
    addAndMakeVisible (chainsPreset);
    addAndMakeVisible (blendPreset);

    // pages -------------------------------------------------------------------------------------
    for (int c = 0; c < rumble::kNumChains; ++c)
    {
        cards[(size_t) c] = std::make_unique<ChainCard> (p, c);
        cards[(size_t) c]->onEdit = [this] (int slot) { openChainEditor (slot); };
        cards[(size_t) c]->onOpenLibrary = [this, c] { openLibrary (Level::Chain, c); };
        addAndMakeVisible (*cards[(size_t) c]);
    }
    addAndMakeVisible (processing);
    addChildComponent (blend);
    addChildComponent (chainEditor);
    chainEditor.onClose = [this] { closeOverlays(); };
    addChildComponent (library);
    library.onClose = [this] { closeOverlays(); };

    // bottom bar -----------------------------------------------------------------------------------
    masterDrag.setText ("MASTER");
    masterDrag.setTooltip ("Drag the full kick (punch + rumble, one beat) onto a DAW track as audio. Right-click to save it.");
    masterDrag.createFile = [this] { return processor.renderExport (RumbleProcessor::ExportItem::Full); };
    addAndMakeVisible (masterDrag);
    stemsButton.setTooltip ("Drag out the stems: punch, rumble and each chain on its own");
    stemsButton.onClick = [this] { showStems(); };
    addAndMakeVisible (stemsButton);

    hitRateBox.addItemList (RumbleProcessor::hitRateNames(), 1);
    hitRateBox.setSelectedItemIndex (processor.hitRateIndex, dontSendNotification);
    hitRateBox.setTooltip ("The beat length the displays and exports use (one hit every ...)");
    hitRateBox.onChange = [this]
    {
        processor.hitRateIndex = jmax (0, hitRateBox.getSelectedItemIndex());
        processor.uiStateChanged();
    };
    addAndMakeVisible (hitRateBox);

    for (int i = 0; i < (int) std::size (zoomLevels); ++i)
        zoomBox.addItem (String (zoomLevels[i]) + " %", i + 1);
    zoomBox.setTooltip ("Window size (you can also drag the bottom-right corner)");
    zoomBox.onChange = [this] { const int i = zoomBox.getSelectedItemIndex(); if (i >= 0) setZoom (zoomLevels[i]); };
    addAndMakeVisible (zoomBox);

    tipsButton.setClickingTogglesState (true);
    tipsButton.setToggleState (processor.showTooltips, dontSendNotification);
    tipsButton.setTooltip ("Show tooltips when hovering over a control");
    tipsButton.onClick = [this]
    {
        processor.showTooltips = tipsButton.getToggleState();
        tooltipWindow.reset (processor.showTooltips ? new TooltipWindow (this, 700) : nullptr);
    };
    addAndMakeVisible (tipsButton);
    if (processor.showTooltips)
        tooltipWindow = std::make_unique<TooltipWindow> (this, 700);

    helpButton.setTooltip ("Quick help");
    helpButton.onClick = [this] { helpOverlay.setVisible (true); helpOverlay.toFront (false); };
    addAndMakeVisible (helpButton);
    addChildComponent (helpOverlay);

    processor.addChangeListener (this);
    setSize (kWidth, kHeight);
    setTab (processor.currentTab);
    refreshAll();
    startTimerHz (30);
}

RumblePanel::~RumblePanel()
{
    processor.removeChangeListener (this);
    tooltipWindow.reset();
    setLookAndFeel (nullptr);
}

//==============================================================================
void RumblePanel::setTab (int tab)
{
    processor.currentTab = jlimit (0, 1, tab);
    const bool chainsPage = processor.currentTab == 0;
    (chainsPage ? chainsTab : blendTab).setToggleState (true, dontSendNotification);
    for (auto& c : cards) c->setVisible (chainsPage);
    processing.setVisible (chainsPage);
    blend.setVisible (! chainsPage);
    chainEditor.setVisible (false);
    library.setVisible (false);
    repaint();
}

void RumblePanel::openChainEditor (int slot)
{
    library.setVisible (false);
    if (processor.currentTab != 0) setTab (0);
    chainEditor.setSlot (slot);
    chainEditor.setVisible (true);
    chainEditor.toFront (false);
}

void RumblePanel::openLibrary (Level level, int slot)
{
    chainEditor.setVisible (false);
    library.showLevel (level, slot);
    library.setVisible (true);
    library.toFront (false);
}

void RumblePanel::closeOverlays()
{
    chainEditor.setVisible (false);
    library.setVisible (false);
}

bool RumblePanel::keyPressed (const KeyPress& key)
{
    if (key == KeyPress ('z', ModifierKeys::commandModifier, 0)) { processor.undo(); return true; }
    if (key == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)
        || key == KeyPress ('y', ModifierKeys::commandModifier, 0)) { processor.redo(); return true; }
    if (key == KeyPress::escapeKey && (chainEditor.isVisible() || library.isVisible() || helpOverlay.isVisible()))
    {
        closeOverlays();
        helpOverlay.setVisible (false);
        return true;
    }
    return false;
}

//==============================================================================
void RumblePanel::changeListenerCallback (ChangeBroadcaster*)
{
    refreshAll();
}

void RumblePanel::refreshAll()
{
    for (auto& c : cards) c->refresh();
    if (chainEditor.isVisible()) chainEditor.refresh();
    processing.refresh();
    blend.refresh();
    if (library.isVisible()) library.refreshList();
    for (auto* pb : { &globalPreset, &chainsPreset, &blendPreset })
        pb->refresh();
    chainsLock.setToggleState (processor.isLocked (RumbleProcessor::Lock::Chains), dontSendNotification);
    blendLock.setToggleState (processor.isLocked (RumbleProcessor::Lock::Blend), dontSendNotification);
    undoButton.setEnabled (processor.canUndo());
    redoButton.setEnabled (processor.canRedo());
    hitRateBox.setSelectedItemIndex (processor.hitRateIndex, dontSendNotification);
    if (preview != nullptr)
        for (auto& c : cards) c->setPreview (preview);
    repaint();
}

void RumblePanel::timerCallback()
{
    // new previews (rendered in the background after every change)
    if (processor.getPreviewVersion() != lastPreviewVersion)
    {
        lastPreviewVersion = processor.getPreviewVersion();
        preview = processor.getPreview();
        for (auto& c : cards) c->setPreview (preview);
        processing.setPreview (preview);
        blend.setPreview (preview);
    }

    // live analyser (the processing display)
    const int n = processor.readAnalyser (analyserScratch.data(), (int) analyserScratch.size());
    if (n > 0 && processing.isVisible())
        processing.pushLive (analyserScratch.data(), n, processor.getCurrentSampleRate());

    // hit LED and output meter
    const int hits = processor.getHitCount();
    if (hits != lastHitCount)
    {
        lastHitCount = hits;
        hitFlash = 1.0f;
    }
    else
    {
        hitFlash *= 0.82f;
    }
    outLevel = jmax (outLevel * 0.85f, processor.getOutputPeak());
    repaint (inBox.toNearestInt().expanded (2));
    repaint (outBox.toNearestInt().expanded (2));

    updateHint();

    if (++slowTick >= 6)
    {
        slowTick = 0;
        for (auto* pb : { &globalPreset, &chainsPreset, &blendPreset })
            pb->refresh();
        for (auto& c : cards) c->refreshPresetName();
        undoButton.setEnabled (processor.canUndo());
        redoButton.setEnabled (processor.canRedo());
        blend.refresh();
        repaint (Rectangle<int> (700, kBottomBarY, 120, kHeight - kBottomBarY));

        // zoom box shows the current window size
        if (auto* editor = findParentComponentOfClass<AudioProcessorEditor>())
        {
            const int percent = roundToInt (editor->getWidth() * 100.0 / kWidth);
            int item = 0;
            for (int i = 0; i < (int) std::size (zoomLevels); ++i)
                if (zoomLevels[i] == percent) item = i + 1;
            if (item > 0) zoomBox.setSelectedId (item, dontSendNotification);
            else          zoomBox.setText (String (percent) + " %", dontSendNotification);
        }
    }
}

void RumblePanel::updateHint()
{
    String text;
    if (auto* c = Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
        if (isParentOf (c))
            for (auto* comp = c; comp != nullptr && comp != this; comp = comp->getParentComponent())
                if (auto* client = dynamic_cast<TooltipClient*> (comp))
                {
                    text = client->getTooltip();
                    if (text.isNotEmpty()) break;
                }
    text = text.upToFirstOccurrenceOf ("\n", false, false);
    if (text != hint)
    {
        hint = text;
        repaint (Rectangle<int> (116, kBottomBarY, 410, kHeight - kBottomBarY));
    }
}

//==============================================================================
void RumblePanel::showSettingsMenu()
{
    PopupMenu m;
    m.addItem ("Show tooltips", true, processor.showTooltips, [this] { tipsButton.triggerClick(); });
    m.addSeparator();
    PopupMenu zoom;
    for (int z : zoomLevels)
        zoom.addItem (String (z) + " %", [this, z] { setZoom (z); });
    m.addSubMenu ("Window size", zoom);
    m.addItem ("Open the preset folder", [this]
    {
        auto root = processor.presets.getRoot();
        root.createDirectory();
        root.startAsProcess();
    });
    m.addSeparator();
    m.addItem ("Quick help", [this] { helpButton.triggerClick(); });
    m.addItem ("Build " RUMBLE_BUILD_ID, false, false, nullptr);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&settingsButton));
}

void RumblePanel::showStems()
{
    auto content = std::make_unique<StemsComponent> (processor);
    CallOutBox::launchAsynchronously (std::move (content), stemsButton.getScreenBounds(), nullptr);
}

void RumblePanel::setZoom (int percent)
{
    if (auto* editor = findParentComponentOfClass<AudioProcessorEditor>())
    {
        const int w = kWidth * percent / 100;
        editor->setSize (w, roundToInt (w * (double) kHeight / (double) kWidth));
    }
}

//==============================================================================
void RumblePanel::paint (Graphics& g)
{
    g.drawImage (background, getLocalBounds().toFloat());

    // top bar
    auto top = Rectangle<float> (0.0f, 0.0f, (float) kWidth, (float) kTopStripH);
    g.setGradientFill (ColourGradient (Colour (0xff222224), 0.0f, 0.0f, Colour (0xff111112), 0.0f, top.getBottom(), false));
    g.fillRect (top);
    g.setColour (Colours::white.withAlpha (0.18f));
    g.drawHorizontalLine (0, 0.0f, (float) kWidth);
    g.setColour (VirusColours::bevelDark);
    g.drawHorizontalLine (kTopStripH - 1, 0.0f, (float) kWidth);
    g.setColour (Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine (kTopStripH, 0.0f, (float) kWidth);
    drawWordmark (g, { 16.0f, 2.0f, 250.0f, (float) kTopStripH - 2.0f });
    CustomLookAndFeel::drawSmallLabel (g, "Preset", { 322.0f, 11.0f, 50.0f, 22.0f }, Justification::centredRight);

    // section strip: IN -> CHAINS -> BLEND -> OUT
    drawSectionBox (g, chainsBox, processor.currentTab == 0);
    drawSectionBox (g, blendBox, processor.currentTab == 1);
    auto arrow = [&g] (float x0, float x1, float y)
    {
        g.setColour (VirusColours::dimText);
        g.drawLine (x0, y, x1 - 4.0f, y, 1.5f);
        Path head;
        head.addTriangle (x1 - 5.0f, y - 4.0f, x1 - 5.0f, y + 4.0f, x1, y);
        g.fillPath (head);
    };
    const float ay = chainsBox.getCentreY();
    arrow (inBox.getRight() + 1.0f, chainsBox.getX() - 1.0f, ay);
    arrow (chainsBox.getRight() + 1.0f, blendBox.getX() - 1.0f, ay);
    arrow (blendBox.getRight() + 1.0f, outBox.getX() - 1.0f, ay);

    for (auto [box, label] : { std::pair { inBox, "IN" }, std::pair { outBox, "OUT" } })
    {
        CustomLookAndFeel::drawInsetBox (g, box, 3.0f);
        g.setFont (CustomLookAndFeel::uiFont (9.5f, true));
        g.setColour (VirusColours::labelText);
        g.drawText (label, box.withHeight (14.0f), Justification::centred);
    }
    // IN: hit LED (MIDI note / sidechain hit)
    {
        auto led = Rectangle<float> (12.0f, 12.0f).withCentre ({ inBox.getCentreX(), inBox.getY() + 34.0f });
        g.setColour (Colour (0xff2a2a2c).interpolatedWith (VirusColours::accent, hitFlash));
        g.fillEllipse (led);
        if (hitFlash > 0.05f)
        {
            g.setColour (VirusColours::accent.withAlpha (0.35f * hitFlash));
            g.fillEllipse (led.expanded (4.0f));
        }
    }
    // OUT: peak meter
    {
        auto meter = outBox.reduced (10.0f, 0.0f).withTrimmedTop (16.0f).withTrimmedBottom (6.0f);
        g.setColour (Colours::black);
        g.fillRect (meter);
        const float db = Decibels::gainToDecibels (outLevel, -60.0f);
        const float frac = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        auto fill = meter.withTrimmedTop (meter.getHeight() * (1.0f - frac));
        g.setGradientFill (ColourGradient (VirusColours::accentButtonTop, 0.0f, meter.getY(), VirusColours::accentButtonBottom, 0.0f, meter.getBottom(), false));
        g.fillRect (fill);
        if (outLevel >= 0.999f)
        {
            g.setColour (VirusColours::red);
            g.fillRect (meter.withHeight (3.0f));
        }
    }

    // overlays: dim the page behind
    if (chainEditor.isVisible() || library.isVisible())
    {
        g.setColour (Colours::black.withAlpha (0.4f));
        g.fillRect (contentArea.toFloat().expanded (8.0f, 0.0f));
    }

    // bottom bar
    auto bottom = Rectangle<float> (0.0f, (float) kBottomBarY, (float) kWidth, (float) (kHeight - kBottomBarY));
    g.setGradientFill (ColourGradient (VirusColours::popupBackground, 0.0f, bottom.getY(), VirusColours::insetTop, 0.0f, bottom.getBottom(), false));
    g.fillRect (bottom);
    g.setColour (VirusColours::bevelDark);
    g.drawHorizontalLine (kBottomBarY, 0.0f, (float) kWidth);
    g.setColour (Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine (kBottomBarY + 1, 0.0f, (float) kWidth);

    auto tag = Rectangle<float> (12.0f, (float) kBottomBarY + 9.0f, 96.0f, 22.0f);
    g.setGradientFill (ColourGradient (VirusColours::headerTop, 0.0f, tag.getY(), VirusColours::headerBottom, 0.0f, tag.getBottom(), false));
    g.fillRoundedRectangle (tag, 3.0f);
    g.setColour (VirusColours::bevelDark);
    g.drawRoundedRectangle (tag, 3.0f, 1.0f);
    g.setFont (CustomLookAndFeel::uiFont (10.5f, true));
    g.setColour (VirusColours::headerText);
    g.drawText ("build " RUMBLE_BUILD_ID, tag, Justification::centred);

    auto hintBox = Rectangle<float> (116.0f, (float) kBottomBarY + 9.0f, 404.0f, 22.0f);
    CustomLookAndFeel::drawInsetBox (g, hintBox, 3.0f);
    g.setFont (CustomLookAndFeel::uiFont (10.5f));
    g.setColour (hint.isEmpty() ? VirusColours::dimText : VirusColours::lightGrey);
    g.drawFittedText (hint.isEmpty() ? String ("Hover over a control to see what it does.") : hint,
                      hintBox.reduced (8.0f, 0.0f).toNearestInt(), Justification::centredLeft, 1, 0.75f);

    const double bpm = processor.getHostBpm();
    auto bpmBox = Rectangle<float> (716.0f, (float) kBottomBarY + 9.0f, 70.0f, 22.0f);
    CustomLookAndFeel::drawLcd (g, bpmBox, false);
    g.setFont (CustomLookAndFeel::uiFont (11.5f, true));
    g.setColour (VirusColours::accent);
    g.drawText (String (bpm, bpm == std::round (bpm) ? 0 : 1) + " BPM", bpmBox, Justification::centred);
}

void RumblePanel::drawSectionBox (Graphics& g, Rectangle<float> b, bool selected)
{
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (0.0f, 2.0f), 5.0f);
    g.setGradientFill (ColourGradient (VirusColours::panelTop, 0.0f, b.getY(), VirusColours::panelBottom, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 5.0f);
    g.setColour (selected ? VirusColours::accent.withAlpha (0.8f) : VirusColours::bevelDark);
    g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, selected ? 1.5f : 1.0f);
}

void RumblePanel::resized()
{
    // top bar
    undoButton.setBounds (262, 11, 22, 22);
    redoButton.setBounds (288, 11, 22, 22);
    globalPreset.setBounds (378, 10, 330, 24);
    hitButton.setBounds (722, 10, 34, 24);
    powerButton.setBounds (kWidth - 104, 10, 26, 24);
    libraryButton.setBounds (kWidth - 72, 10, 26, 24);
    settingsButton.setBounds (kWidth - 40, 10, 26, 24);

    // strip
    auto layoutBox = [] (Rectangle<float> box, PresetBar& preset, TextButton& tab, IconButton& lock, IconButton& power)
    {
        auto r = box.toNearestInt().reduced (6, 6);
        auto row1 = r.removeFromTop (24);
        power.setBounds (row1.removeFromRight (24));
        row1.removeFromRight (4);
        lock.setBounds (row1.removeFromRight (24));
        row1.removeFromRight (8);
        preset.setBounds (row1);
        r.removeFromTop (6);
        tab.setBounds (r);
    };
    layoutBox (chainsBox, chainsPreset, chainsTab, chainsLock, chainsPower);
    layoutBox (blendBox, blendPreset, blendTab, blendLock, blendPower);

    // pages
    for (int c = 0; c < rumble::kNumChains; ++c)
        cards[(size_t) c]->setBounds (8 + c * (ChainCard::kWidth + 8), contentArea.getY(), ChainCard::kWidth, ChainCard::kHeight);
    processing.setBounds (8, 440, 1084, 212);
    blend.setBounds (contentArea);
    chainEditor.setBounds (contentArea);
    library.setBounds (contentArea);

    // bottom bar
    const int by = kBottomBarY + 8;
    masterDrag.setBounds (530, by, 110, 24);
    stemsButton.setBounds (646, by, 62, 24);
    hitRateBox.setBounds (794, by + 1, 92, 22);
    zoomBox.setBounds (892, by + 1, 74, 22);
    tipsButton.setBounds (972, by + 1, 54, 22);
    helpButton.setBounds (kWidth - 34, by + 1, 22, 22);
    helpOverlay.setBounds (getLocalBounds());
}

//==============================================================================
void RumblePanel::createBackground()
{
    // Rendered at 2x so it stays sharp when the window is enlarged.
    background = Image (Image::RGB, kWidth * 2, kHeight * 2, true);
    Graphics g (background);
    g.addTransform (AffineTransform::scale (2.0f));

    g.setGradientFill (ColourGradient (Colour (0xff1a1a1c), 0.0f, 0.0f, Colour (0xff070708), 0.0f, (float) kHeight, false));
    g.fillAll();

    // brushed metal: faint full-width lines plus random short streaks
    Random rng (0x7a11);
    for (int y = 0; y < kHeight; ++y)
    {
        g.setColour ((rng.nextBool() ? Colours::white : Colours::black).withAlpha (rng.nextFloat() * 0.035f));
        g.fillRect (0, y, kWidth, 1);
    }
    for (int i = 0; i < 2600; ++i)
    {
        const int x = rng.nextInt (kWidth), y = rng.nextInt (kHeight), len = 20 + rng.nextInt (140);
        g.setColour ((rng.nextBool() ? Colours::white : Colours::black).withAlpha (0.015f + rng.nextFloat() * 0.03f));
        g.fillRect (x, y, len, 1);
    }

    ColourGradient vignette (Colours::transparentBlack, kWidth * 0.5f, kHeight * 0.45f,
                             Colours::black.withAlpha (0.35f), 0.0f, 0.0f, true);
    g.setGradientFill (vignette);
    g.fillAll();
}

void RumblePanel::drawWordmark (Graphics& g, Rectangle<float> area)
{
    // Chrome "techno", orange "rumble", and a swoosh (same treatment as MelodyMagic).
    const float baseline = area.getBottom() - 8.0f;

    GlyphArrangement main;
    main.addLineOfText (Font (FontOptions (27.0f, Font::bold | Font::italic)), "techno", area.getX(), baseline);
    Path mainPath;
    main.createPath (mainPath);
    const auto mainBounds = mainPath.getBounds();

    g.setColour (Colours::black.withAlpha (0.6f));
    g.fillPath (mainPath, AffineTransform::translation (1.0f, 1.5f));
    ColourGradient chrome (Colour (0xffffffff), 0.0f, mainBounds.getY(), Colour (0xff8c949c), 0.0f, mainBounds.getBottom(), false);
    chrome.addColour (0.5, Colour (0xffd5dade));
    chrome.addColour (0.55, Colour (0xffa4acb3));
    g.setGradientFill (chrome);
    g.fillPath (mainPath);

    GlyphArrangement second;
    second.addLineOfText (Font (FontOptions (19.0f, Font::plain)), "rumble", mainBounds.getRight() + 6.0f, baseline);
    Path secondPath;
    second.createPath (secondPath);
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillPath (secondPath, AffineTransform::translation (1.0f, 1.0f));
    g.setColour (VirusColours::accent);
    g.fillPath (secondPath);

    Path swoosh;
    const float sx = mainBounds.getX() + 2.0f, sy = baseline + 3.5f;
    const float ex = secondPath.getBounds().getRight();
    swoosh.startNewSubPath (sx, sy);
    swoosh.quadraticTo ((sx + ex) * 0.5f, sy + 3.5f, ex + 6.0f, sy - 2.0f);
    g.setGradientFill (ColourGradient (VirusColours::accent.withAlpha (0.0f), sx, sy, VirusColours::accent, ex, sy, false));
    g.strokePath (swoosh, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
}

//==============================================================================
// Resizable editor: the panel is laid out at its base size and scaled as a whole.
//==============================================================================
RumbleEditor::RumbleEditor (RumbleProcessor& p)
    : AudioProcessorEditor (&p), processor (p), panel (p)
{
    // Read the remembered size first: setting the resize limits below briefly
    // resizes the window, and that must not overwrite the saved size.
    const int savedWidth = processor.editorWidth.load();

    addAndMakeVisible (panel);

    setResizable (true, true);
    setResizeLimits (kWidth * 6 / 10, kHeight * 6 / 10, kWidth * 2, kHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) kWidth / (double) kHeight);

    const int width = savedWidth > 0 ? jlimit (kWidth * 6 / 10, kWidth * 2, savedWidth) : kWidth;
    setSize (width, roundToInt (width * (double) kHeight / (double) kWidth));
    sizeRestored = true;
}

void RumbleEditor::resized()
{
    panel.setBounds (0, 0, kWidth, kHeight);
    panel.setTransform (AffineTransform::scale ((float) getWidth() / (float) kWidth));

    if (sizeRestored)
        processor.editorWidth.store (getWidth());
}
