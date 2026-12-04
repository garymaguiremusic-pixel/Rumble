#include "Widgets.h"

using namespace juce;
using rpreset::Level;

//==============================================================================
IconButton::IconButton (Icon i, const String& tooltip, bool toggle) : Button (tooltip), icon (i)
{
    setTooltip (tooltip);
    setClickingTogglesState (toggle);
}

void IconButton::paintButton (Graphics& g, bool highlighted, bool down)
{
    auto b = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();

    Colour top = on ? VirusColours::accentButtonTop : VirusColours::buttonTop;
    Colour bottom = on ? VirusColours::accentButtonBottom : VirusColours::buttonBottom;
    if (highlighted) { top = top.brighter (0.12f); bottom = bottom.brighter (0.12f); }
    if (down)        std::swap (top, bottom);

    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (0.0f, 1.0f), 3.0f);
    g.setGradientFill (ColourGradient (top, 0.0f, b.getY(), bottom, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 3.0f);
    g.setColour (Colours::white.withAlpha (0.16f));
    g.drawHorizontalLine ((int) b.getY() + 1, b.getX() + 3.0f, b.getRight() - 3.0f);
    g.setColour (VirusColours::bevelDark);
    g.drawRoundedRectangle (b, 3.0f, 1.0f);

    const float s = jmin (b.getWidth(), b.getHeight()) * 0.62f;
    const auto iconArea = Rectangle<float> (s, s).withCentre (b.getCentre());
    const auto colour = (on ? Colours::white : VirusColours::buttonText).withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f);
    drawIcon (g, icon, iconArea, colour);
}

