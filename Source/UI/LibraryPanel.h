#pragma once

#include "Widgets.h"

//==============================================================================
/** Preset browser on all four levels: factory and user presets, favourites, load / save /
    rename / delete. Shown over the main page. */
class LibraryPanel : public juce::Component,
                     private juce::ListBoxModel
{
public:
    explicit LibraryPanel (RumbleProcessor&);

    void showLevel (rpreset::Level, int slot = 0);
    void refreshList();

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onClose;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int) override       { loadSelected(); }
    juce::String getTooltipForRow (int row) override;

    const rpreset::Preset* selected() const;
    void loadSelected();
    void renameSelected();
    void deleteSelected();
    void updateButtons();

    RumbleProcessor& processor;
    rpreset::Level level = rpreset::Level::Global;
    std::vector<rpreset::Preset> presets;
    std::array<juce::TextButton, rpreset::kNumLevels> levelButtons;
    juce::ComboBox slotBox;
    juce::TextButton favOnlyButton { "FAVOURITES" };
    juce::ListBox list;
    juce::TextButton loadButton { "Load" }, saveButton { "Save current as..." }, renameButton { "Rename..." },
                     deleteButton { "Delete" }, favButton { "Favourite" }, folderButton { "Open folder" }, closeButton { "CLOSE" };
};
