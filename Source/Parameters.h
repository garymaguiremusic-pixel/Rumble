#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/RumbleEngine.h"

/** Host-visible parameters. Every knob parameter has a step of 1 (knobs and the mouse wheel
    move in whole steps). */
namespace rp
{
    namespace ID
    {
        inline constexpr const char* power        = "power";
        inline constexpr const char* output       = "output";

        // punch (the kick the rumble is made from)
        inline constexpr const char* punchSource  = "punchSource";
        inline constexpr const char* punchPitch   = "punchPitch";
        inline constexpr const char* punchSweep   = "punchSweep";
        inline constexpr const char* punchSweepMs = "punchSweepTime";
        inline constexpr const char* punchDecay   = "punchDecay";
        inline constexpr const char* punchClick   = "punchClick";
        inline constexpr const char* punchDrive   = "punchDrive";
        inline constexpr const char* punchVel     = "punchVelocity";

        // chains
        inline constexpr const char* chainsOn     = "chainsOn";

        // processing
        inline constexpr const char* procOn       = "procOn";
        inline constexpr const char* procLowpass  = "procLowpass";
        inline constexpr const char* procSlope    = "procSlope";
        inline constexpr const char* procMono     = "procMono";
        inline constexpr const char* procWidth    = "procWidth";
        inline constexpr const char* procTone     = "procTone";
        inline constexpr const char* procToneFreq = "procToneFreq";
        inline constexpr const char* procDrive    = "procDrive";
        inline constexpr const char* procDriveMode= "procDriveMode";

        // blend
        inline constexpr const char* blendOn      = "blendOn";
        inline constexpr const char* punchLevel   = "punchLevel";
        inline constexpr const char* rumbleLevel  = "rumbleLevel";
        inline constexpr const char* blendMix     = "blendMix";
        inline constexpr const char* clipOn       = "clipOn";
        inline constexpr const char* clipGain     = "clipGain";
        inline constexpr const char* clipCeiling  = "clipCeiling";
        inline constexpr const char* clipMode     = "clipMode";
        inline constexpr const char* phase        = "phase";
        inline constexpr const char* bandMode     = "bandMode";
        inline constexpr const char* xoverPhase   = "xoverPhase";
        inline constexpr const char* xoverLow     = "xoverLow";
        inline constexpr const char* xoverHigh    = "xoverHigh";
        inline constexpr const char* monitor      = "monitor";
    }

    // per chain: "c1On", "c1Solo", "c1Space", "c1Drive", "c1Tone", "c1Volume"
    juce::String chainId (int chain, const char* what);
    // per envelope (0 = full, 1 low, 2 mid, 3 high): "env0Depth", "env0Attack", ...
    juce::String envId (int env, const char* what);

    inline constexpr const char* kEnvParts[] = { "Depth", "Attack", "Hold", "Release", "Curve" };
    inline constexpr const char* kChainParts[] = { "On", "Solo", "Space", "Drive", "Tone", "Volume" };

    juce::StringArray sourceNames();
    juce::StringArray slopeNames();
    juce::StringArray driveModeNames();
    juce::StringArray clipModeNames();
    juce::StringArray xoverPhaseNames();
    juce::StringArray monitorNames();
    juce::StringArray envNames();   // Full, Low, Mid, High

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    /** Which preset section a parameter belongs to (for preset levels and locks). */
    enum class Group { Global, Punch, Chain1, Chain2, Chain3, ChainsBus, Processing, Blend };
    Group groupOf (const juce::String& paramId);

    /** Reads every parameter into the engine's parameter struct (audio thread safe). */
    struct ParamCache
    {
        void init (juce::AudioProcessorValueTreeState&);
        rumble::EngineParams read() const noexcept;

        std::atomic<float>* get (const juce::String& id) const;

    private:
        juce::AudioProcessorValueTreeState* state = nullptr;
        struct ChainRefs { std::atomic<float>* on; std::atomic<float>* solo; std::atomic<float>* space; std::atomic<float>* drive; std::atomic<float>* tone; std::atomic<float>* volume; };
        struct EnvRefs { std::atomic<float>* depth; std::atomic<float>* attack; std::atomic<float>* hold; std::atomic<float>* release; std::atomic<float>* curve; };
        std::atomic<float>* power = nullptr, *output = nullptr;
        std::atomic<float>* source = nullptr, *pitch = nullptr, *sweep = nullptr, *sweepMs = nullptr, *decay = nullptr,
                          *click = nullptr, *pdrive = nullptr, *vel = nullptr;
        std::atomic<float>* chainsOn = nullptr;
        std::array<ChainRefs, rumble::kNumChains> chains {};
        std::atomic<float>* procOn = nullptr, *lowpass = nullptr, *slope = nullptr, *mono = nullptr, *width = nullptr,
                          *tone = nullptr, *toneFreq = nullptr, *drive = nullptr, *driveMode = nullptr;
        std::atomic<float>* blendOn = nullptr, *punchLevel = nullptr, *rumbleLevel = nullptr, *mix = nullptr,
                          *clipOn = nullptr, *clipGain = nullptr, *ceiling = nullptr, *clipMode = nullptr, *phase = nullptr,
                          *bandMode = nullptr, *xoverPhase = nullptr, *xoverLow = nullptr, *xoverHigh = nullptr, *monitor = nullptr;
        std::array<EnvRefs, rumble::kNumEnvelopes> env {};
    };
}
