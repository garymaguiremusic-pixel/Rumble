#pragma once

#include "DspUtil.h"
#include <atomic>
#include <memory>
#include <string>

namespace rumble
{
    //==============================================================================
    /** The module library a rumble chain is built from. */
    enum class ModuleType : int { Reverb = 0, Delay, Distortion, Filter, Gain, Count };
    constexpr int kNumModuleTypes = (int) ModuleType::Count;
    constexpr int kMaxParams = 5;
    constexpr int kMaxModules = 8;

    /** How a parameter's whole-number value is shown. Every module parameter moves in steps of 1. */
    enum class Unit { Percent, Ms, Hz, Db, Seconds10, Q10, Choice, Plain };

    struct ParamInfo
    {
        const char* id = "";
        const char* name = "";
        int min = 0, max = 100, def = 0;
        Unit unit = Unit::Percent;
        bool logScale = false;                 // knob drag runs on a log scale (frequencies, times)
        const char* const* choices = nullptr;  // Unit::Choice
    };

    struct ModuleInfo
    {
        ModuleType type;
        const char* id;          // stable id used in presets ("reverb", "delay" ...)
        const char* name;
        int numParams;
        std::array<ParamInfo, kMaxParams> params;
    };

    const ModuleInfo& moduleInfo (ModuleType) noexcept;
    ModuleType moduleTypeFromId (const std::string& id, bool* ok = nullptr) noexcept;
    std::string describeParam (const ParamInfo&, float value);

    // Parameter indexes, per module type
    namespace ReverbP     { enum { Decay, Size, PreDelay, Damping, Mix }; }
    namespace DelayP      { enum { Sync, Time, Feedback, Damping, Mix }; }
    namespace DistortionP { enum { Drive, Mode, Tone, Mix, Output }; }
    namespace FilterP     { enum { HighPass, LowPass, BellFreq, BellGain, BellQ }; }
    namespace GainP       { enum { Level, Width }; }

    enum class DistortionMode : int { Soft = 0, Hard, Tube, Fold, Crush };

    //==============================================================================
    /** The four macro knobs of a chain (0..1, 0.5 = no change) plus the host tempo. */
    struct Macros
    {
        float space = 0.5f, drive = 0.5f, tone = 0.5f;
    };

    struct ProcessContext
    {
        double bpm = 120.0;
        Macros macros;
    };

    enum class Macro { Space, Drive, Tone };

    /** The values a module actually runs with: its own values moved by the macros.
        This is the automatic macro mapping: it depends only on the module types in the chain,
        so it follows every randomise and every edit. */
    void applyMacros (ModuleType, const float* base, const Macros&, float* effective) noexcept;

    /** True when the macro moves something in a module of this type (for dimming the knob). */
    bool macroAffects (ModuleType, Macro) noexcept;

    //==============================================================================
    /** Base class of every module. Values are written by the message thread (atomics) and
        read by the audio thread once per block. */
    class Module
    {
    public:
        explicit Module (ModuleType t) : type (t)
        {
            const auto& info = moduleInfo (t);
            for (int i = 0; i < kMaxParams; ++i)
                values[(size_t) i].store ((float) info.params[(size_t) i].def);
        }
        virtual ~Module() = default;

        virtual void prepare (double sampleRate, int maxBlock) = 0;
        virtual void reset() = 0;

        /** Processes in place. 'v' holds the effective (macro-mapped) parameter values. */
        virtual void process (float* left, float* right, int numSamples, const float* v, const ProcessContext&) = 0;

        const ModuleType type;
        std::array<std::atomic<float>, kMaxParams> values;
        std::atomic<bool> bypassed { false };
    };

    std::unique_ptr<Module> createModule (ModuleType);

    //==============================================================================
    /** Stereo reverb: pre-delay, input diffusion (all-passes) and an 8-line feedback delay network
        with a Householder mix, per-line damping and slow modulation. Decay is RT60. */
    class ReverbModule final : public Module
    {
    public:
        ReverbModule() : Module (ModuleType::Reverb) {}
        void prepare (double sampleRate, int maxBlock) override;
        void reset() override;
        void process (float* l, float* r, int n, const float* v, const ProcessContext&) override;

        static constexpr int kLines = 8;
        static constexpr int kDiffusers = 4;

    private:
        struct AllPass
        {
            DelayLine line;
            float process (float x, double delay, float g) noexcept
            {
                const float d = line.read (delay);
                const float v = x + g * d;
                line.push (v);
                return d - g * v;
            }
        };

        double fs = 48000.0;
        DelayLine preL, preR;
        std::array<AllPass, kDiffusers> diffL, diffR;
        std::array<DelayLine, kLines> lines;
        std::array<OnePoleLP, kLines> damp;
        std::array<float, kLines> lfoCos {}, lfoSin {}, lfoRotC {}, lfoRotS {};
        DcBlocker dcL, dcR;
        Smoother scale, preDelay, mix;
        bool first = true;
    };

    /** Stereo tempo-synced (or free) delay with a damped feedback path. */
    class DelayModule final : public Module
    {
    public:
        DelayModule() : Module (ModuleType::Delay) {}
        void prepare (double sampleRate, int maxBlock) override;
        void reset() override;
        void process (float* l, float* r, int n, const float* v, const ProcessContext&) override;

        static double delayMs (const float* v, double bpm) noexcept;

    private:
        double fs = 48000.0;
        DelayLine lineL, lineR;
        OnePoleLP lpL, lpR;
        DcBlocker hpL, hpR;
        Smoother time, mix, feedback;
        bool first = true;
    };

    /** Waveshaper: soft (tanh), hard clip, tube (asymmetric), fold (sine fold) and bitcrush. */
    class DistortionModule final : public Module
    {
    public:
        DistortionModule() : Module (ModuleType::Distortion) {}
        void prepare (double sampleRate, int maxBlock) override;
        void reset() override;
        void process (float* l, float* r, int n, const float* v, const ProcessContext&) override;

        static float shape (DistortionMode, float x) noexcept;

    private:
        double fs = 48000.0;
        std::array<OnePoleLP, 4> tone;   // two per channel
        DcBlocker dcL, dcR;
        Smoother pre, mix, out;
        float holdL = 0.0f, holdR = 0.0f, holdCount = 0.0f;
        bool first = true;
    };

    /** EQ / filter: 24 dB high pass, 24 dB low pass and a bell. */
    class FilterModule final : public Module
    {
    public:
        FilterModule() : Module (ModuleType::Filter) {}
        void prepare (double sampleRate, int maxBlock) override;
        void reset() override;
        void process (float* l, float* r, int n, const float* v, const ProcessContext&) override;

    private:
        double fs = 48000.0;
        std::array<std::array<Biquad, 5>, 2> bq;   // per channel: hp, hp, lp, lp, bell
        double hp = 20.0, lp = 20000.0, bf = 100.0, bg = 0.0, bqv = 1.0;
        bool first = true;
        void updateCoefficients();
    };

    /** Level (dB) and stereo width. */
    class GainModule final : public Module
    {
    public:
        GainModule() : Module (ModuleType::Gain) {}
        void prepare (double sampleRate, int maxBlock) override;
        void reset() override {}
        void process (float* l, float* r, int n, const float* v, const ProcessContext&) override;

    private:
        Smoother gain, width;
        bool first = true;
    };
}
