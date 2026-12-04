#include "ChainEditor.h"

using namespace juce;
using namespace rumble;

namespace
{
    constexpr int kCardGap = 8;
    constexpr int kCardsX = 16, kCardsY = 54;
    constexpr int kHeaderH = 28;

    String typeLabel (ModuleType t)
    {
        return t == ModuleType::Filter ? String ("EQ / Filter") : String (moduleInfo (t).name);
    }
}

//==============================================================================
ModuleCard::ModuleCard (RumbleProcessor& p, int s, int i, const ModuleSpec& spec)
    : index (i), processor (p), slot (s), type (spec.type)
{
    addAndMakeVisible (bypassButton);
    addAndMakeVisible (removeButton);
    bypassButton.setClickingTogglesState (true);
    bypassButton.onClick = [this] { processor.setModuleBypass (slot, index, ! bypassButton.getToggleState()); };
    removeButton.onClick = [this]
    {
        // removing destroys this card: do it after the click has finished
        MessageManager::callAsync ([&proc = processor, sl = slot, ix = index] { proc.removeModule (sl, ix); });
    };

    const auto& info = moduleInfo (type);
    for (int k = 0; k < info.numParams; ++k)
    {
        const auto& pi = info.params[(size_t) k];
        auto knob = std::make_unique<VirusKnob> (VirusKnob::Size::Small, pi.name);
        NormalisableRange<double> range ((double) pi.min, (double) pi.max, 1.0);
        if (pi.logScale && pi.min > 0)
            range.setSkewForCentre (std::sqrt ((double) pi.min * (double) pi.max));
        knob->setNormalisableRange (range);
        knob->setDefaultValue ((double) pi.def);
        knob->describeValue = [pi] (double v) { return String (describeParam (pi, (float) v)); };
        knob->extraTooltip = typeLabel (type) + ": " + pi.name;
        knob->onValueChange = [this, k, kn = knob.get()] { processor.setModuleValue (slot, index, k, (float) kn->getValue()); };
        addAndMakeVisible (*knob);
        knobs.push_back (std::move (knob));
    }
    updateValues (spec);
}

void ModuleCard::updateValues (const ModuleSpec& spec)
{
    bypassButton.setToggleState (! spec.bypassed, dontSendNotification);
    for (size_t k = 0; k < knobs.size(); ++k)
        if (! knobs[k]->isMouseButtonDown())
            knobs[k]->setValue (spec.values[k], dontSendNotification);

    if (type == ModuleType::Delay && knobs.size() > DelayP::Time)
        knobs[DelayP::Time]->setFaded (spec.values[DelayP::Sync] > 0.5f);   // synced: the time comes from the tempo
    setAlpha (spec.bypassed ? 0.55f : 1.0f);
}

void ModuleCard::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (0.0f, 2.0f), 5.0f);
    g.setGradientFill (ColourGradient (VirusColours::panelTop, 0.0f, 0.0f, VirusColours::panelBottom, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 5.0f);
    g.setColour (dragging ? VirusColours::accent : VirusColours::bevelDark);
    g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);

    auto header = b.removeFromTop ((float) kHeaderH);
    Path p;
    p.addRoundedRectangle (header.getX(), header.getY(), header.getWidth(), header.getHeight(), 5.0f, 5.0f, true, true, false, false);
    g.setGradientFill (ColourGradient (VirusColours::headerTop, 0.0f, 0.0f, VirusColours::headerBottom, 0.0f, header.getBottom(), false));
    g.fillPath (p);
    g.setColour (moduleColour (type));
    g.fillRect (header.getX() + 5.0f, header.getBottom() - 2.0f, header.getWidth() - 10.0f, 2.0f);

    drawModuleIcon (g, type, { 7.0f, 6.0f, 16.0f, 16.0f }, moduleColour (type));
    g.setFont (CustomLookAndFeel::uiFont (11.0f, true));
    g.setColour (VirusColours::headerText);
    g.drawFittedText (typeLabel (type).toUpperCase(), Rectangle<int> (27, 0, getWidth() - 27 - 46, kHeaderH), Justification::centredLeft, 1, 0.7f);

    g.setFont (CustomLookAndFeel::uiFont (9.5f));
    g.setColour (VirusColours::dimText);
    g.drawText (String (index + 1), getLocalBounds().removeFromBottom (16), Justification::centred);
}

