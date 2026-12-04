#pragma once

#include "Blend.h"
#include "Processing.h"
#include "Punch.h"
#include "RumbleChain.h"

namespace rumble
{
    constexpr int kNumChains = 3;
    constexpr int kNumEnvelopes = 4;   // full, low, mid, high

    enum class Monitor : int { Full = 0, Punch, Rumble, Rumble1, Rumble2, Rumble3 };

    struct ChainControls
    {
        bool on = true, solo = false;
        Macros macros;
        float volumeDb = 0.0f;   // -60 = -inf
    };

    struct BlendParams
    {
        bool on = true;
        float punchDb = 0.0f, rumbleDb = 0.0f;   // -60 = -inf
        float mix = 50.0f;                        // 0 = punch only .. 50 = both .. 100 = rumble only
        bool clipOn = true;
        float clipGainDb = 0.0f, ceilingDb = 0.0f;
        ClipMode clipMode = ClipMode::Soft;
        float phaseDeg = 0.0f;
        bool bandMode = false, linearPhase = false;
        float xoverLow = 120.0f, xoverHigh = 800.0f;
        std::array<EnvParams, kNumEnvelopes> env;
    };

    struct EngineParams
    {
        bool power = true;
        float outputDb = 0.0f;
        PunchParams punch;
        bool chainsOn = true;
        std::array<ChainControls, kNumChains> chains;
        ProcessingParams processing;
        BlendParams blend;
        Monitor monitor = Monitor::Full;
    };

    //==============================================================================
    /**
        The whole instrument: punch -> up to three rumble chains -> processing -> blend
        (ducking envelopes, band mode, levels, phase rotation, 4x oversampled clipper).
        The live plugin and the offline renderer (previews, export, loudness) both use it.
        Real-time safe after prepare().
    */
    class RumbleEngine
    {
    public:
        static constexpr int kSubBlock = 64;

        RumbleEngine();
        void prepare (double sampleRate, int maxBlock);
        void reset();
        double getSampleRate() const noexcept { return fs; }

        // ---- message thread (live engine) ----
        /** Builds and hands a chain to the audio thread (crossfades from the old one). */
        ChainDsp* postChain (int slot, const ChainSpec&);
        ChainDsp* getLatestChain (int slot) const noexcept { return chainHand[(size_t) slot].getLatest(); }
        SampleData* postSample (std::unique_ptr<SampleData>);
        void collectGarbage();

        // ---- offline engine: use the objects directly (same thread) ----
        void setChainDirect (int slot, std::unique_ptr<ChainDsp>);
        void setSampleDirect (const SampleData*);

        // ---- audio thread ----
        void setParams (const EngineParams& p) noexcept   { params = p; }
        const EngineParams& getParams() const noexcept    { return params; }
        void setClipCurve (const ClipCurve& c) noexcept   { clipCurve = c; }
        void setTempo (double bpm) noexcept               { tempo = std::clamp (bpm, 20.0, 999.0); }

        /** A hit at 'sampleOffset' in the next process() call (MIDI note-on). Ignored for the
            sidechain source, which detects its own hits. */
        void addHit (int sampleOffset, float velocity) noexcept;

        /** 'inL / inR' is the sidechain input (may be null). Writes the output. */
        void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples) noexcept;

        /** Current total latency (oversampling + linear-phase crossover when active). */
        int getLatency() const noexcept;
        static int latencyFor (const BlendParams&, double sampleRate);

        // ---- sidechain kick capture (audio writes, message reads) ----
        bool fetchCapturedKick (SampleData& dest);

        /** Number of hits triggered (for the UI). */
        std::atomic<int> hitCounter { 0 };

    private:
        struct Hit { int offset; float velocity; };
        struct Slot
        {
            ChainDsp* active = nullptr;
            ChainDsp* fading = nullptr;
            float fade = 1.0f;
            Smoother gain;
            std::unique_ptr<ChainDsp> ownedActive;   // offline engine
        };

        void renderSegment (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept;
        void startHit (float velocity, bool fromSidechain) noexcept;
        void applyConfigIfIdle() noexcept;
        bool detectTransient (float x) noexcept;

        double fs = 48000.0;
        int maxBlockSize = 512;
        double tempo = 120.0;
        EngineParams params;
        ClipCurve clipCurve = defaultClipCurve();

        PunchSynth punch;
        std::array<HandOver<ChainDsp>, kNumChains> chainHand;
        std::array<Slot, kNumChains> slots;
        HandOver<SampleData> sampleHand;
        const SampleData* sample = nullptr;
        const SampleData* directSample = nullptr;
        bool directMode = false;
        bool primed = false;   // smoothers start at their targets on the first block

        std::array<Hit, 128> hits {};
        int numHits = 0;

        // buffers (one sub-block)
        std::vector<float> punchL, punchR, chainL, chainR, fadeL, fadeR, rumL, rumR;
        std::array<std::vector<float>, 6> bandBuf;

        ProcessingStage processing;
        BandSplitter splitter;
        std::array<DuckEnvelope, kNumEnvelopes> env;
        std::array<std::int64_t, 32> pendingEnv {};   // envelope triggers waiting for the crossover latency
        int numPendingEnv = 0;
        std::int64_t clock = 0;
        DelayLine punchDelayL, punchDelayR;

        // active configuration (band mode / linear phase change only at a silent moment)
        bool cfgBand = false, cfgLinear = false;
        float switchGain = 1.0f, switchStep = 0.0f;

        std::array<HilbertPair, 2> hilPunch, hilRumble;
        Smoother punchGain, rumbleGain, phaseCos, phaseSin, blendOn, clipWet, clipDrive, ceiling, outGain, powerGain, bandMix;
        std::array<Oversampler4x, 2> os;

        // sidechain transient detection + capture
        float detFast = 0.0f, detSlow = 0.0f, detFastA = 0.0f, detFastR = 0.0f, detSlowR = 0.0f;
        int holdOff = 0;
        std::vector<float> capL, capR;
        int capPos = -1, capLength = 0;
        std::vector<float> readyL, readyR;
        std::atomic<bool> captureReady { false };
        std::atomic<int> captureState { 0 };   // 0 idle, 1 audio writing, 2 message reading
    };
}
