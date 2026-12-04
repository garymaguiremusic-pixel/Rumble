#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "PluginProcessor.h"

using namespace juce;
using rpreset::Level;
using Catch::Approx;

namespace
{
    struct JuceInit
    {
        ScopedJuceInitialiser_GUI init;
    };

    JuceInit& juceInit()
    {
        static JuceInit j;
        return j;
    }

    void setParam (RumbleProcessor& p, const String& id, float value)
    {
        auto* param = p.apvts.getParameter (id);
        REQUIRE (param != nullptr);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    float getParam (RumbleProcessor& p, const String& id)
    {
        return p.apvts.getRawParameterValue (id)->load();
    }

    struct TempFolder
    {
        File dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("TechnoRumbleTests_" + String::toHexString (Random::getSystemRandom().nextInt()));
        TempFolder() { dir.createDirectory(); }
        ~TempFolder() { dir.deleteRecursively(); }
    };
}

TEST_CASE ("Every parameter knob moves in whole steps")
{
    juceInit();
    RumbleProcessor p;
    for (auto* param : p.getParameters())
        if (auto* f = dynamic_cast<AudioParameterFloat*> (param))
        {
            INFO (f->getParameterID());
            REQUIRE (f->getNormalisableRange().interval == 1.0f);
            const float def = f->convertFrom0to1 (static_cast<AudioProcessorParameter*> (f)->getDefaultValue());
            REQUIRE (def == std::round (def));
        }
}

TEST_CASE ("Plugin state round trip: parameters, chains, clip curve, locks")
{
    juceInit();
    TempFolder tmp;
    RumbleProcessor a;
    a.presets = rpreset::PresetManager (tmp.dir);
    setParam (a, rp::ID::procLowpass, 456.0f);
    setParam (a, rp::chainId (1, "Space"), 77.0f);
    setParam (a, rp::envId (2, "Hold"), 123.0f);
    a.randomiseChain (1);
    a.setModuleValue (0, 0, rumble::ReverbP::Decay, 42.0f);
    auto curve = a.getClipCurve();
    curve[5] = 0.123f;
    a.setClipCurve (curve);
    a.setLocked (RumbleProcessor::Lock::Blend, true);
    a.hitRateIndex = 2;

    MemoryBlock state;
    a.getStateInformation (state);

    RumbleProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (getParam (b, rp::ID::procLowpass) == 456.0f);
    REQUIRE (getParam (b, rp::chainId (1, "Space")) == 77.0f);
    REQUIRE (getParam (b, rp::envId (2, "Hold")) == 123.0f);
    for (int c = 0; c < rumble::kNumChains; ++c)
        REQUIRE (b.getChain (c) == a.getChain (c));
    REQUIRE (b.getChain (0).modules[0].values[rumble::ReverbP::Decay] == 42.0f);
    REQUIRE (b.getClipCurve()[5] == Approx (0.123f).margin (1.0e-4));
    REQUIRE (b.isLocked (RumbleProcessor::Lock::Blend));
    REQUIRE (b.hitRateIndex == 2);
}

TEST_CASE ("Chain edits: add, move, remove, bypass")
{
    juceInit();
    RumbleProcessor p;
    REQUIRE (p.getChain (0).modules.size() == 2);
    p.addModule (0, rumble::ModuleType::Distortion, 1);
    REQUIRE (p.getChain (0).modules[1].type == rumble::ModuleType::Distortion);
    p.moveModule (0, 1, 2);
    REQUIRE (p.getChain (0).modules[2].type == rumble::ModuleType::Distortion);
    p.setModuleBypass (0, 2, true);
    REQUIRE (p.getChain (0).modules[2].bypassed);
    p.removeModule (0, 2);
    REQUIRE (p.getChain (0).modules.size() == 2);
    p.setModuleValue (0, 0, rumble::ReverbP::Size, 1000.0f);   // clamped to range
    REQUIRE (p.getChain (0).modules[0].values[rumble::ReverbP::Size] == 100.0f);

    REQUIRE_FALSE (p.getChain (2).active);
    p.copyChain (0);
    p.pasteChain (2);
    REQUIRE (p.getChain (2) == p.getChain (0));
    p.removeChain (2);
    REQUIRE_FALSE (p.getChain (2).active);
}

TEST_CASE ("Every factory preset loads")
{
    juceInit();
    TempFolder tmp;
    RumbleProcessor p;
    p.presets = rpreset::PresetManager (tmp.dir);
    for (int l = 0; l < rpreset::kNumLevels; ++l)
        for (auto& preset : p.presets.list ((Level) l))
        {
            INFO (rpreset::levelName ((Level) l) << " / " << preset.name);
            String error;
            REQUIRE (p.loadPreset (preset, 0, error));
            REQUIRE (p.getPresetName ((Level) l, 0) == preset.name);
            REQUIRE_FALSE (p.isPresetDirty ((Level) l, 0));
        }
}

TEST_CASE ("User presets: save, load, rename, favourite, delete")
{
    juceInit();
    TempFolder tmp;
    RumbleProcessor p;
    p.presets = rpreset::PresetManager (tmp.dir);

    p.randomiseChain (0);
    setParam (p, rp::chainId (0, "Tone"), 12.0f);
    const auto saved = p.getChain (0);
    String error;
    REQUIRE (p.savePreset (Level::Chain, "My Rumble", 0, error));
    REQUIRE (p.getPresetName (Level::Chain, 0) == "My Rumble");
    REQUIRE_FALSE (p.savePreset (Level::Chain, "Init", 0, error));   // factory names are reserved

    // load it into chain 3
    rpreset::Preset mine;
    for (auto& pr : p.presets.list (Level::Chain))
        if (pr.name == "My Rumble") mine = pr;
    REQUIRE_FALSE (mine.factory);
    REQUIRE (p.loadPreset (mine, 2, error));
    REQUIRE (p.getChain (2).modules == saved.modules);
    REQUIRE (getParam (p, rp::chainId (2, "Tone")) == 12.0f);

    p.presets.setFavourite (Level::Chain, "My Rumble", true);
    REQUIRE (p.presets.isFavourite (Level::Chain, "My Rumble"));
    REQUIRE (p.presets.rename (mine, "Renamed", error));
    REQUIRE (p.presets.isFavourite (Level::Chain, "Renamed"));
    bool found = false;
    for (auto& pr : p.presets.list (Level::Chain))
        if (pr.name == "Renamed") { found = true; REQUIRE (p.presets.remove (pr, error)); }
    REQUIRE (found);
    for (auto& pr : p.presets.list (Level::Chain))
        REQUIRE (pr.name != "Renamed");

    // wrong level / newer version are refused
    var data;
    REQUIRE_FALSE (rpreset::PresetManager::unwrap (rpreset::PresetManager::wrap (Level::Blend, "x", var()), Level::Chain, data, error));
    auto newer = rpreset::PresetManager::wrap (Level::Blend, "x", var());
    newer.getDynamicObject()->setProperty ("version", 99);
    REQUIRE_FALSE (rpreset::PresetManager::unwrap (newer, Level::Blend, data, error));
}

TEST_CASE ("Locked sections keep their settings when a global preset loads")
{
    juceInit();
    TempFolder tmp;
    RumbleProcessor p;
    p.presets = rpreset::PresetManager (tmp.dir);

    p.randomiseChain (1);
    const auto keep = p.getChain (1);
    setParam (p, rp::chainId (1, "Volume"), -9.0f);
    setParam (p, rp::envId (0, "Hold"), 222.0f);
    p.setLocked (RumbleProcessor::chainLock (1), true);
    p.setLocked (RumbleProcessor::Lock::Blend, true);

    String error;
    for (auto& pr : p.presets.list (Level::Global))
        if (pr.name == "Industrial Grit")
            REQUIRE (p.loadPreset (pr, 0, error));

    REQUIRE (p.getChain (1) == keep);
    REQUIRE (getParam (p, rp::chainId (1, "Volume")) == -9.0f);
    REQUIRE (getParam (p, rp::envId (0, "Hold")) == 222.0f);
    REQUIRE (p.getChain (0).name == "Grit Tail");   // unlocked chain changed
    REQUIRE (p.getChain (2).name == "Folded Hall");
}

TEST_CASE ("Export renders WAV files")
{
    juceInit();
    RumbleProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    for (auto item : { RumbleProcessor::ExportItem::Full, RumbleProcessor::ExportItem::Punch, RumbleProcessor::ExportItem::Rumble1 })
    {
        const auto file = p.renderExport (item);
        REQUIRE (file.existsAsFile());
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (file));
        REQUIRE (r != nullptr);
        REQUIRE (r->bitsPerSample == 24);
        REQUIRE (r->numChannels == 2);
        REQUIRE (r->lengthInSamples >= 24000);   // at least a beat at 120 BPM
    }
}

TEST_CASE ("Live processing: MIDI note triggers the kick, latency is reported")
{
    juceInit();
    RumbleProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    REQUIRE (p.getLatencySamples() == rumble::Oversampler4x::kLatency);

    AudioBuffer<float> buf (2, 512);
    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 36, (uint8) 127), 0);
    float pk = 0.0f;
    for (int b = 0; b < 40; ++b)
    {
        buf.clear();
        p.processBlock (buf, midi);
        midi.clear();
        pk = jmax (pk, buf.getMagnitude (0, 0, 512));
    }
    REQUIRE (pk > 0.3f);
    REQUIRE (p.getHitCount() == 1);
}