void ModuleCard::resized()
{
    removeButton.setBounds (getWidth() - 24, 4, 20, 20);
    bypassButton.setBounds (getWidth() - 46, 4, 20, 20);
    int y = kHeaderH + 8;
    for (auto& k : knobs)
    {
        k->setBounds ((getWidth() - 64) / 2, y, 64, 68);
        y += 72;
    }
}

void ModuleCard::mouseDown (const MouseEvent& e)
{
    dragging = e.y < kHeaderH;
    if (dragging)
    {
        toFront (false);
        setMouseCursor (MouseCursor::DraggingHandCursor);
        repaint();
    }
}

void ModuleCard::mouseDrag (const MouseEvent& e)
{
    if (dragging && onDragMove)
        onDragMove (*this, e.getDistanceFromDragStartX());
}

void ModuleCard::mouseUp (const MouseEvent& e)
{
    if (! dragging) return;
    dragging = false;
    setMouseCursor (MouseCursor::NormalCursor);
    repaint();
    if (onDragEnd)
        onDragEnd (*this, e.getDistanceFromDragStartX());
}

//==============================================================================
ChainEditor::ChainEditor (RumbleProcessor& p) : processor (p)
{
    for (int s = 0; s < kNumChains; ++s)
    {
        auto& b = slotButtons[(size_t) s];
        b.setButtonText ("CHAIN " + String (s + 1));
        b.setRadioGroupId (0x5107);
        b.setClickingTogglesState (true);
        b.setTooltip ("Edit chain " + String (s + 1));
        b.onClick = [this, s] { if (slotButtons[(size_t) s].getToggleState()) setSlot (s); };
        addAndMakeVisible (b);
    }
    for (int t = 0; t < kNumModuleTypes; ++t)
    {
        auto& b = addButtons[(size_t) t];
        b.setButtonText ("+ " + typeLabel ((ModuleType) t));
        b.setTooltip ("Adds a " + typeLabel ((ModuleType) t) + " module at the end of the chain (up to " + String (kMaxModules) + ")");
        b.onClick = [this, t] { processor.addModule (slot, (ModuleType) t); };
        addAndMakeVisible (b);
    }
    randomButton.setTooltip ("Builds a new random chain in this slot");
    randomButton.onClick = [this] { processor.randomiseChain (slot); };
    doneButton.setTooltip ("Back to the chains");
    doneButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (randomButton);
    addAndMakeVisible (doneButton);
    setSlot (0);
}

void ChainEditor::setSlot (int s)
{
    slot = jlimit (0, kNumChains - 1, s);
    slotButtons[(size_t) slot].setToggleState (true, dontSendNotification);
    shown.clear();
    cards.clear();
    refresh();
}

void ChainEditor::refresh()
{
    const auto& chain = processor.getChain (slot);
    bool sameStructure = chain.modules.size() == shown.size() && ! cards.empty() == ! shown.empty();
    for (size_t i = 0; sameStructure && i < shown.size(); ++i)
        sameStructure = shown[i].type == chain.modules[i].type;

    if (! sameStructure || cards.size() != chain.modules.size())
        rebuild();
    else
        for (size_t i = 0; i < cards.size(); ++i)
            cards[i]->updateValues (chain.modules[i]);

    shown = chain.modules;
    for (auto& b : addButtons)
        b.setEnabled ((int) chain.modules.size() < kMaxModules);
    repaint();
}

void ChainEditor::rebuild()
{
    cards.clear();
    const auto& chain = processor.getChain (slot);
    for (int i = 0; i < (int) chain.modules.size(); ++i)
    {
        auto card = std::make_unique<ModuleCard> (processor, slot, i, chain.modules[(size_t) i]);
        card->onDragMove = [this] (ModuleCard& c, int dx)
        {
            const int x = kCardsX + c.index * (ModuleCard::kWidth + kCardGap) + dx;
            dropIndex = targetIndexFor (x + ModuleCard::kWidth / 2);
            layoutCards (c.index, x);
            repaint();
        };
        card->onDragEnd = [this] (ModuleCard& c, int dx)
        {
            const int x = kCardsX + c.index * (ModuleCard::kWidth + kCardGap) + dx;
            const int to = targetIndexFor (x + ModuleCard::kWidth / 2);
            const int from = c.index;
            dropIndex = -1;
            if (to != from)
                MessageManager::callAsync ([this, from, to] { processor.moveModule (slot, from, to); });
            else
                layoutCards();
            repaint();
        };
        addAndMakeVisible (*card);
        cards.push_back (std::move (card));
    }
    layoutCards();
}

