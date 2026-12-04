#include "PresetManager.h"
#include "ChainState.h"
#include "Parameters.h"

using namespace juce;
using namespace rumble;

namespace rpreset
{
    namespace
    {
        // ---- chain building helpers ------------------------------------------------
        ModuleSpec reverb (float decay10, float size, float damping, float predelay = 0.0f, float mix = 100.0f)
        {
            auto m = ModuleSpec::make (ModuleType::Reverb);
            m.values[ReverbP::Decay] = decay10; m.values[ReverbP::Size] = size; m.values[ReverbP::Damping] = damping;
            m.values[ReverbP::PreDelay] = predelay; m.values[ReverbP::Mix] = mix;
            return m;
        }
        ModuleSpec delay (int syncIndex, float feedback, float mix, float damping = 50.0f)
        {
            auto m = ModuleSpec::make (ModuleType::Delay);
            m.values[DelayP::Sync] = (float) syncIndex; m.values[DelayP::Feedback] = feedback;
            m.values[DelayP::Mix] = mix; m.values[DelayP::Damping] = damping;
            return m;
        }
        ModuleSpec distortion (DistortionMode mode, float drive, float tone = 60.0f, float mix = 100.0f)
        {
            auto m = ModuleSpec::make (ModuleType::Distortion);
            m.values[DistortionP::Mode] = (float) mode; m.values[DistortionP::Drive] = drive;
            m.values[DistortionP::Tone] = tone; m.values[DistortionP::Mix] = mix;
            return m;
        }
        ModuleSpec filter (float hp, float lp, float bellHz = 100.0f, float bellDb = 0.0f, float bellQ10 = 10.0f)
        {
            auto m = ModuleSpec::make (ModuleType::Filter);
            m.values[FilterP::HighPass] = hp; m.values[FilterP::LowPass] = lp;
            m.values[FilterP::BellFreq] = bellHz; m.values[FilterP::BellGain] = bellDb; m.values[FilterP::BellQ] = bellQ10;
            return m;
        }

        ChainSpec chain (const char* name, std::vector<ModuleSpec> modules)
        {
            ChainSpec c;
            c.active = true;
            c.name = name;
            c.modules = std::move (modules);
            return c;
        }

        /** Factory chains are loudness-normalised when they are loaded ("autoTrim"). */
        var chainVar (const ChainSpec& c)
        {
            auto v = rstate::chainToVar (c);
            if (auto* o = v.getDynamicObject()) o->setProperty ("autoTrim", true);
            return v;
        }

        var emptyChain() { return rstate::chainToVar (ChainSpec()); }

        var params (std::initializer_list<std::pair<const char*, double>> values)
        {
            auto* o = new DynamicObject();
            for (auto& [k, v] : values) o->setProperty (k, v);
            return var (o);
        }

        // ---- the factory chains --------------------------------------------------------
        ChainSpec warmRoom()     { return chain ("Warm Room",     { reverb (14, 45, 60), filter (30, 350) }); }
        ChainSpec darkHall()     { return chain ("Dark Hall",     { reverb (45, 85, 75, 10), filter (28, 220, 70, 2, 8) }); }
        ChainSpec gritTail()     { return chain ("Grit Tail",     { reverb (25, 60, 55), distortion (DistortionMode::Tube, 55, 55), filter (32, 450) }); }
        ChainSpec dubEcho()      { return chain ("Dub Echo",      { delay (4, 45, 35, 60), reverb (28, 65, 60), filter (35, 380) }); }
        ChainSpec crushedSub()   { return chain ("Crushed Sub",   { reverb (20, 55, 50), distortion (DistortionMode::Crush, 35, 40, 70), filter (35, 300) }); }
        ChainSpec rolling16ths() { return chain ("Rolling 16ths", { delay (8, 55, 40, 55), reverb (16, 50, 55), distortion (DistortionMode::Soft, 35, 50), filter (30, 260, 90, 3, 10) }); }
        ChainSpec longPlate()    { return chain ("Long Plate",    { reverb (60, 70, 40, 20), filter (30, 500) }); }
        ChainSpec foldedHall()   { return chain ("Folded Hall",   { reverb (35, 75, 65), distortion (DistortionMode::Fold, 30, 45, 60), filter (30, 320) }); }

        Preset make (Level l, const char* name, var data)
        {
            Preset p;
            p.name = name;
            p.level = l;
            p.factory = true;
            p.data = std::move (data);
            return p;
        }

        var chainPreset (const ChainSpec& c, double space = 50, double drive = 50, double tone = 50, double volume = 0)
        {
            auto* o = new DynamicObject();
            o->setProperty ("chain", chainVar (c));
            o->setProperty ("params", params ({ { "space", space }, { "drive", drive }, { "tone", tone }, { "volume", volume } }));
            return var (o);
        }

        var chainsPreset (std::array<var, 3> chains, var p)
        {
            auto* o = new DynamicObject();
            Array<var> a { chains[0], chains[1], chains[2] };
            o->setProperty ("chains", a);
            o->setProperty ("params", p);
            return var (o);
        }