void IconButton::drawIcon (Graphics& g, Icon icon, Rectangle<float> r, Colour c)
{
    g.setColour (c);
    const float w = r.getWidth(), h = r.getHeight(), x = r.getX(), y = r.getY();
    const float stroke = jmax (1.2f, w * 0.12f);
    const PathStrokeType pst (stroke, PathStrokeType::curved, PathStrokeType::rounded);
    Path p;

    switch (icon)
    {
        case Icon::Lock:
        {
            auto body = Rectangle<float> (x + w * 0.15f, y + h * 0.45f, w * 0.7f, h * 0.5f);
            g.fillRoundedRectangle (body, w * 0.08f);
            p.addCentredArc (r.getCentreX(), y + h * 0.45f, w * 0.22f, h * 0.3f, 0.0f, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
            g.strokePath (p, pst);
            break;
        }
        case Icon::Power:
        case Icon::Bypass:
            p.addCentredArc (r.getCentreX(), r.getCentreY() + h * 0.05f, w * 0.38f, h * 0.38f, 0.0f, 0.6f, MathConstants<float>::twoPi - 0.6f, true);
            p.startNewSubPath (r.getCentreX(), y);
            p.lineTo (r.getCentreX(), r.getCentreY());
            g.strokePath (p, pst);
            break;
        case Icon::Solo:
            g.setFont (CustomLookAndFeel::uiFont (h * 1.05f, true));
            g.drawText ("S", r.expanded (2.0f), Justification::centred);
            break;
        case Icon::Close:
            p.startNewSubPath (x + w * 0.2f, y + h * 0.2f); p.lineTo (x + w * 0.8f, y + h * 0.8f);
            p.startNewSubPath (x + w * 0.8f, y + h * 0.2f); p.lineTo (x + w * 0.2f, y + h * 0.8f);
            g.strokePath (p, pst);
            break;
        case Icon::Dots:
            for (int i = 0; i < 3; ++i)
                g.fillEllipse (x + w * (0.12f + 0.32f * (float) i), r.getCentreY() - w * 0.09f, w * 0.18f, w * 0.18f);
            break;
        case Icon::Dice:
        {
            g.drawRoundedRectangle (r.reduced (w * 0.05f), w * 0.18f, stroke * 0.8f);
            const float d = w * 0.16f;
            for (auto [fx, fy] : { std::pair<float, float> { 0.3f, 0.3f }, { 0.5f, 0.5f }, { 0.7f, 0.7f }, { 0.7f, 0.3f }, { 0.3f, 0.7f } })
                g.fillEllipse (x + w * fx - d * 0.5f, y + h * fy - d * 0.5f, d, d);
            break;
        }
        case Icon::Save:
        {
            auto o = r.reduced (w * 0.08f);
            p.startNewSubPath (o.getX(), o.getY());
            p.lineTo (o.getRight() - w * 0.2f, o.getY());
            p.lineTo (o.getRight(), o.getY() + w * 0.2f);
            p.lineTo (o.getRight(), o.getBottom());
            p.lineTo (o.getX(), o.getBottom());
            p.closeSubPath();
            g.strokePath (p, PathStrokeType (stroke * 0.8f));
            g.fillRect (o.getX() + w * 0.22f, o.getY(), w * 0.4f, h * 0.28f);
            g.drawRect (Rectangle<float> (o.getX() + w * 0.2f, o.getBottom() - h * 0.38f, w * 0.44f, h * 0.38f), stroke * 0.7f);
            break;
        }
        case Icon::Prev:
            p.startNewSubPath (x + w * 0.65f, y + h * 0.15f); p.lineTo (x + w * 0.3f, r.getCentreY()); p.lineTo (x + w * 0.65f, y + h * 0.85f);
            g.strokePath (p, pst);
            break;
        case Icon::Next:
            p.startNewSubPath (x + w * 0.35f, y + h * 0.15f); p.lineTo (x + w * 0.7f, r.getCentreY()); p.lineTo (x + w * 0.35f, y + h * 0.85f);
            g.strokePath (p, pst);
            break;
        case Icon::Edit:
            for (int i = 0; i < 3; ++i)
            {
                const float ly = y + h * (0.2f + 0.3f * (float) i);
                g.drawLine (x + w * 0.1f, ly, x + w * 0.9f, ly, stroke * 0.7f);
                const float kx = x + w * (i == 1 ? 0.65f : i == 0 ? 0.3f : 0.5f);
                g.fillEllipse (kx - w * 0.11f, ly - w * 0.11f, w * 0.22f, w * 0.22f);
            }
            break;
        case Icon::Plus:
            p.startNewSubPath (r.getCentreX(), y + h * 0.15f); p.lineTo (r.getCentreX(), y + h * 0.85f);
            p.startNewSubPath (x + w * 0.15f, r.getCentreY()); p.lineTo (x + w * 0.85f, r.getCentreY());
            g.strokePath (p, pst);
            break;
        case Icon::Folder:
            p.startNewSubPath (x, y + h * 0.2f);
            p.lineTo (x + w * 0.4f, y + h * 0.2f);
            p.lineTo (x + w * 0.5f, y + h * 0.32f);
            p.lineTo (x + w, y + h * 0.32f);
            p.lineTo (x + w, y + h * 0.85f);
            p.lineTo (x, y + h * 0.85f);
            p.closeSubPath();
            g.strokePath (p, PathStrokeType (stroke * 0.8f));
            break;
        case Icon::Star:
            p.addStar (r.getCentre(), 5, w * 0.22f, w * 0.5f, 0.0f);
            g.fillPath (p);
            break;
        case Icon::Play:
            p.addTriangle (x + w * 0.25f, y + h * 0.15f, x + w * 0.25f, y + h * 0.85f, x + w * 0.85f, r.getCentreY());
            g.fillPath (p);
            break;
        case Icon::Undo:
        case Icon::Redo:
        {
            const bool redo = icon == Icon::Redo;
            p.addCentredArc (r.getCentreX(), r.getCentreY() + h * 0.08f, w * 0.34f, h * 0.3f, 0.0f,
                             redo ? -1.9f : 1.9f, redo ? 1.4f : -1.4f, true);
            g.strokePath (p, pst);
            const float ax = redo ? x + w * 0.83f : x + w * 0.17f, ay = r.getCentreY() - h * 0.02f;
            Path head;
            head.addTriangle (ax - w * 0.16f, ay, ax + w * 0.16f, ay, ax, ay + h * 0.26f);
            g.fillPath (head);
            break;
        }
        case Icon::Library:
            for (int i = 0; i < 3; ++i)
                g.fillRect (x + w * (0.1f + 0.28f * (float) i), y + h * 0.1f, w * 0.18f, h * 0.8f);
            break;
    }
}

//==============================================================================
Colour moduleColour (rumble::ModuleType t)
{
    switch (t)
    {
        case rumble::ModuleType::Reverb:     return VirusColours::accent;
        case rumble::ModuleType::Delay:      return VirusColours::accentLight;
        case rumble::ModuleType::Distortion: return Colour (0xffff5a2a);
        case rumble::ModuleType::Filter:     return Colour (0xffffb062);
        case rumble::ModuleType::Gain:
        case rumble::ModuleType::Count:
        default:                             return VirusColours::lightGrey;
    }
}

void drawModuleIcon (Graphics& g, rumble::ModuleType t, Rectangle<float> r, Colour c)
{
    g.setColour (c);
    const float w = r.getWidth(), h = r.getHeight(), x = r.getX(), y = r.getY();
    const PathStrokeType pst (jmax (1.2f, w * 0.1f), PathStrokeType::curved, PathStrokeType::rounded);
    Path p;
    switch (t)
    {
        case rumble::ModuleType::Reverb:
            // three decaying waves
            for (int i = 0; i < 3; ++i)
            {
                const float yy = y + h * (0.25f + 0.25f * (float) i);
                const float amp = h * 0.12f * (1.0f - 0.25f * (float) i);
                p.startNewSubPath (x, yy);
                p.cubicTo (x + w * 0.25f, yy - amp, x + w * 0.5f, yy + amp, x + w * 0.75f, yy - amp * 0.5f);
                p.lineTo (x + w, yy);
            }
            g.strokePath (p, pst);
            break;
        case rumble::ModuleType::Delay:
            for (int i = 0; i < 3; ++i)
            {
                const float d = w * (0.32f - 0.08f * (float) i);
                g.setColour (c.withAlpha (1.0f - 0.28f * (float) i));
                g.fillEllipse (x + w * (0.05f + 0.33f * (float) i), r.getCentreY() - d * 0.5f, d, d);
            }
            break;
        case rumble::ModuleType::Distortion:
            // flame / drop
            p.startNewSubPath (r.getCentreX(), y);
            p.cubicTo (x + w * 0.95f, y + h * 0.45f, x + w * 0.85f, y + h, r.getCentreX(), y + h);
            p.cubicTo (x + w * 0.15f, y + h, x + w * 0.05f, y + h * 0.45f, r.getCentreX(), y);
            g.strokePath (p, pst);
            g.fillEllipse (r.getCentreX() - w * 0.12f, y + h * 0.58f, w * 0.24f, h * 0.24f);
            break;
        case rumble::ModuleType::Filter:
            p.startNewSubPath (x, y + h * 0.35f);
            p.lineTo (x + w * 0.45f, y + h * 0.35f);
            p.cubicTo (x + w * 0.65f, y + h * 0.3f, x + w * 0.7f, y + h * 0.6f, x + w, y + h * 0.9f);
            g.strokePath (p, pst);
            break;
        case rumble::ModuleType::Gain:
        case rumble::ModuleType::Count:
        default:
            for (int i = 0; i < 4; ++i)
            {
                const float bh = h * (0.3f + 0.2f * (float) i);
                g.fillRoundedRectangle (x + w * (0.05f + 0.25f * (float) i), y + h - bh, w * 0.16f, bh, 1.0f);
            }
            break;
    }
}

//==============================================================================
PresetBar::PresetBar (RumbleProcessor& p, Level l, int s) : processor (p), level (l), slot (s)
{
    prev.onClick = [this] { processor.stepPreset (level, slot, -1); };
    next.onClick = [this] { processor.stepPreset (level, slot, +1); };
    save.onClick = [this] { askToSave (processor, level, slot, getTopLevelComponent()); };
    for (auto* b : { &prev, &next, &save })
        addAndMakeVisible (b);
    setTooltip ("Click for the " + rpreset::levelName (level) + " presets; the arrows step through them");
    refresh();
}

void PresetBar::refresh()
{
    const auto n = processor.getPresetName (level, slot);
    const bool d = processor.isPresetDirty (level, slot);
    if (n != name || d != dirty)
    {
        name = n;
        dirty = d;
        repaint();
    }
}

void PresetBar::resized()
{
    auto b = getLocalBounds();
    save.setBounds (b.removeFromRight (b.getHeight()));
    b.removeFromRight (4);
    prev.setBounds (b.removeFromLeft (b.getHeight()));
    next.setBounds (b.removeFromRight (b.getHeight()));
    nameArea = b.reduced (2, 0);
}

void PresetBar::paint (Graphics& g)
{
    CustomLookAndFeel::drawInsetBox (g, nameArea.toFloat(), 3.0f);
    g.setFont (CustomLookAndFeel::uiFont (12.0f, true));
    g.setColour (Colours::white);
    g.drawFittedText (name + (dirty ? " *" : ""), nameArea.reduced (6, 0), Justification::centred, 1, 0.8f);
}

void PresetBar::mouseDown (const MouseEvent& e)
{
    if (nameArea.contains (e.getPosition()))
        showMenu();
}

void PresetBar::showMenu()
{
    const auto list = processor.presets.list (level);
    PopupMenu menu, user, favs;
    const auto current = processor.getPresetName (level, slot);
    menu.addSectionHeader ("Factory");
    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto& pr = list[i];
        const bool fav = processor.presets.isFavourite (level, pr.name);
        auto action = [this, pr]
        {
            String err;
            if (! processor.loadPreset (pr, slot, err))
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Load preset", err);
        };
        PopupMenu::Item item ((fav ? String (CharPointer_UTF8 ("\xe2\x98\x85 ")) : String()) + pr.name);
        item.setAction (action).setTicked (pr.name == current);
        if (pr.factory) menu.addItem (item);
        else            user.addItem (item);
        if (fav) favs.addItem (PopupMenu::Item (pr.name).setAction (action));
    }
    if (user.containsAnyActiveItems())
    {
        menu.addSectionHeader ("User");
        for (PopupMenu::MenuItemIterator it (user); it.next();)
            menu.addItem (it.getItem());
    }
    if (favs.containsAnyActiveItems())
        menu.addSubMenu ("Favourites", favs);
    menu.addSeparator();
    menu.addItem ("Save as...", [this] { askToSave (processor, level, slot, getTopLevelComponent()); });
    if (onOpenLibrary)
        menu.addItem ("Open library...", [this] { onOpenLibrary(); });
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this));
}

