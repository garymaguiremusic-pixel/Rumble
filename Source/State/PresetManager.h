#pragma once

#include <juce_core/juce_core.h>
#include <vector>

/**
    Presets on four levels:
      Global  - the whole instrument
      Chains  - all three rumble chains plus the processing stage
      Chain   - one rumble chain (its modules and macros)
      Blend   - everything on the Blend tab (punch, ducking shapes, levels, clipper, phase, bands)
    Files are versioned JSON in Documents/TechnoRumble/Presets/<Level>/<name>.trpreset.
    Factory presets are built in and read-only. The data part of a preset is produced and
    consumed by the processor (captureLevel / applyLevel), so this class only deals with files,
    names, favourites and format versions.
*/
namespace rpreset
{
    enum class Level { Global = 0, Chains, Chain, Blend };
    constexpr int kNumLevels = 4;

    juce::String levelName (Level);
    juce::String fileExtension();

    struct Preset
    {
        juce::String name;
        Level level = Level::Global;
        bool factory = false;
        juce::File file;        // user presets
        juce::var data;         // factory presets (user presets are read on load)
    };

    class PresetManager
    {
    public:
        static constexpr int kFormatVersion = 1;

        PresetManager();
        explicit PresetManager (const juce::File& rootFolder);

        juce::File getRoot() const                     { return root; }
        juce::File folderFor (Level) const;

        /** Factory presets first (in their built-in order), then user presets A-Z. */
        std::vector<Preset> list (Level) const;

        /** Reads the preset's data (migrated to the current format). Returns false on errors. */
        bool load (const Preset&, juce::var& data, juce::String& error) const;

        bool save (Level, const juce::String& name, const juce::var& data, juce::String& error);
        bool rename (const Preset&, const juce::String& newName, juce::String& error);
        bool remove (const Preset&, juce::String& error);

        bool isFavourite (Level, const juce::String& name) const;
        void setFavourite (Level, const juce::String& name, bool);

        /** File format: wraps / unwraps data with the format header and version. */
        static juce::var wrap (Level, const juce::String& name, const juce::var& data);
        static bool unwrap (const juce::var& file, Level expected, juce::var& data, juce::String& error);

        /** Upgrades data written by older versions (the migration path for future formats). */
        static juce::var migrate (const juce::var& data, int fromVersion);

        static juce::String legalName (const juce::String&);

    private:
        void loadFavourites();
        void saveFavourites() const;

        juce::File root;
        juce::StringArray favourites;   // "Level/Name"
    };

    /** Built-in presets (FactoryPresets.cpp). */
    std::vector<Preset> factoryPresets (Level);
}
