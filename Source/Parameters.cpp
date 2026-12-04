#include "Parameters.h"

using namespace juce;

namespace rp
{
    String chainId (int chain, const char* what)   { return "c" + String (chain + 1) + what; }
    String envId (int env, const char* what)       { return "env" + String (env) + what; }

    StringArray sourceNames()     { return { "Synth", "Sample", "Sidechain" }; }
    StringArray slopeNames()      { return { "12 dB", "24 dB", "48 dB" }; }
    StringArray driveModeNames()  { return { "Soft", "Hard", "Tube" }; }
    StringArray clipModeNames()   { return { "Hard", "Soft", "Curve" }; }
    StringArray xoverPhaseNames() { return { "Minimum", "Linear" }; }
    StringArray monitorNames()    { return { "Full", "Punch", "Rumble", "Rumble 1", "Rumble 2", "Rumble 3" }; }
    StringArray envNames()        { return { "Full", "Low", "Mid", "High" }; }

    namespace
    {
        using Layout = AudioProcessorValueTreeState::ParameterLayout;

        String formatDb (float v)      { return v <= -60.0f ? String ("-inf dB") : String (roundToInt (v)) + " dB"; }
        String formatHz (float v)      { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (roundToInt (v)) + " Hz"; }

        /** Whole-number parameter (step 1). 'centre' > 0 skews the range so the knob runs on
            a log-like scale around it (frequencies, times). */
        void addInt (Layout& layout, const String& id, const String& name, float lo, float hi, float def,
                     const String& unit, float centre = 0.0f)
        {
            NormalisableRange<float> range (lo, hi, 1.0f);
            if (centre > 0.0f)
                range.setSkewForCentre (centre);

            std::function<String (float, int)> toText;
            if (unit == "dB-inf")      toText = [] (float v, int) { return formatDb (v); };
            else if (unit == "Hz")     toText = [] (float v, int) { return formatHz (v); };
            else                       toText = [unit] (float v, int) { return String (roundToInt (v)) + (unit.isEmpty() ? String() : " " + unit); };

            layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                AudioParameterFloatAttributes().withStringFromValueFunction (toText)
                                               .withLabel (unit == "dB-inf" ? String ("dB") : unit)));
        }

        void addBool (Layout& layout, const String& id, const String& name, bool def)
        {
            layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
        }

        void addChoice (Layout& layout, const String& id, const String& name, const StringArray& choices, int def)
        {
            layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, choices, def));
        }
    }

    AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        Layout layout;

        addBool (layout, ID::power, "Power", true);
        addInt (layout, ID::output, "Output", -24.0f, 12.0f, 0.0f, "dB");

        // Punch
        addChoice (layout, ID::punchSource, "Punch Source", sourceNames(), 0);
        addInt (layout, ID::punchPitch,   "Punch Pitch",       30.0f,  120.0f,  50.0f, "Hz");
        addInt (layout, ID::punchSweep,   "Punch Sweep",        0.0f,   60.0f,  36.0f, "st");
        addInt (layout, ID::punchSweepMs, "Punch Sweep Time",   1.0f,  200.0f,  40.0f, "ms", 40.0f);
        addInt (layout, ID::punchDecay,   "Punch Decay",       20.0f, 2000.0f, 320.0f, "ms", 300.0f);
        addInt (layout, ID::punchClick,   "Punch Click",        0.0f,  100.0f,  30.0f, "%");
        addInt (layout, ID::punchDrive,   "Punch Drive",        0.0f,  100.0f,  20.0f, "%");
        addInt (layout, ID::punchVel,     "Velocity",           0.0f,  100.0f,  50.0f, "%");

        // Chains
        addBool (layout, ID::chainsOn, "Chains On", true);
        for (int c = 0; c < rumble::kNumChains; ++c)
        {
            const String n = "Chain " + String (c + 1) + " ";
            addBool (layout, chainId (c, "On"),   n + "On", true);
            addBool (layout, chainId (c, "Solo"), n + "Solo", false);
            addInt (layout, chainId (c, "Space"),  n + "Space", 0.0f, 100.0f, 50.0f, "%");
            addInt (layout, chainId (c, "Drive"),  n + "Drive", 0.0f, 100.0f, 50.0f, "%");
            addInt (layout, chainId (c, "Tone"),   n + "Tone",  0.0f, 100.0f, 50.0f, "%");
            addInt (layout, chainId (c, "Volume"), n + "Volume", -60.0f, 12.0f, 0.0f, "dB-inf");
        }

        // Processing
        addBool (layout, ID::procOn, "Processing On", true);
        addInt (layout, ID::procLowpass,  "Low Pass Cutoff",     40.0f, 2000.0f, 300.0f, "Hz", 300.0f);
        addChoice (layout, ID::procSlope, "Low Pass Slope", slopeNames(), 1);
        addInt (layout, ID::procMono,     "Bass Mono Crossover", 40.0f,  300.0f, 120.0f, "Hz", 120.0f);
        addInt (layout, ID::procWidth,    "Width",                0.0f,  200.0f, 100.0f, "%");
        addInt (layout, ID::procTone,     "Tone",               -12.0f,   12.0f,   0.0f, "dB");
        addInt (layout, ID::procToneFreq, "Tone Frequency",      30.0f,  250.0f,  60.0f, "Hz", 70.0f);
        addInt (layout, ID::procDrive,    "Processing Drive",     0.0f,  100.0f,   0.0f, "%");
        addChoice (layout, ID::procDriveMode, "Processing Drive Mode", driveModeNames(), 0);

        // Blend
        addBool (layout, ID::blendOn, "Blend On", true);
        addInt (layout, ID::punchLevel,  "Punch Level",  -60.0f, 12.0f, 0.0f, "dB-inf");
        addInt (layout, ID::rumbleLevel, "Rumble Level", -60.0f, 12.0f, 0.0f, "dB-inf");
        addInt (layout, ID::blendMix,    "Blend",          0.0f, 100.0f, 50.0f, "%");
        addBool (layout, ID::clipOn, "Clipper On", true);
        addInt (layout, ID::clipGain,    "Clipper Gain",     0.0f, 24.0f, 0.0f, "dB");
        addInt (layout, ID::clipCeiling, "Clipper Ceiling", -24.0f, 0.0f, 0.0f, "dB");
        addChoice (layout, ID::clipMode, "Clipper Mode", clipModeNames(), 1);
        addInt (layout, ID::phase, "Phase Rotation", 0.0f, 360.0f, 0.0f, "deg");
        addBool (layout, ID::bandMode, "Band Mode", false);
        addChoice (layout, ID::xoverPhase, "Crossover Phase", xoverPhaseNames(), 0);
        addInt (layout, ID::xoverLow,  "Crossover Low",  40.0f,  400.0f, 120.0f, "Hz", 120.0f);
        addInt (layout, ID::xoverHigh, "Crossover High", 200.0f, 4000.0f, 800.0f, "Hz", 800.0f);

        // Ducking envelopes: full band, then low / mid / high for band mode
        const float defDepth[]   = { 100.0f, 100.0f, 100.0f, 80.0f };
        const float defHold[]    = { 40.0f, 60.0f, 30.0f, 10.0f };
        const float defRelease[] = { 160.0f, 220.0f, 120.0f, 60.0f };
        const auto names = envNames();
        for (int e = 0; e < rumble::kNumEnvelopes; ++e)
        {
            const String n = (e == 0 ? String ("Duck ") : names[e] + " Duck ");
            addInt (layout, envId (e, "Depth"),   n + "Depth",     0.0f,  100.0f, defDepth[e], "%");
            addInt (layout, envId (e, "Attack"),  n + "Attack",    0.0f,  200.0f, 1.0f, "ms", 20.0f);
            addInt (layout, envId (e, "Hold"),    n + "Hold",      0.0f,  500.0f, defHold[e], "ms", 80.0f);
            addInt (layout, envId (e, "Release"), n + "Release",   1.0f, 1000.0f, defRelease[e], "ms", 200.0f);
            addInt (layout, envId (e, "Curve"),   n + "Curve",  -100.0f,  100.0f, 40.0f, "");
        }

        addChoice (layout, ID::monitor, "Solo View", monitorNames(), 0);
        return layout;
    }

    Group groupOf (const String& id)
    {
        if (id.startsWith ("punch") && id != ID::punchLevel)          return Group::Punch;
        if (id.startsWith ("c1"))                                     return Group::Chain1;
        if (id.startsWith ("c2"))                                     return Group::Chain2;
        if (id.startsWith ("c3"))                                     return Group::Chain3;
        if (id == ID::chainsOn)                                       return Group::ChainsBus;
        if (id.startsWith ("proc"))                                   return Group::Processing;
        if (id == ID::power || id == ID::output || id == ID::monitor) return Group::Global;
        return Group::Blend;
    }

    //==============================================================================
    void ParamCache::init (AudioProcessorValueTreeState& s)
    {
        state = &s;
        auto g = [&] (const String& id) { auto* p = s.getRawParameterValue (id); jassert (p != nullptr); return p; };
        power = g (ID::power); output = g (ID::output);
        source = g (ID::punchSource); pitch = g (ID::punchPitch); sweep = g (ID::punchSweep); sweepMs = g (ID::punchSweepMs);
        decay = g (ID::punchDecay); click = g (ID::punchClick); pdrive = g (ID::punchDrive); vel = g (ID::punchVel);
        chainsOn = g (ID::chainsOn);
        for (int c = 0; c < rumble::kNumChains; ++c)
            chains[(size_t) c] = { g (chainId (c, "On")), g (chainId (c, "Solo")), g (chainId (c, "Space")),
                                   g (chainId (c, "Drive")), g (chainId (c, "Tone")), g (chainId (c, "Volume")) };
        procOn = g (ID::procOn); lowpass = g (ID::procLowpass); slope = g (ID::procSlope); mono = g (ID::procMono);
        width = g (ID::procWidth); tone = g (ID::procTone); toneFreq = g (ID::procToneFreq); drive = g (ID::procDrive);
        driveMode = g (ID::procDriveMode);
        blendOn = g (ID::blendOn); punchLevel = g (ID::punchLevel); rumbleLevel = g (ID::rumbleLevel); mix = g (ID::blendMix);
        clipOn = g (ID::clipOn); clipGain = g (ID::clipGain); ceiling = g (ID::clipCeiling); clipMode = g (ID::clipMode);
        phase = g (ID::phase); bandMode = g (ID::bandMode); xoverPhase = g (ID::xoverPhase); xoverLow = g (ID::xoverLow);
        xoverHigh = g (ID::xoverHigh); monitor = g (ID::monitor);
        for (int e = 0; e < rumble::kNumEnvelopes; ++e)
            env[(size_t) e] = { g (envId (e, "Depth")), g (envId (e, "Attack")), g (envId (e, "Hold")),
                                g (envId (e, "Release")), g (envId (e, "Curve")) };
    }

    std::atomic<float>* ParamCache::get (const String& id) const
    {
        return state != nullptr ? state->getRawParameterValue (id) : nullptr;
    }

    rumble::EngineParams ParamCache::read() const noexcept
    {
        using namespace rumble;
        auto v = [] (const std::atomic<float>* a) { return a->load (std::memory_order_relaxed); };
        auto b = [&] (const std::atomic<float>* a) { return v (a) > 0.5f; };
        auto i = [&] (const std::atomic<float>* a) { return (int) std::lround (v (a)); };

        EngineParams p;
        p.power = b (power);
        p.outputDb = v (output);

        p.punch.source = (PunchSource) std::clamp (i (source), 0, 2);
        p.punch.pitchHz = v (pitch);
        p.punch.sweepSemis = v (sweep);
        p.punch.sweepMs = v (sweepMs);
        p.punch.decayMs = v (decay);
        p.punch.click = v (click);
        p.punch.drive = v (pdrive);
        p.punch.velSens = v (vel);

        p.chainsOn = b (chainsOn);
        for (size_t c = 0; c < (size_t) kNumChains; ++c)
        {
            auto& cc = p.chains[c];
            cc.on = b (chains[c].on);
            cc.solo = b (chains[c].solo);
            cc.macros.space = v (chains[c].space) * 0.01f;
            cc.macros.drive = v (chains[c].drive) * 0.01f;
            cc.macros.tone = v (chains[c].tone) * 0.01f;
            cc.volumeDb = v (chains[c].volume);
        }

        auto& pr = p.processing;
        pr.on = b (procOn);
        pr.lowPassHz = v (lowpass);
        pr.slope = i (slope);
        pr.monoHz = v (mono);
        pr.width = v (width);
        pr.toneDb = v (tone);
        pr.toneHz = v (toneFreq);
        pr.drive = v (drive);
        pr.driveMode = i (driveMode);

        auto& bl = p.blend;
        bl.on = b (blendOn);
        bl.punchDb = v (punchLevel);
        bl.rumbleDb = v (rumbleLevel);
        bl.mix = v (mix);
        bl.clipOn = b (clipOn);
        bl.clipGainDb = v (clipGain);
        bl.ceilingDb = v (ceiling);
        bl.clipMode = (ClipMode) std::clamp (i (clipMode), 0, 2);
        bl.phaseDeg = v (phase);
        bl.bandMode = b (bandMode);
        bl.linearPhase = i (xoverPhase) == 1;
        bl.xoverLow = v (xoverLow);
        bl.xoverHigh = v (xoverHigh);
        for (size_t e = 0; e < (size_t) kNumEnvelopes; ++e)
        {
            auto& en = bl.env[e];
            en.depth = v (env[e].depth);
            en.attackMs = v (env[e].attack);
            en.holdMs = v (env[e].hold);
            en.releaseMs = v (env[e].release);
            en.curve = v (env[e].curve);
        }
        p.monitor = (Monitor) std::clamp (i (monitor), 0, 5);
        return p;
    }
}