int ChainEditor::targetIndexFor (int x) const
{
    const int pitch = ModuleCard::kWidth + kCardGap;
    return jlimit (0, jmax (0, (int) cards.size() - 1), (x - kCardsX) / pitch);
}

void ChainEditor::layoutCards (int draggingIndex, int dragX)
{
    const int pitch = ModuleCard::kWidth + kCardGap;
    const int h = getHeight() - kCardsY - 30;
    for (int i = 0; i < (int) cards.size(); ++i)
    {
        int pos = i;
        if (draggingIndex >= 0 && i != draggingIndex && dropIndex >= 0)
        {
            if (i > draggingIndex && i <= dropIndex) pos = i - 1;
            else if (i < draggingIndex && i >= dropIndex) pos = i + 1;
        }
        const int x = i == draggingIndex ? dragX : kCardsX + pos * pitch;
        cards[(size_t) i]->setBounds (x, kCardsY, ModuleCard::kWidth, h);
    }
}

void ChainEditor::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (b.translated (0.0f, 2.0f), 6.0f);
    g.setGradientFill (ColourGradient (Colour (0xff18181a), 0.0f, 0.0f, Colour (0xff0c0c0d), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (VirusColours::accent.withAlpha (0.35f));
    g.drawRoundedRectangle (b.reduced (0.5f), 6.0f, 1.0f);

    const auto& chain = processor.getChain (slot);
    g.setFont (CustomLookAndFeel::uiFont (12.0f, true));
    g.setColour (VirusColours::headerText);
    g.drawFittedText (String (chain.name).toUpperCase() + (chain.active ? String() : String ("  (empty)")),
                Rectangle<int> (16 + 3 * 74 + 6, 10, 226, 24), Justification::centredLeft, 1, 0.7f);

    // signal flow: PUNCH -> modules -> OUT
    g.setFont (CustomLookAndFeel::uiFont (10.0f, true));
    g.setColour (VirusColours::dimText);
    const int pitch = ModuleCard::kWidth + kCardGap;
    for (int i = 0; i + 1 < (int) cards.size(); ++i)
    {
        const float ax = (float) (kCardsX + (i + 1) * pitch - kCardGap / 2), ay = (float) kCardsY + 14.0f;
        Path arrow;
        arrow.addTriangle (ax - 3.0f, ay - 4.0f, ax - 3.0f, ay + 4.0f, ax + 3.0f, ay);
        g.fillPath (arrow);
    }

    if (dropIndex >= 0 && ! cards.empty())
    {
        g.setColour (VirusColours::accent);
        const int x = kCardsX + dropIndex * pitch - kCardGap / 2;
        g.fillRect (x - 1, kCardsY - 4, 3, getHeight() - kCardsY - 26);
    }

    if (cards.empty())
    {
        g.setFont (CustomLookAndFeel::uiFont (12.0f));
        g.drawText ("No modules. Add one with the buttons above (a chain usually starts with a Reverb).",
                    getLocalBounds().withTrimmedTop (kCardsY), Justification::centred);
    }

    g.setFont (CustomLookAndFeel::uiFont (10.5f));
    g.setColour (VirusColours::labelText.withAlpha (0.8f));
    g.drawText ("The punch runs through the modules from left to right. Drag a module's title to move it. "
                "Knobs move in steps of 1; double-click resets. The chain's macros (Space / Drive / Tone) move these values automatically.",
                getLocalBounds().removeFromBottom (24).reduced (16, 0), Justification::centredLeft);
}

void ChainEditor::resized()
{
    int x = 16;
    for (auto& b : slotButtons)
    {
        b.setBounds (x, 10, 70, 24);
        x += 74;
    }
    x = getWidth() - 16 - 70;
    doneButton.setBounds (x, 10, 70, 24);
    x -= 82;
    randomButton.setBounds (x, 10, 76, 24);
    for (int t = kNumModuleTypes - 1; t >= 0; --t)
    {
        const int w = t == (int) ModuleType::Distortion ? 96 : t == (int) ModuleType::Filter ? 100 : 76;
        x -= w + 6;
        addButtons[(size_t) t].setBounds (x, 10, w, 24);
    }
    layoutCards();
}
