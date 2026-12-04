#include "RumbleChain.h"
#include <random>

namespace rumble
{
    ChainSpec ChainSpec::init()
    {
        ChainSpec c;
        c.active = true;
        c.name = "Init";
        auto reverb = ModuleSpec::make (ModuleType::Reverb);
        auto filter = ModuleSpec::make (ModuleType::Filter);
        filter.values[FilterP::HighPass] = 30.0f;
        filter.values[FilterP::LowPass] = 400.0f;
        c.modules = { reverb, filter };
        return c;
    }

    //==============================================================================
    ChainDsp::ChainDsp (const ChainSpec& spec, double sampleRate, int maxBlock)
        : active (spec.active), fs (sampleRate)
    {
        const int n = std::min ((int) spec.modules.size(), kMaxModules);
        for (int i = 0; i < n; ++i)
        {
            const auto& ms = spec.modules[(size_t) i];
            auto m = createModule (ms.type);
            for (int p = 0; p < kMaxParams; ++p)
                m->values[(size_t) p].store (ms.values[(size_t) p]);
            m->bypassed.store (ms.bypassed);
            m->prepare (sampleRate, maxBlock);
            modules.push_back (std::move (m));

            Smoother w;
            w.setTime (15.0, sampleRate);
            w.reset (ms.bypassed ? 0.0f : 1.0f);
            wet.push_back (w);
            idle.push_back (ms.bypassed ? 1 : 0);
        }
        dryL.assign ((size_t) std::max (1, maxBlock), 0.0f);
        dryR.assign ((size_t) std::max (1, maxBlock), 0.0f);

        const double* q = butterworthQs (2);
        for (auto& ch : safety)
            for (int s = 0; s < 2; ++s)
                ch[(size_t) s].c = BiquadCoeffs::highPass (kSafetyHz, q[s], fs);

        trimDb.store (spec.trimDb);
        trim.setTime (30.0, fs);
        trim.reset (dbToGain (spec.trimDb, -100.0f));
    }

    void ChainDsp::reset() noexcept
    {
        for (auto& m : modules) m->reset();
        for (auto& ch : safety) for (auto& b : ch) b.reset();
    }

    void ChainDsp::process (float* l, float* r, int n, const ProcessContext& ctx) noexcept
    {
        if (! active)
        {
            std::fill (l, l + n, 0.0f);
            std::fill (r, r + n, 0.0f);
            return;
        }

        for (size_t i = 0; i < modules.size(); ++i)
        {
            auto& m = *modules[i];
            auto& w = wet[i];
            w.setTarget (m.bypassed.load (std::memory_order_relaxed) ? 0.0f : 1.0f);

            if (! w.isSmoothing() && w.current == 0.0f)
            {
                if (! idle[i])
                {
                    m.reset();   // fully bypassed: start clean when it comes back
                    idle[i] = 1;
                }
                continue;
            }
            idle[i] = 0;

            float base[kMaxParams], eff[kMaxParams];
            for (int p = 0; p < kMaxParams; ++p)
                base[p] = m.values[(size_t) p].load (std::memory_order_relaxed);
            applyMacros (m.type, base, ctx.macros, eff);

            const bool fading = w.isSmoothing() || w.current < 1.0f;
            if (fading)
            {
                std::copy (l, l + n, dryL.begin());
                std::copy (r, r + n, dryR.begin());
            }
            m.process (l, r, n, eff, ctx);
            if (fading)
                for (int s = 0; s < n; ++s)
                {
                    const float g = w.next();
                    l[s] = dryL[(size_t) s] + g * (l[s] - dryL[(size_t) s]);
                    r[s] = dryR[(size_t) s] + g * (r[s] - dryR[(size_t) s]);
                }
        }

        trim.setTarget (dbToGain (trimDb.load (std::memory_order_relaxed), -100.0f));
        for (int s = 0; s < n; ++s)
        {
            const float g = trim.next();
            l[s] = safety[0][1].process (safety[0][0].process (l[s])) * g;
            r[s] = safety[1][1].process (safety[1][0].process (r[s])) * g;
        }
    }

    //==============================================================================
    namespace
    {
        struct Rng
        {
            explicit Rng (std::uint32_t seed) : gen (seed) {}
            std::mt19937 gen;
            float uniform (float lo, float hi) { return std::uniform_real_distribution<float> (lo, hi) (gen); }
            int integer (int lo, int hi)       { return std::uniform_int_distribution<int> (lo, hi) (gen); }
            bool chance (float p)              { return uniform (0.0f, 1.0f) < p; }
            float logUniform (float lo, float hi) { return std::exp (uniform (std::log (lo), std::log (hi))); }
            int weighted (std::initializer_list<float> w)
            {
                float total = 0.0f;
                for (float x : w) total += x;
                float pick = uniform (0.0f, total);
                int i = 0;
                for (float x : w)
                {
                    if (pick < x) return i;
                    pick -= x;
                    ++i;
                }
                return (int) w.size() - 1;
            }
        };