void PresetBar::askToSave (RumbleProcessor& processor, Level level, int slot, Component* parent)
{
    auto* w = new AlertWindow ("Save " + rpreset::levelName (level) + " preset",
                               "Name for the new preset (saved in Documents/TechnoRumble/Presets):",
                               MessageBoxIconType::NoIcon, parent);
    auto suggested = processor.getPresetName (level, slot);
    if (suggested == "Init" || suggested == "Empty") suggested = "My " + rpreset::levelName (level);
    w->addTextEditor ("name", suggested);
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    w->enterModalState (true, ModalCallbackFunction::create ([&processor, level, slot, w] (int result)
    {
        if (result != 1) return;
        String err;
        if (! processor.savePreset (level, w->getTextEditorContents ("name"), slot, err))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Save preset", err);
    }), true);
}

//==============================================================================
void Bindings::knob (VirusKnob& k, const String& paramId, const String& tooltip, std::function<String (double)> describe)
{
    k.extraTooltip = tooltip;
    if (describe) k.describeValue = std::move (describe);
    knobs.push_back (std::make_unique<KnobAttachment> (*processor.apvts.getParameter (paramId), k));
}

void Bindings::combo (ComboBox& box, const String& paramId, const String& tooltip)
{
    if (auto* c = dynamic_cast<AudioParameterChoice*> (processor.apvts.getParameter (paramId)))
        box.addItemList (c->choices, 1);
    box.setTooltip (tooltip);
    combos.push_back (std::make_unique<ComboAttachment> (processor.apvts, paramId, box));
}

void Bindings::toggle (Button& b, const String& paramId, const String& tooltip)
{
    b.setClickingTogglesState (true);
    b.setTooltip (tooltip);
    buttons.push_back (std::make_unique<ButtonAttachment> (processor.apvts, paramId, b));
}

std::function<String (double)> Bindings::unit (const String& u)
{
    return [u] (double v) { return String (roundToInt (v)) + (u.isEmpty() ? String() : " " + u); };
}

std::function<String (double)> Bindings::dbInf()
{
    return [] (double v) { return v <= -60.0 ? String ("-inf dB") : (v > 0 ? "+" : "") + String (roundToInt (v)) + " dB"; };
}

std::function<String (double)> Bindings::hz()
{
    return [] (double v) { return v >= 1000.0 ? String (v / 1000.0, 2) + " kHz" : String (roundToInt (v)) + " Hz"; };
}
