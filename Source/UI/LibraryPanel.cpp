#include "LibraryPanel.h"

using namespace juce;
using rpreset::Level;

namespace
{
    String levelDescription (Level l)
    {
        switch (l)
        {
            case Level::Global: return "Global presets hold the whole instrument. Locked sections keep their settings.";
            case Level::Chains: return "Chains presets hold all three rumble chains and the processing stage.";
            case Level::Chain:  return "Chain presets hold one rumble chain: its modules and macros. Pick the slot it loads into.";
            case Level::Blend:  return "Blend presets hold the Blend tab: punch, volume shaping, levels, clipper, phase and bands.";
        }
        return {};
    }
}

LibraryPanel::LibraryPanel (RumbleProcessor& p) : processor (p)
{
    for (int l = 0; l < rpreset::kNumLevels; ++l)
    {
        auto& b = levelButtons[(size_t) l];
        b.setButtonText (rpreset::levelName ((Level) l).toUpperCase());
        b.setRadioGroupId (0x11b0);
        b.setClickingTogglesState (true);
        b.onClick = [this, l] { if (levelButtons[(size_t) l].getToggleState()) showLevel ((Level) l, slotBox.getSelectedItemIndex()); };
        addAndMakeVisible (b);
    }
    for (int c = 0; c < rumble::kNumChains; ++c)
        slotBox.addItem ("into Rumble " + String (c + 1), c + 1);
    slotBox.setSelectedItemIndex (0, dontSendNotification);
    slotBox.setTooltip ("The chain slot a Chain preset loads into (and saves from)");
    slotBox.onChange = [this] { updateButtons(); repaint(); };
    addAndMakeVisible (slotBox);

    favOnlyButton.setClickingTogglesState (true);
    favOnlyButton.setTooltip ("Show only favourites");
    favOnlyButton.onClick = [this] { refreshList(); };
    addAndMakeVisible (favOnlyButton);

    list.setModel (this);
    list.setRowHeight (24);
    list.setColour (ListBox::backgroundColourId, Colours::transparentBlack);
    list.setColour (ListBox::outlineColourId, Colours::transparentBlack);
    addAndMakeVisible (list);

    loadButton.setTooltip ("Load the selected preset (or double-click it)");
    loadButton.onClick = [this] { loadSelected(); };
    saveButton.setTooltip ("Save the current settings of this level as a new preset");
    saveButton.onClick = [this] { PresetBar::askToSave (processor, level, jmax (0, slotBox.getSelectedItemIndex()), getTopLevelComponent()); };
    renameButton.onClick = [this] { renameSelected(); };
    deleteButton.onClick = [this] { deleteSelected(); };
    favButton.setTooltip ("Mark / unmark the selected preset as a favourite");
    favButton.onClick = [this]
    {
        if (auto* pr = selected())
        {
            processor.presets.setFavourite (level, pr->name, ! processor.presets.isFavourite (level, pr->name));
            refreshList();
        }
    };
    folderButton.setTooltip ("Show the preset folder (Documents/TechnoRumble/Presets)");
    folderButton.onClick = [this]
    {
        auto folder = processor.presets.folderFor (level);
        folder.createDirectory();
        folder.startAsProcess();
    };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    for (auto* b : { &loadButton, &saveButton, &renameButton, &deleteButton, &favButton, &folderButton, &closeButton })
        addAndMakeVisible (b);

    showLevel (Level::Global);
}

void LibraryPanel::showLevel (Level l, int slot)
{
    level = l;
    levelButtons[(size_t) l].setToggleState (true, dontSendNotification);
    if (slot >= 0) slotBox.setSelectedItemIndex (jlimit (0, rumble::kNumChains - 1, slot), dontSendNotification);
    slotBox.setVisible (l == Level::Chain);
    list.deselectAllRows();
    refreshList();
}

void LibraryPanel::refreshList()
{
    const String keep = selected() != nullptr ? selected()->name : String();
    presets.clear();
    for (auto& pr : processor.presets.list (level))
        if (! favOnlyButton.getToggleState() || processor.presets.isFavourite (level, pr.name))
            presets.push_back (pr);
    list.updateContent();

    int row = -1;
    const auto current = processor.getPresetName (level, jmax (0, slotBox.getSelectedItemIndex()));
    for (int i = 0; i < (int) presets.size(); ++i)
        if (presets[(size_t) i].name == (keep.isNotEmpty() ? keep : current))
            row = i;
    list.selectRow (row);
    list.repaint();
    updateButtons();
    repaint();
}

const rpreset::Preset* LibraryPanel::selected() const
{
    const int r = list.getSelectedRow();
    return r >= 0 && r < (int) presets.size() ? &presets[(size_t) r] : nullptr;
}

void LibraryPanel::updateButtons()
{
    const auto* pr = selected();
    loadButton.setEnabled (pr != nullptr);
    favButton.setEnabled (pr != nullptr);
    renameButton.setEnabled (pr != nullptr && ! pr->factory);
    deleteButton.setEnabled (pr != nullptr && ! pr->factory);
    favButton.setButtonText (pr != nullptr && processor.presets.isFavourite (level, pr->name) ? "Unfavourite" : "Favourite");
}

void LibraryPanel::loadSelected()
{
    if (auto* pr = selected())
    {
        String err;
        if (! processor.loadPreset (*pr, jmax (0, slotBox.getSelectedItemIndex()), err))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Load preset", err);
        list.repaint();
    }
}

