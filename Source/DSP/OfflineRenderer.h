#pragma once

#include "RumbleEngine.h"

namespace rumble
{
    /** Everything needed to render the instrument offline, independent of the live engine. */
    struct RenderSettings
    {
        EngineParams params;
        std::array<ChainSpec, kNumChains> chains;
        std::shared_ptr<const SampleData> sample;   // Sample source, or the captured sidechain kick
        ClipCurve clipCurve = defaultClipCurve();
        double sampleRate = 48000.0;
        double bpm = 120.0;
    };

    struct RenderResult
    {
        std::vector<float> left, right;
        int length() const noexcept { return (int) left.size(); }
    };

    namespace offline
    {
        constexpr float kTargetLoudnessDb = -20.0f;   // chain RMS after normalisation

        /** Hits every 'spacingBeats' (numHits of them), 'totalSamples' long, latency removed.
            Rendering several hits shows the steady state (tails running into the next hit). */
        RenderResult renderHits (const RenderSettings&, int numHits, double spacingBeats, int totalSamples);

        /** One hit, as long as the longest tail (until it falls below -80 dB), at least
            'minSeconds' and at most 'maxSeconds'. Used for export. */
        RenderResult renderSingleHit (const RenderSettings&, double minSeconds, double maxSeconds);

        /** RMS (dBFS) of one chain on its own (no processing, no blend), steady state at 120 BPM. */
        float measureChainLoudness (const ChainSpec&, const RenderSettings& base);

        /** Sets chain.trimDb so the chain sits at 'targetDb' RMS. Returns the trim. */
        float normaliseChain (ChainSpec&, const RenderSettings& base, float targetDb = kTargetLoudnessDb);

        /** Fraction of a signal's energy below 'hz' (for the low-end safety check). */
        float energyBelow (const std::vector<float>& x, double sampleRate, double hz);

        float rmsDb (const std::vector<float>& l, const std::vector<float>& r, int start, int end);
    }
}
