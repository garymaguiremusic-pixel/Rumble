#include "OfflineRenderer.h"

namespace rumble::offline
{
    namespace
    {
        std::unique_ptr<RumbleEngine> makeEngine (const RenderSettings& rs, EngineParams& p)
        {
            auto engine = std::make_unique<RumbleEngine>();
            engine->prepare (rs.sampleRate, RumbleEngine::kSubBlock);

            // offline, the sidechain source plays the captured kick as a sample
            if (p.punch.source == PunchSource::Sidechain)
                p.punch.source = PunchSource::Sample;

            for (int i = 0; i < kNumChains; ++i)
                if (rs.chains[(size_t) i].active)
                    engine->setChainDirect (i, std::make_unique<ChainDsp> (rs.chains[(size_t) i], rs.sampleRate, RumbleEngine::kSubBlock));
            engine->setSampleDirect (rs.sample.get());
            engine->setParams (p);
            engine->setClipCurve (rs.clipCurve);
            engine->setTempo (rs.bpm);
            engine->reset();
            return engine;
        }

        void run (RumbleEngine& engine, std::vector<std::int64_t> hitsAt, int total, RenderResult& out)
        {
            const int latency = engine.getLatency();
            const int len = total + latency;
            std::vector<float> l ((size_t) len, 0.0f), r ((size_t) len, 0.0f);
            constexpr int block = 256;
            size_t nextHit = 0;
            for (int pos = 0; pos < len; pos += block)
            {
                const int n = std::min (block, len - pos);
                while (nextHit < hitsAt.size() && hitsAt[nextHit] < pos + n)
                {
                    engine.addHit ((int) (hitsAt[nextHit] - pos), 1.0f);
                    ++nextHit;
                }
                engine.process (nullptr, nullptr, l.data() + pos, r.data() + pos, n);
            }
            out.left.assign (l.begin() + latency, l.end());
            out.right.assign (r.begin() + latency, r.end());
        }
    }

    RenderResult renderHits (const RenderSettings& rs, int numHits, double spacingBeats, int totalSamples)
    {
        auto p = rs.params;
        auto engine = makeEngine (rs, p);
        const double spacing = spacingBeats * 60.0 / std::max (20.0, rs.bpm) * rs.sampleRate;
        std::vector<std::int64_t> at;
        for (int i = 0; i < numHits; ++i)
            at.push_back ((std::int64_t) std::llround (i * spacing));
        RenderResult out;
        run (*engine, at, std::max (1, totalSamples), out);
        return out;
    }

    RenderResult renderSingleHit (const RenderSettings& rs, double minSeconds, double maxSeconds)
    {
        const int maxLen = (int) (maxSeconds * rs.sampleRate);
        auto full = renderHits (rs, 1, 1.0, maxLen);

        // trim the silent end: last sample above -80 dBFS, plus a 50 ms fade-out margin
        const float thresh = 1.0e-4f;
        int last = 0;
        for (int i = full.length() - 1; i >= 0; --i)
            if (std::abs (full.left[(size_t) i]) > thresh || std::abs (full.right[(size_t) i]) > thresh)
            {
                last = i;
                break;
            }
        const int margin = (int) (0.05 * rs.sampleRate);
        const int len = std::clamp (last + margin, (int) (minSeconds * rs.sampleRate), maxLen);
        full.left.resize ((size_t) len);
        full.right.resize ((size_t) len);

        // short fade at the very end so a cut tail never clicks
        const int fade = std::min (len, (int) (0.01 * rs.sampleRate));
        for (int i = 0; i < fade; ++i)
        {
            const float g = (float) i / (float) fade;
            full.left[(size_t) (len - 1 - i)] *= g;
            full.right[(size_t) (len - 1 - i)] *= g;
        }
        return full;
    }

    float rmsDb (const std::vector<float>& l, const std::vector<float>& r, int start, int end)
    {
        double sum = 0.0;
        start = std::max (0, start);
        end = std::min ((int) l.size(), end);
        for (int i = start; i < end; ++i)
            sum += 0.5 * ((double) l[(size_t) i] * l[(size_t) i] + (double) r[(size_t) i] * r[(size_t) i]);
        const double ms = sum / std::max (1, end - start);
        return ms > 0.0 ? (float) (10.0 * std::log10 (ms)) : -200.0f;
    }

    float measureChainLoudness (const ChainSpec& chain, const RenderSettings& base)
    {
        RenderSettings rs = base;
        rs.bpm = 120.0;
        for (auto& c : rs.chains) c = ChainSpec();
        rs.chains[0] = chain;
        rs.chains[0].trimDb = 0.0f;
        auto& p = rs.params;
        p.power = true;
        p.outputDb = 0.0f;
        p.chainsOn = true;
        p.chains[0] = ChainControls();
        p.processing.on = false;
        p.blend.on = false;
        p.blend.clipOn = false;
        p.blend.bandMode = false;
        p.monitor = Monitor::Rumble;

        const int beat = (int) (0.5 * rs.sampleRate);
        auto out = renderHits (rs, 4, 1.0, beat * 4);
        return rmsDb (out.left, out.right, beat * 2, beat * 4);
    }

    float normaliseChain (ChainSpec& chain, const RenderSettings& base, float targetDb)
    {
        const float level = measureChainLoudness (chain, base);
        chain.trimDb = level < -150.0f ? 0.0f : std::clamp (targetDb - level, -24.0f, 24.0f);
        return chain.trimDb;
    }

    float energyBelow (const std::vector<float>& x, double sampleRate, double hz)
    {
        // 4th-order low pass, compare energies
        std::array<Biquad, 2> lp;
        const double* q = butterworthQs (2);
        for (int i = 0; i < 2; ++i)
            lp[(size_t) i].c = BiquadCoeffs::lowPass (hz, q[i], sampleRate);
        double total = 0.0, low = 0.0;
        for (float v : x)
        {
            const float y = lp[1].process (lp[0].process (v));
            total += (double) v * v;
            low += (double) y * y;
        }
        return total > 0.0 ? (float) (low / total) : 0.0f;
    }
}