        float whole (float v) { return std::round (v); }

        ModuleSpec randomReverb (Rng& rng)
        {
            auto m = ModuleSpec::make (ModuleType::Reverb);
            m.values[ReverbP::Decay]    = whole (rng.logUniform (8.0f, 60.0f));   // 0.8 .. 6 s
            m.values[ReverbP::Size]     = whole (rng.uniform (30.0f, 90.0f));
            m.values[ReverbP::PreDelay] = whole (rng.chance (0.6f) ? 0.0f : rng.uniform (5.0f, 40.0f));
            m.values[ReverbP::Damping]  = whole (rng.uniform (30.0f, 80.0f));
            m.values[ReverbP::Mix]      = whole (rng.uniform (85.0f, 100.0f));
            return m;
        }

        ModuleSpec randomDelay (Rng& rng)
        {
            auto m = ModuleSpec::make (ModuleType::Delay);
            static const int syncs[] = { 4, 5, 6, 7, 8, 9 };   // 1/8. .. 1/16t
            m.values[DelayP::Sync]     = (float) syncs[rng.integer (0, 5)];
            m.values[DelayP::Feedback] = whole (rng.uniform (20.0f, 60.0f));
            m.values[DelayP::Damping]  = whole (rng.uniform (30.0f, 70.0f));
            m.values[DelayP::Mix]      = whole (rng.uniform (15.0f, 45.0f));
            return m;
        }

        ModuleSpec randomDistortion (Rng& rng)
        {
            auto m = ModuleSpec::make (ModuleType::Distortion);
            m.values[DistortionP::Mode]  = (float) rng.weighted ({ 35.0f, 15.0f, 25.0f, 15.0f, 10.0f });
            const bool crush = (int) m.values[DistortionP::Mode] == (int) DistortionMode::Crush;
            m.values[DistortionP::Drive] = whole (crush ? rng.uniform (20.0f, 55.0f) : rng.uniform (20.0f, 80.0f));
            m.values[DistortionP::Tone]  = whole (rng.uniform (30.0f, 80.0f));
            m.values[DistortionP::Mix]   = whole (rng.uniform (50.0f, 100.0f));
            return m;
        }

        ModuleSpec randomFilter (Rng& rng)
        {
            auto m = ModuleSpec::make (ModuleType::Filter);
            m.values[FilterP::HighPass] = whole (rng.uniform (25.0f, 60.0f));
            m.values[FilterP::LowPass]  = whole (rng.logUniform (150.0f, 900.0f));
            if (rng.chance (0.5f))
            {
                m.values[FilterP::BellFreq] = whole (rng.logUniform (60.0f, 200.0f));
                m.values[FilterP::BellGain] = whole (rng.uniform (-6.0f, 4.0f));
                m.values[FilterP::BellQ]    = whole (rng.uniform (7.0f, 15.0f));
            }
            return m;
        }
    }

    ChainSpec randomiseChain (std::uint32_t seed)
    {
        Rng rng (seed);
        ChainSpec c;
        c.active = true;
        c.seed = seed;
        c.name = "Random " + std::to_string (seed % 100000u);

        const bool twoReverbs = rng.chance (0.2f);
        const bool delay      = rng.chance (0.4f);
        const bool dist       = rng.chance (0.6f);
        const bool distBefore = dist && rng.chance (0.3f);    // usually the tail is driven, not the punch
        const bool delayFirst = delay && rng.chance (0.7f);
        const bool gainLast   = rng.chance (0.2f);

        std::vector<ModuleSpec> m;
        if (delayFirst) m.push_back (randomDelay (rng));
        if (distBefore) m.push_back (randomDistortion (rng));
        m.push_back (randomReverb (rng));
        if (twoReverbs)
        {
            auto second = randomReverb (rng);
            second.values[ReverbP::Decay] = whole (std::max (4.0f, second.values[ReverbP::Decay] * 0.5f));
            m.push_back (second);
        }
        if (delay && ! delayFirst) m.push_back (randomDelay (rng));
        if (dist && ! distBefore) m.push_back (randomDistortion (rng));

        // rule: a filter after any distortion; always end with a rumble low pass unless the
        // chain is short and the dice say otherwise
        if (dist || rng.chance (0.75f))
            m.push_back (randomFilter (rng));

        if (gainLast)
        {
            auto g = ModuleSpec::make (ModuleType::Gain);
            g.values[GainP::Width] = whole (rng.uniform (60.0f, 130.0f));
            m.push_back (g);
        }

        if ((int) m.size() > kMaxModules)
            m.resize ((size_t) kMaxModules);
        c.modules = std::move (m);
        return c;
    }
}
