#include "ChainCard.h"

using namespace juce;

//==============================================================================
void FxStrip::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    CustomLookAndFeel::drawInsetBox (g, b, 3.0f);
    if (hover)
    {
        g.setColour (VirusColours::accent.withAlpha (0.4f));
        g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.0f);
    }

    auto row = b.reduced (5.0f, 4.0f);
    if (modules.empty())
    {
        g.setFont (CustomLookAndFeel::uiFont (10.5f));
        g.setColour (VirusColours::dimText);
        g.drawText ("no modules - click to add", row, Justification::centred);
        return;
    }

    const float side = row.getHeight();
    const float gap = jmin (14.0f, (row.getWidth() - side * (float) modules.size()) / jmax (1.0f, (float) modules.size() - 1.0f));
    float x = row.getX();
    for (size_t i = 0; i < modules.size(); ++i)
    {
        auto r = Rectangle<float> (x, row.getY(), side, side);
        const auto c = modules[i].bypassed ? VirusColours::dimText : moduleColour (modules[i].type);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (c.withAlpha (0.6f));
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        drawModuleIcon (g, modules[i].type, r.reduced (4.0f), c);

        if (i + 1 < modules.size())
        {
            g.setColour (VirusColours::dimText);
            const float ax = r.getRight() + gap * 0.5f, ay = r.getCentreY();
            Path arrow;
            arrow.addTriangle (ax - 2.5f, ay - 3.0f, ax - 2.5f, ay + 3.0f, ax + 2.5f, ay);
            if (gap >= 7.0f) g.fillPath (arrow);
        }
        x += side + gap;
    }
}

//==============================================================================
ChainCard::ChainCard (RumbleProcessor& p, int s)
    : processor (p), slot (s), bindings (p), preset (p, rpreset::Level::Chain, s)
{
    addAndMakeVisible (randomButton);
    randomButton.setTooltip ("Random: builds a new rumble chain (modules and settings), loudness-matched to the others");
    randomButton.onClick = [this] { processor.randomiseChain (slot); };

    for (auto* b : { (Button*) &soloButton, (Button*) &lockButton, (Button*) &powerButton, (Button*) &closeButton, (Button*) &menuButton })
        addAndMakeVisible (b);

    bindings.toggle (soloButton, rp::chainId (slot, "Solo"), "Solo: hear only this chain (with the punch)");
    bindings.toggle (powerButton, rp::chainId (slot, "On"), "Chain on / off");
    lockButton.setClickingTogglesState (true);
    lockButton.onClick = [this] { processor.setLocked (RumbleProcessor::chainLock (slot), lockButton.getToggleState()); };
    closeButton.onClick = [this] { processor.removeChain (slot); };
    menuButton.onClick = [this] { showMenu(); };

    addAndMakeVisible (preset);
    preset.onOpenLibrary = [this] { if (onOpenLibrary) onOpenLibrary(); };

    addAndMakeVisible (wave);
    wave.setTooltip ("This chain's rumble over one beat (after processing and ducking). Click to edit the chain.");
    wave.onClick = [this] { if (onEdit) onEdit (slot); };

    const String macroTip = "Macro: moves every module in the chain that responds to it (dimmed when none does).";
    bindings.knob (space, rp::chainId (slot, "Space"), "Space: reverb decay, size and delay feedback. " + macroTip, Bindings::unit ("%"));
    bindings.knob (drive, rp::chainId (slot, "Drive"), "Drive: distortion amount. " + macroTip, Bindings::unit ("%"));
    bindings.knob (tone, rp::chainId (slot, "Tone"), "Tone: darker / brighter (filters, damping, distortion tone). " + macroTip, Bindings::unit ("%"));
    bindings.knob (level, rp::chainId (slot, "Volume"), "Level: this chain's volume in the rumble mix", Bindings::dbInf());
    for (auto* k : { &space, &drive, &tone })
        k->getProperties().set ("bipolar", true);
    for (auto* k : { &space, &drive, &tone, &level })
    {
        k->setLabelBelow (true);
        addAndMakeVisible (k);
    }

    addAndMakeVisible (strip);
    strip.setTooltip ("The chain's modules in order. Click to edit them.");
    strip.onClick = [this] { if (onEdit) onEdit (slot); };
    addAndMakeVisible (editButton);
    editButton.setTooltip ("Edit the chain: add, remove, reorder and tweak its modules");
    editButton.onClick = [this] { if (onEdit) onEdit (slot); };

    addChildComponent (addButton);
    addButton.setTooltip ("Adds a rumble chain in this slot (a random one, loudness-matched)");
    addButton.onClick = [this] { processor.addChain (slot); };

    refresh();
}