        var blendPreset (var p)
        {
            auto* o = new DynamicObject();
            o->setProperty ("params", p);
            o->setProperty ("clipCurve", rstate::curveToVar (defaultClipCurve()));
            return var (o);
        }

        /** Global = chains preset + blend preset merged. */
        var globalPreset (const var& chains, const var& blend)
        {
            auto* o = new DynamicObject();
            o->setProperty ("chains", chains.getProperty ("chains", var()));
            auto* merged = new DynamicObject();
            for (auto* src : { chains.getProperty ("params", var()).getDynamicObject(), blend.getProperty ("params", var()).getDynamicObject() })
                if (src != nullptr)
                    for (auto& kv : src->getProperties())
                        merged->setProperty (kv.name, kv.value);
            o->setProperty ("params", var (merged));
            o->setProperty ("clipCurve", blend.getProperty ("clipCurve", var()));
            return var (o);
        }

        // ---- chains (bank) presets ---------------------------------------------------------
        var chainsInit()    { return chainsPreset ({ chainVar (ChainSpec::init()), emptyChain(), emptyChain() }, params ({})); }
        var chainsClassic() { return chainsPreset ({ chainVar (warmRoom()), chainVar (gritTail()), emptyChain() },
                                                   params ({ { "c2Volume", -4 }, { "procLowpass", 320 } })); }
        var chainsWide()    { return chainsPreset ({ chainVar (darkHall()), chainVar (dubEcho()), emptyChain() },
                                                   params ({ { "procWidth", 140 }, { "procMono", 140 }, { "c2Volume", -6 } })); }
        var chainsDirty()   { return chainsPreset ({ chainVar (gritTail()), chainVar (crushedSub()), chainVar (foldedHall()) },
                                                   params ({ { "c2Volume", -5 }, { "c3Volume", -7 }, { "procDrive", 25 }, { "procLowpass", 380 } })); }
        var chainsRolling() { return chainsPreset ({ chainVar (rolling16ths()), chainVar (warmRoom()), emptyChain() },
                                                   params ({ { "c2Volume", -6 }, { "procLowpass", 280 }, { "procTone", 2 } })); }

        // ---- blend presets --------------------------------------------------------------------
        var blendInit()    { return blendPreset (params ({})); }
        var blendTight()   { return blendPreset (params ({ { "env0Hold", 20 }, { "env0Release", 90 }, { "env0Curve", 20 } })); }
        var blendPumping() { return blendPreset (params ({ { "env0Attack", 5 }, { "env0Hold", 60 }, { "env0Release", 300 }, { "env0Curve", 70 } })); }
        var blendLong()    { return blendPreset (params ({ { "env0Depth", 85 }, { "env0Hold", 10 }, { "env0Release", 80 }, { "env0Curve", 0 } })); }
        var blendBands()   { return blendPreset (params ({ { "bandMode", 1 }, { "env1Hold", 80 }, { "env1Release", 260 },
                                                           { "env2Hold", 30 }, { "env2Release", 120 }, { "env3Depth", 70 },
                                                           { "env3Hold", 5 }, { "env3Release", 40 } })); }
        var blendHard()    { return blendPreset (params ({ { "clipMode", 0 }, { "clipGain", 4 }, { "env0Hold", 35 }, { "env0Release", 140 } })); }
    }

    std::vector<Preset> factoryPresets (Level l)
    {
        switch (l)
        {
            case Level::Chain:
                return { make (l, "Init", chainPreset (ChainSpec::init())),
                         make (l, "Warm Room", chainPreset (warmRoom())),
                         make (l, "Dark Hall", chainPreset (darkHall(), 50, 50, 45)),
                         make (l, "Grit Tail", chainPreset (gritTail())),
                         make (l, "Dub Echo", chainPreset (dubEcho())),
                         make (l, "Crushed Sub", chainPreset (crushedSub())),
                         make (l, "Rolling 16ths", chainPreset (rolling16ths())),
                         make (l, "Long Plate", chainPreset (longPlate())),
                         make (l, "Folded Hall", chainPreset (foldedHall())) };
            case Level::Chains:
                return { make (l, "Init", chainsInit()),
                         make (l, "Classic", chainsClassic()),
                         make (l, "Wide Hall", chainsWide()),
                         make (l, "Dirty Trio", chainsDirty()),
                         make (l, "Rolling", chainsRolling()) };
            case Level::Blend:
                return { make (l, "Init", blendInit()),
                         make (l, "Tight", blendTight()),
                         make (l, "Pumping", blendPumping()),
                         make (l, "Long Tail", blendLong()),
                         make (l, "Band Split", blendBands()),
                         make (l, "Hard Clip", blendHard()) };
            case Level::Global:
            default:
                return { make (l, "Init", globalPreset (chainsInit(), blendInit())),
                         make (l, "Warehouse", globalPreset (chainsClassic(), blendPumping())),
                         make (l, "Hypnotic Roll", globalPreset (chainsRolling(), blendTight())),
                         make (l, "Industrial Grit", globalPreset (chainsDirty(), blendHard())),
                         make (l, "Deep Hall", globalPreset (chainsWide(), blendLong())),
                         make (l, "Split Bands", globalPreset (chainsClassic(), blendBands())) };
        }
    }
}