void LibraryPanel::renameSelected()
{
    auto* pr = selected();
    if (pr == nullptr || pr->factory) return;
    auto* w = new AlertWindow ("Rename preset", "New name:", MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", pr->name);
    w->addButton ("Rename", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    const auto preset = *pr;
    w->enterModalState (true, ModalCallbackFunction::create ([this, preset, w] (int result)
    {
        if (result != 1) return;
        String err;
        if (! processor.presets.rename (preset, w->getTextEditorContents ("name"), err))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Rename preset", err);
        refreshList();
    }), true);
}

void LibraryPanel::deleteSelected()
{
    auto* pr = selected();
    if (pr == nullptr || pr->factory) return;
    const auto preset = *pr;
    auto options = MessageBoxOptions().withIconType (MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Delete preset")
                                      .withMessage ("Delete \"" + preset.name + "\"? This can't be undone.")
                                      .withButton ("Delete").withButton ("Cancel")
                                      .withAssociatedComponent (this);
    AlertWindow::showAsync (options, [this, preset] (int result)
    {
        if (result != 1) return;
        String err;
        if (! processor.presets.remove (preset, err))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Delete preset", err);
        refreshList();
    });
}

int LibraryPanel::getNumRows()   { return (int) presets.size(); }

void LibraryPanel::paintListBoxItem (int row, Graphics& g, int width, int height, bool isSelected)
{
    if (row < 0 || row >= (int) presets.size()) return;
    const auto& pr = presets[(size_t) row];
    auto r = Rectangle<int> (0, 0, width, height).toFloat().reduced (2.0f, 1.0f);
    if (isSelected)
    {
        g.setGradientFill (ColourGradient (VirusColours::accentButtonTop, 0.0f, r.getY(), VirusColours::accentButtonBottom, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 3.0f);
    }
    else if (row % 2 == 1)
    {
        g.setColour (Colours::white.withAlpha (0.025f));
        g.fillRect (r);
    }

    const bool current = pr.name == processor.getPresetName (level, jmax (0, slotBox.getSelectedItemIndex()));
    const bool fav = processor.presets.isFavourite (level, pr.name);
    IconButton::drawIcon (g, IconButton::Icon::Star, r.removeFromLeft (24.0f).reduced (5.0f),
                          fav ? (isSelected ? Colours::white : VirusColours::accent) : Colours::white.withAlpha (0.12f));
    g.setFont (CustomLookAndFeel::uiFont (12.5f, current));
    g.setColour (isSelected ? Colours::white : current ? VirusColours::accent : VirusColours::lightGrey);
    g.drawText (pr.name, r.withTrimmedRight (80.0f), Justification::centredLeft);
    g.setFont (CustomLookAndFeel::uiFont (10.0f));
    g.setColour (isSelected ? Colours::white.withAlpha (0.85f) : VirusColours::dimText);
    g.drawText (pr.factory ? "FACTORY" : "USER", r.removeFromRight (76.0f), Justification::centredRight);
}

void LibraryPanel::listBoxItemClicked (int row, const MouseEvent& e)
{
    // a click on the star toggles the favourite
    if (e.x < 26 && row >= 0 && row < (int) presets.size())
    {
        const auto& pr = presets[(size_t) row];
        processor.presets.setFavourite (level, pr.name, ! processor.presets.isFavourite (level, pr.name));
        list.repaint();
    }
    updateButtons();
}

void LibraryPanel::listBoxItemDoubleClicked (int, const MouseEvent&)   { loadSelected(); }

String LibraryPanel::getTooltipForRow (int row)
{
    if (row < 0 || row >= (int) presets.size()) return {};
    return presets[(size_t) row].name + ": double-click to load. Click the star to mark it as a favourite.";
}

void LibraryPanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (b.translated (0.0f, 2.0f), 6.0f);
    g.setGradientFill (ColourGradient (Colour (0xff18181a), 0.0f, 0.0f, Colour (0xff0c0c0d), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (VirusColours::accent.withAlpha (0.35f));
    g.drawRoundedRectangle (b.reduced (0.5f), 6.0f, 1.0f);

    g.setFont (CustomLookAndFeel::uiFont (15.0f, true));
    g.setColour (VirusColours::headerText);
    g.drawText ("LIBRARY", Rectangle<int> (16, 10, 100, 26), Justification::centredLeft);

    CustomLookAndFeel::drawInsetBox (g, list.getBounds().toFloat().expanded (3.0f), 4.0f);

    g.setFont (CustomLookAndFeel::uiFont (11.0f));
    g.setColour (VirusColours::labelText);
    auto info = Rectangle<int> (getWidth() - 236, 280, 220, 200);
    g.drawFittedText (levelDescription (level) + "\n\nFactory presets are read-only. Your presets are saved as files in "
                      "Documents/TechnoRumble/Presets/" + rpreset::levelName (level) + ", so you can copy and share them.",
                      info, Justification::topLeft, 10);
    if (presets.empty())
    {
        g.setColour (VirusColours::dimText);
        g.drawText (favOnlyButton.getToggleState() ? "No favourites yet" : "No presets", list.getBounds(), Justification::centred);
    }
}

void LibraryPanel::resized()
{
    int x = 120;
    for (auto& b : levelButtons)
    {
        b.setBounds (x, 10, 84, 26);
        x += 88;
    }
    slotBox.setBounds (x + 8, 12, 130, 22);
    closeButton.setBounds (getWidth() - 16 - 70, 10, 70, 26);
    favOnlyButton.setBounds (getWidth() - 16 - 70 - 104, 10, 96, 26);

    list.setBounds (16, 50, getWidth() - 16 - 260, getHeight() - 66);

    const int bx = getWidth() - 236;
    int y = 50;
    for (auto* b : { &loadButton, &saveButton, &renameButton, &deleteButton, &favButton, &folderButton })
    {
        b->setBounds (bx, y, 220, 30);
        y += 36;
    }
}
