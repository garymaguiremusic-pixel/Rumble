#include "PresetManager.h"

using namespace juce;

namespace rpreset
{
    String levelName (Level l)
    {
        switch (l)
        {
            case Level::Global: return "Global";
            case Level::Chains: return "Chains";
            case Level::Chain:  return "Chain";
            case Level::Blend:  return "Blend";
        }
        return "Global";
    }

    String fileExtension() { return ".trpreset"; }

    PresetManager::PresetManager()
        : PresetManager (File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("TechnoRumble").getChildFile ("Presets"))
    {
    }

    PresetManager::PresetManager (const File& rootFolder) : root (rootFolder)
    {
        loadFavourites();
    }

    File PresetManager::folderFor (Level l) const   { return root.getChildFile (levelName (l)); }

    String PresetManager::legalName (const String& s)
    {
        return File::createLegalFileName (s.trim()).substring (0, 64);
    }

    std::vector<Preset> PresetManager::list (Level l) const
    {
        auto out = factoryPresets (l);
        Array<File> files;
        const auto folder = folderFor (l);
        if (folder.isDirectory())
            files = folder.findChildFiles (File::findFiles, false, "*" + fileExtension());
        std::sort (files.begin(), files.end(), [] (const File& a, const File& b)
                   { return a.getFileNameWithoutExtension().compareIgnoreCase (b.getFileNameWithoutExtension()) < 0; });
        for (auto& f : files)
        {
            Preset p;
            p.name = f.getFileNameWithoutExtension();
            p.level = l;
            p.factory = false;
            p.file = f;
            out.push_back (p);
        }
        return out;
    }

    bool PresetManager::load (const Preset& p, var& data, String& error) const
    {
        if (p.factory)
        {
            data = p.data;
            return true;
        }
        const auto parsed = JSON::parse (p.file.loadFileAsString());
        return unwrap (parsed, p.level, data, error);
    }

    bool PresetManager::save (Level l, const String& name, const var& data, String& error)
    {
        const auto clean = legalName (name);
        if (clean.isEmpty())
        {
            error = "Please give the preset a name.";
            return false;
        }
        for (auto& f : factoryPresets (l))
            if (f.name.equalsIgnoreCase (clean))
            {
                error = "\"" + clean + "\" is a factory preset name. Please choose another name.";
                return false;
            }

        const auto folder = folderFor (l);
        if (! folder.createDirectory())
        {
            error = "Could not create " + folder.getFullPathName();
            return false;
        }
        const auto file = folder.getChildFile (clean + fileExtension());
        if (! file.replaceWithText (JSON::toString (wrap (l, clean, data))))
        {
            error = "Could not write " + file.getFullPathName();
            return false;
        }
        return true;
    }

    bool PresetManager::rename (const Preset& p, const String& newName, String& error)
    {
        if (p.factory)
        {
            error = "Factory presets are read-only.";
            return false;
        }
        var data;
        if (! load (p, data, error))
            return false;
        const auto clean = legalName (newName);
        if (clean.isEmpty() || clean == p.name)
            return clean == p.name;
        if (! save (p.level, clean, data, error))
            return false;
        const bool fav = isFavourite (p.level, p.name);
        p.file.deleteFile();
        setFavourite (p.level, p.name, false);
        if (fav) setFavourite (p.level, clean, true);
        return true;
    }

    bool PresetManager::remove (const Preset& p, String& error)
    {
        if (p.factory)
        {
            error = "Factory presets are read-only.";
            return false;
        }
        if (! p.file.deleteFile())
        {
            error = "Could not delete " + p.file.getFullPathName();
            return false;
        }
        setFavourite (p.level, p.name, false);
        return true;
    }

    bool PresetManager::isFavourite (Level l, const String& name) const
    {
        return favourites.contains (levelName (l) + "/" + name);
    }

    void PresetManager::setFavourite (Level l, const String& name, bool fav)
    {
        const auto key = levelName (l) + "/" + name;
        if (fav) favourites.addIfNotAlreadyThere (key);
        else     favourites.removeString (key);
        saveFavourites();
    }

    void PresetManager::loadFavourites()
    {
        const auto v = JSON::parse (root.getChildFile ("favourites.json").loadFileAsString());
        favourites.clear();
        if (auto* a = v.getArray())
            for (auto& s : *a)
                favourites.add (s.toString());
    }

    void PresetManager::saveFavourites() const
    {
        Array<var> a;
        for (auto& s : favourites) a.add (s);
        root.createDirectory();
        root.getChildFile ("favourites.json").replaceWithText (JSON::toString (var (a)));
    }

    var PresetManager::wrap (Level l, const String& name, const var& data)
    {
        auto* o = new DynamicObject();
        o->setProperty ("format", "TechnoRumble preset");
        o->setProperty ("version", kFormatVersion);
        o->setProperty ("level", levelName (l));
        o->setProperty ("name", name);
        o->setProperty ("data", data);
        return var (o);
    }

    bool PresetManager::unwrap (const var& file, Level expected, var& data, String& error)
    {
        if (! file.isObject() || file.getProperty ("format", "").toString() != "TechnoRumble preset")
        {
            error = "Not a TechnoRumble preset.";
            return false;
        }
        if (file.getProperty ("level", "").toString() != levelName (expected))
        {
            error = "This is a " + file.getProperty ("level", "").toString() + " preset, not a " + levelName (expected) + " preset.";
            return false;
        }
        const int version = (int) file.getProperty ("version", 0);
        if (version > kFormatVersion)
        {
            error = "This preset was made by a newer version of TechnoRumble.";
            return false;
        }
        data = migrate (file.getProperty ("data", var()), version);
        return true;
    }

    var PresetManager::migrate (const var& data, int fromVersion)
    {
        // Version 1 is the first format. Future versions upgrade step by step here, e.g.
        //   if (fromVersion < 2) { ...rename / convert properties... }
        ignoreUnused (fromVersion);
        return data;
    }
}