void ChainCard::refresh()
{
    const auto& chain = processor.getChain (slot);
    active = chain.active;

    for (Component* c : std::initializer_list<Component*> { &randomButton, &soloButton, &lockButton, &powerButton, &closeButton,
                                                           &menuButton, &preset, &wave, &space, &drive, &tone, &level, &strip, &editButton })
        c->setVisible (active);
    addButton.setVisible (! active);
    lockButton.setVisible (true);
    lockButton.setToggleState (processor.isLocked (RumbleProcessor::chainLock (slot)), dontSendNotification);

    strip.setModules (chain.modules);
    auto affects = [&chain] (rumble::Macro m)
    {
        for (auto& mod : chain.modules)
            if (! mod.bypassed && rumble::macroAffects (mod.type, m))
                return true;
        return false;
    };
    space.setFaded (! affects (rumble::Macro::Space));
    drive.setFaded (! affects (rumble::Macro::Drive));
    tone.setFaded (! affects (rumble::Macro::Tone));
    preset.refresh();
    repaint();
}

void ChainCard::setPreview (const std::shared_ptr<const PreviewData>& p)
{
    if (! active)
        return;
    if (p == nullptr)
        wave.setMessage ("rendering...");
    else
        wave.setData (p->chains[(size_t) slot]);
}

void ChainCard::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();

    // card body
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (0.0f, 2.0f), 5.0f);
    g.setGradientFill (ColourGradient (VirusColours::panelTop, 0.0f, 0.0f, VirusColours::panelBottom, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 5.0f);
    g.setColour (VirusColours::bevelDark);
    g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);

    // header strip
    auto header = b.removeFromTop (28.0f);
    {
        Path p;
        p.addRoundedRectangle (header.getX(), header.getY(), header.getWidth(), header.getHeight(), 5.0f, 5.0f, true, true, false, false);
        g.setGradientFill (ColourGradient (VirusColours::headerTop, 0.0f, header.getY(), VirusColours::headerBottom, 0.0f, header.getBottom(), false));
        g.fillPath (p);
        g.setColour (Colours::white.withAlpha (0.1f));
        g.drawHorizontalLine (1, header.getX() + 5.0f, header.getRight() - 5.0f);
        g.setColour (VirusColours::bevelDark);
        g.drawHorizontalLine ((int) header.getBottom(), header.getX(), header.getRight());
    }

    const bool on = active && processor.apvts.getRawParameterValue (rp::chainId (slot, "On"))->load() > 0.5f;
    auto led = Rectangle<float> (12.0f, 10.0f, 8.0f, 8.0f);
    g.setColour (on ? VirusColours::accent : Colour (0xff2a2a2c));
    g.fillEllipse (led);
    if (on)
    {
        g.setColour (VirusColours::accent.withAlpha (0.3f));
        g.fillEllipse (led.expanded (3.0f));
    }

    g.setFont (CustomLookAndFeel::uiFont (13.0f, true));
    g.setColour (active ? VirusColours::headerText : VirusColours::dimText);
    g.drawText ("RUMBLE " + String (slot + 1), Rectangle<float> (26.0f, 0.0f, 120.0f, 28.0f), Justification::centredLeft);

    if (! active)
    {
        g.setFont (CustomLookAndFeel::uiFont (11.0f));
        g.setColour (VirusColours::dimText);
        g.drawFittedText ("Empty slot. Add a chain to layer another rumble\n(each chain is fed by the same punch).",
                          getLocalBounds().withTrimmedTop (190).withHeight (40).reduced (20, 0), Justification::centred, 2);
        return;
    }

    if (! on)
    {
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().withTrimmedTop (28.0f), 5.0f);
    }
}

void ChainCard::resized()
{
    // header buttons, right to left
    int x = kWidth - 6;
    for (auto* b : { (Component*) &menuButton, (Component*) &closeButton, (Component*) &powerButton, (Component*) &lockButton, (Component*) &soloButton })
    {
        x -= 22;
        b->setBounds (x, 4, 20, 20);
        x -= 2;
    }
    randomButton.setBounds (x - 72, 4, 68, 20);

    preset.setBounds (8, 34, kWidth - 16, 24);
    wave.setBounds (8, 62, kWidth - 16, 74);

    const int knobW = (kWidth - 16) / 4;
    int kx = 8;
    for (auto* k : { &space, &drive, &tone, &level })
    {
        k->setBounds (kx + 4, 142, knobW - 8, 104);
        kx += knobW;
    }

    strip.setBounds (8, 256, kWidth - 16 - 58, 40);
    editButton.setBounds (kWidth - 8 - 52, 256, 52, 40);
    addButton.setBounds (getLocalBounds().withSizeKeepingCentre (160, 40).translated (0, -20));
}

void ChainCard::showMenu()
{
    PopupMenu m;
    m.addItem ("Edit chain...", [this] { if (onEdit) onEdit (slot); });
    m.addItem ("Randomise", [this] { processor.randomiseChain (slot); });
    m.addSeparator();
    m.addItem ("Copy chain", [this] { processor.copyChain (slot); });
    m.addItem ("Paste chain", processor.canPasteChain(), false, [this] { processor.pasteChain (slot); });
    m.addSeparator();
    m.addItem ("Reset to Init", [this] { processor.setChain (slot, rumble::ChainSpec::init()); });
    m.addItem ("Remove chain", [this] { processor.removeChain (slot); });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&menuButton));
}
