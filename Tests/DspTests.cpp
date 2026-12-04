#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "DSP/OfflineRenderer.h"
#include <chrono>

using namespace rumble;
using Catch::Approx;

namespace
{
    constexpr double fs = 48000.0;

    float peak (const std::vector<float>& x, int from = 0, int to = -1)
    {
        if (to < 0) to = (int) x.size();
        float p = 0.0f;
        for (int i = from; i < to; ++i) p = std::max (p, std::abs (x[(size_t) i]));
        return p;
    }

    bool allFinite (const std::vector<float>& x)
    {
        for (float v : x) if (! std::isfinite (v)) return false;
        return true;
    }

    double sineGain (const std::function<float (float)>& f, double hz, int settle = 48000, int measure = 48000)
    {
        double inE = 0.0, outE = 0.0;
        for (int i = 0; i < settle + measure; ++i)
        {
            const float x = (float) std::sin (kTwoPi * hz * i / fs);
            const float y = f (x);
            if (i >= settle) { inE += x * x; outE += y * y; }
        }
        return std::sqrt (outE / inE);
    }

    RenderSettings baseSettings()
    {
        RenderSettings rs;
        rs.chains[0] = ChainSpec::init();
        rs.bpm = 120.0;
        return rs;
    }
}

//==============================================================================
TEST_CASE ("Biquad low pass is -3 dB at the cutoff and flat at DC")
{
    const auto c = BiquadCoeffs::lowPass (1000.0, 0.70710678, fs);
    REQUIRE (c.magnitudeAt (1000.0, fs) == Approx (0.7071).margin (0.002));
    REQUIRE (c.magnitudeAt (10.0, fs) == Approx (1.0).margin (0.001));
    Biquad b; b.c = c;
    REQUIRE (sineGain ([&] (float x) { return b.process (x); }, 1000.0) == Approx (0.7071).margin (0.01));
}

TEST_CASE ("Smoother reaches 99 % of a step after its time")
{
    Smoother s;
    s.setTime (20.0, fs);
    s.reset (0.0f);
    s.setTarget (1.0f);
    const int n = (int) (0.02 * fs);
    for (int i = 0; i < n - 1; ++i) s.next();
    REQUIRE (s.next() == Approx (0.99f).margin (0.002f));
}

TEST_CASE ("Every module processes without NaN and stays bounded")
{
    for (int t = 0; t < kNumModuleTypes; ++t)
    {
        auto m = createModule ((ModuleType) t);
        m->prepare (fs, 64);
        float v[kMaxParams];
        const auto& info = moduleInfo ((ModuleType) t);
        for (int p = 0; p < kMaxParams; ++p) v[p] = (float) info.params[(size_t) p].def;
        if ((ModuleType) t == ModuleType::Distortion) v[DistortionP::Drive] = 100.0f;

        FastRandom rng;
        std::vector<float> l (64), r (64), all;
        ProcessContext ctx;
        for (int b = 0; b < 1500; ++b)
        {
            for (int i = 0; i < 64; ++i) { l[(size_t) i] = rng.nextBipolar() * 0.5f; r[(size_t) i] = rng.nextBipolar() * 0.5f; }
            m->process (l.data(), r.data(), 64, v, ctx);
            all.insert (all.end(), l.begin(), l.end());
        }
        INFO (info.name);
        REQUIRE (allFinite (all));
        REQUIRE (peak (all) < 8.0f);
    }
}

TEST_CASE ("Reverb decays at about its RT60")
{
    ReverbModule rv;
    rv.prepare (fs, 64);
    float v[kMaxParams] = { 20.0f, 60.0f, 0.0f, 0.0f, 100.0f };   // 2.0 s, no damping
    ProcessContext ctx;
    const int total = (int) (3.0 * fs);
    std::vector<float> out;
    std::vector<float> l (64), r (64);
    for (int pos = 0; pos < total; pos += 64)
    {
        std::fill (l.begin(), l.end(), 0.0f);
        std::fill (r.begin(), r.end(), 0.0f);
        if (pos == 0) { l[0] = 1.0f; r[0] = 1.0f; }
        rv.process (l.data(), r.data(), 64, v, ctx);
        out.insert (out.end(), l.begin(), l.end());
    }
    auto energyDb = [&] (double t0, double t1)
    {
        std::vector<float> zero (out.size(), 0.0f);
        return offline::rmsDb (out, out, (int) (t0 * fs), (int) (t1 * fs));
    };
    const float e1 = energyDb (0.3, 0.5), e2 = energyDb (1.3, 1.5);
    // 1 s later the level should have dropped about 30 dB (RT60 = 2 s)
    REQUIRE (e1 - e2 == Approx (30.0f).margin (6.0f));
}

TEST_CASE ("Synced delay lands on the note length")
{
    float v[kMaxParams] = { 5.0f, 250.0f, 0.0f, 0.0f, 100.0f };   // 1/8, no feedback, wet only
    REQUIRE (DelayModule::delayMs (v, 120.0) == Approx (250.0));
    v[DelayP::Sync] = 2.0f;   // 1/4
    REQUIRE (DelayModule::delayMs (v, 120.0) == Approx (500.0));
    v[DelayP::Sync] = 9.0f;   // 1/16t
    REQUIRE (DelayModule::delayMs (v, 120.0) == Approx (83.3333).margin (0.01));
    v[DelayP::Sync] = 4.0f;   // 1/8.
    REQUIRE (DelayModule::delayMs (v, 120.0) == Approx (375.0));

    DelayModule d;
    d.prepare (fs, 64);
    v[DelayP::Sync] = 5.0f;
    ProcessContext ctx;
    std::vector<float> out, l (64), r (64);
    for (int pos = 0; pos < (int) fs; pos += 64)
    {
        std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
        if (pos == 0) l[0] = r[0] = 1.0f;
        d.process (l.data(), r.data(), 64, v, ctx);
        out.insert (out.end(), l.begin(), l.end());
    }
    int at = 0;
    for (int i = 0; i < (int) out.size(); ++i)
        if (std::abs (out[(size_t) i]) > std::abs (out[(size_t) at])) at = i;
    REQUIRE (at == Approx (0.25 * fs).margin (2));
}

TEST_CASE ("Macros move the mapped parameters")
{
    const auto spec = ModuleSpec::make (ModuleType::Reverb);
    float e[kMaxParams];
    Macros m;
    applyMacros (ModuleType::Reverb, spec.values.data(), m, e);
    REQUIRE (e[ReverbP::Decay] == Approx (spec.values[ReverbP::Decay]));
    m.space = 1.0f;
    applyMacros (ModuleType::Reverb, spec.values.data(), m, e);
    REQUIRE (e[ReverbP::Decay] > spec.values[ReverbP::Decay] * 2.5f);
    REQUIRE (e[ReverbP::Size] > spec.values[ReverbP::Size]);

    const auto f = ModuleSpec::make (ModuleType::Filter);
    m = Macros();
    m.tone = 0.0f;
    float base[kMaxParams] = { 30.0f, 400.0f, 100.0f, 0.0f, 10.0f };
    applyMacros (ModuleType::Filter, base, m, e);
    REQUIRE (e[FilterP::LowPass] == Approx (100.0f));
    REQUIRE (macroAffects (ModuleType::Distortion, Macro::Drive));
    REQUIRE_FALSE (macroAffects (ModuleType::Reverb, Macro::Drive));
    (void) f;
}

TEST_CASE ("Ducking envelope shape")
{
    EnvParams p;
    p.depth = 100.0f; p.attackMs = 2.0f; p.holdMs = 40.0f; p.releaseMs = 100.0f; p.curve = 0.0f;
    REQUIRE (envelopeGainAt (p, 0.0) == Approx (1.0f));
    REQUIRE (envelopeGainAt (p, 1.0) == Approx (0.5f));
    REQUIRE (envelopeGainAt (p, 10.0) == Approx (0.0f));
    REQUIRE (envelopeGainAt (p, 41.9) == Approx (0.0f));
    REQUIRE (envelopeGainAt (p, 92.0) == Approx (0.5f));   // linear curve: half way up
    REQUIRE (envelopeGainAt (p, 200.0) == Approx (1.0f));
    p.depth = 50.0f;
    REQUIRE (envelopeGainAt (p, 10.0) == Approx (0.5f));
    p.curve = 100.0f;
    REQUIRE (envelopeGainAt (p, 92.0) < 0.6f);   // slow start
}

TEST_CASE ("Partitioned convolver reproduces the impulse response")
{
    PartitionedConvolver c;
    std::vector<float> ir (700);
    for (size_t i = 0; i < ir.size(); ++i) ir[i] = std::sin ((float) i * 0.1f) * std::exp (-(float) i / 200.0f);
    c.prepare ((int) ir.size());
    c.setImpulse (ir.data(), (int) ir.size());
    std::vector<float> out;
    for (int i = 0; i < 2000; ++i)
        out.push_back (c.processSample (i == 0 ? 1.0f : 0.0f));
    for (size_t i = 0; i < ir.size(); ++i)
        REQUIRE (out[i + PartitionedConvolver::kBlock] == Approx (ir[i]).margin (1.0e-4));
}

TEST_CASE ("Band splitter: bands sum back to the input")
{
    for (bool linear : { false, true })
    {
        BandSplitter b;
        b.prepare (fs, 64);
        b.setLinearPhase (linear);
        for (double hz : { 40.0, 120.0, 400.0, 2000.0 })
        {
            b.reset();
            double inE = 0.0, outE = 0.0;
            std::vector<float> l (64), r (64), lo0 (64), lo1 (64), mi0 (64), mi1 (64), hi0 (64), hi1 (64);
            float* lo[2] = { lo0.data(), lo1.data() };
            float* mi[2] = { mi0.data(), mi1.data() };
            float* hi[2] = { hi0.data(), hi1.data() };
            std::vector<float> inHist, outHist;
            for (int pos = 0; pos < (int) (1.5 * fs); pos += 64)
            {
                for (int i = 0; i < 64; ++i) l[(size_t) i] = r[(size_t) i] = (float) std::sin (kTwoPi * hz * (pos + i) / fs);
                b.process (l.data(), r.data(), 64, 120.0f, 800.0f, lo, mi, hi);
                for (int i = 0; i < 64; ++i)
                {
                    inHist.push_back (l[(size_t) i]);
                    outHist.push_back (lo0[(size_t) i] + mi0[(size_t) i] + hi0[(size_t) i]);
                }
            }
            const int start = (int) (0.5 * fs);
            for (size_t i = (size_t) start; i < inHist.size(); ++i) { inE += inHist[i] * inHist[i]; outE += outHist[i] * outHist[i]; }
            INFO ((linear ? "linear " : "minimum ") << hz << " Hz");
            REQUIRE (std::sqrt (outE / inE) == Approx (1.0).margin (0.02));

            if (linear)
            {
                // exactly the input, delayed by the latency
                const int lat = b.linearPhaseLatency();
                for (size_t i = (size_t) start; i < inHist.size(); i += 997)
                    REQUIRE (outHist[i] == Approx (inHist[i - (size_t) lat]).margin (2.0e-3));
            }
        }
    }
}

TEST_CASE ("Hilbert pair keeps 90 degrees across the rumble band")
{
    for (double hz : { 30.0, 60.0, 150.0, 1000.0, 8000.0 })
    {
        HilbertPair h;
        double dot = 0.0, ea = 0.0, eb = 0.0;
        for (int i = 0; i < (int) (2.0 * fs); ++i)
        {
            float a, b;
            h.process ((float) std::sin (kTwoPi * hz * i / fs), a, b);
            if (i > (int) fs) { dot += a * b; ea += a * a; eb += b * b; }
        }
        const double corr = dot / std::sqrt (ea * eb);   // cos(phase difference)
        INFO (hz << " Hz: correlation " << corr);
        REQUIRE (std::abs (corr) < 0.03);                // within ~2 degrees of 90
        REQUIRE (std::sqrt (ea / eb) == Approx (1.0).margin (0.02));
    }
}

TEST_CASE ("4x oversampler: unity in band, constant latency")
{
    Oversampler4x os;
    std::vector<float> out;
    for (int i = 0; i < 400; ++i)
    {
        float up[4];
        os.upsample (i == 10 ? 1.0f : 0.0f, up);
        out.push_back (os.downsample (up));
    }
    int at = 0;
    for (int i = 0; i < (int) out.size(); ++i)
        if (std::abs (out[(size_t) i]) > std::abs (out[(size_t) at])) at = i;
    REQUIRE (at - 10 == Oversampler4x::kLatency);

    // a low sine comes out exactly kLatency samples later
    Oversampler4x os3;
    std::vector<float> in, o;
    for (int i = 0; i < 4000; ++i)
    {
        float up[4];
        in.push_back ((float) std::sin (kTwoPi * 100.0 * i / fs));
        os3.upsample (in.back(), up);
        o.push_back (os3.downsample (up));
    }
    for (int i = 1000; i < 4000; i += 37)
        REQUIRE (o[(size_t) i] == Approx (in[(size_t) (i - Oversampler4x::kLatency)]).margin (2.0e-3));

    Oversampler4x os2;
    REQUIRE (sineGain ([&] (float x) { float up[4]; os2.upsample (x, up); return os2.downsample (up); }, 1000.0) == Approx (1.0).margin (0.01));
}

TEST_CASE ("Clipper never exceeds the ceiling")
{
    const auto curve = defaultClipCurve();
    for (auto mode : { ClipMode::Hard, ClipMode::Soft, ClipMode::Curve })
        for (float x : { -10.0f, -1.0f, -0.3f, 0.0f, 0.2f, 0.7f, 1.5f, 40.0f })
            REQUIRE (std::abs (clipSample (mode, x, 0.5f, curve)) <= 0.5f + 1.0e-6f);
    REQUIRE (clipSample (ClipMode::Soft, 0.01f, 1.0f, curve) == Approx (0.01f).margin (1.0e-4));
    REQUIRE (clipSample (ClipMode::Curve, 0.2f, 1.0f, curve) == Approx (0.2f).margin (1.0e-3));
}

TEST_CASE ("Punch synth and velocity")
{
    REQUIRE (PunchSynth::velocityGain (1.0f, 50.0f) == Approx (1.0f));
    REQUIRE (PunchSynth::velocityGain (0.0f, 50.0f) == Approx (0.5f));
    REQUIRE (PunchSynth::velocityGain (0.0f, 0.0f) == Approx (1.0f));

    PunchSynth p;
    p.prepare (fs);
    PunchParams pp;
    p.trigger (1.0f, pp);
    std::vector<float> l ((size_t) fs, 0.0f), r ((size_t) fs, 0.0f);
    p.process (l.data(), r.data(), (int) fs, pp, nullptr);
    REQUIRE (peak (l) > 0.5f);
    REQUIRE (peak (l) <= 1.0f);
    REQUIRE (peak (l, (int) (0.9 * fs)) < 1.0e-3f);   // decayed
}

//==============================================================================
TEST_CASE ("Randomiser follows its rules and is reproducible")
{
    for (std::uint32_t seed = 1; seed <= 300; ++seed)
    {
        const auto c = randomiseChain (seed);
        REQUIRE (c == randomiseChain (seed));
        REQUIRE (c.active);
        REQUIRE ((int) c.modules.size() <= kMaxModules);

        bool hasReverb = false;
        int lastDist = -1, lastFilter = -1;
        for (int i = 0; i < (int) c.modules.size(); ++i)
        {
            const auto t = c.modules[(size_t) i].type;
            hasReverb = hasReverb || t == ModuleType::Reverb;
            if (t == ModuleType::Distortion) lastDist = i;
            if (t == ModuleType::Filter) lastFilter = i;
            if (t == ModuleType::Gain) REQUIRE (i == (int) c.modules.size() - 1);

            // every value inside its range, whole numbers
            const auto& info = moduleInfo (t);
            for (int p = 0; p < info.numParams; ++p)
            {
                const float v = c.modules[(size_t) i].values[(size_t) p];
                REQUIRE (v >= (float) info.params[(size_t) p].min);
                REQUIRE (v <= (float) info.params[(size_t) p].max);
                REQUIRE (v == std::round (v));
            }
        }
        REQUIRE (hasReverb);
        if (lastDist >= 0)
            REQUIRE (lastFilter > lastDist);
    }
    REQUIRE (randomiseChain (1) != randomiseChain (2));
}

TEST_CASE ("Every roll stays within loudness and low-end limits")
{
    auto base = baseSettings();
    for (std::uint32_t seed = 100; seed < 124; ++seed)
    {
        auto c = randomiseChain (seed);
        offline::normaliseChain (c, base);
        const float level = offline::measureChainLoudness (c, base) + c.trimDb;
        INFO ("seed " << seed << " trim " << c.trimDb);
        REQUIRE (level == Approx (offline::kTargetLoudnessDb).margin (1.0f));

        // low end: hardly anything below 20 Hz (safety filter at the end of every chain)
        RenderSettings rs = base;
        rs.chains[0] = c;
        rs.params.processing.on = false;
        rs.params.blend.on = false;
        rs.params.monitor = Monitor::Rumble;
        const auto out = offline::renderHits (rs, 4, 1.0, (int) (2.0 * fs));
        REQUIRE (offline::energyBelow (out.left, fs, 20.0) < 0.03f);
        REQUIRE (allFinite (out.left));
    }
}

//==============================================================================
TEST_CASE ("Engine renders the punch, the rumble and the monitors")
{
    auto rs = baseSettings();
    const int len = (int) fs;
    const auto full = offline::renderHits (rs, 2, 1.0, len);
    REQUIRE (allFinite (full.left));
    REQUIRE (peak (full.left) > 0.3f);
    REQUIRE (peak (full.left) <= 1.0f + 1.0e-3f);   // clipper on, ceiling 0 dB

    rs.params.monitor = Monitor::Punch;
    const auto punchOnly = offline::renderHits (rs, 2, 1.0, len);
    rs.params.monitor = Monitor::Rumble;
    const auto rumbleOnly = offline::renderHits (rs, 2, 1.0, len);
    // the punch has died away by 0.45 s, the rumble has not
    REQUIRE (peak (punchOnly.left, (int) (0.42 * fs), (int) (0.49 * fs)) < 0.01f);
    REQUIRE (peak (rumbleOnly.left, (int) (0.2 * fs), (int) (0.49 * fs)) > 0.01f);

    // ducking: right at the second hit (hold) the rumble is silent
    const int hit2 = (int) (0.5 * fs);
    REQUIRE (peak (rumbleOnly.left, hit2 + (int) (0.005 * fs), hit2 + (int) (0.03 * fs)) < 0.01f);

    rs.params.monitor = Monitor::Rumble2;   // chain 2 is empty
    const auto empty = offline::renderHits (rs, 2, 1.0, len);
    REQUIRE (peak (empty.left) < 1.0e-6f);
}

TEST_CASE ("Engine latency: oversampling plus linear-phase crossover")
{
    BlendParams b;
    REQUIRE (RumbleEngine::latencyFor (b, fs) == Oversampler4x::kLatency);
    b.bandMode = true;
    REQUIRE (RumbleEngine::latencyFor (b, fs) == Oversampler4x::kLatency);
    b.linearPhase = true;
    REQUIRE (RumbleEngine::latencyFor (b, fs) == Oversampler4x::kLatency + BandSplitter::linearLatencyFor (fs));

    // the offline render removes the latency: the hit starts at sample 0 in both modes
    auto rs = baseSettings();
    rs.params.monitor = Monitor::Punch;
    rs.params.blend.clipOn = false;
    const auto a = offline::renderHits (rs, 1, 1.0, 4800);
    rs.params.blend.bandMode = true;
    rs.params.blend.linearPhase = true;
    const auto c = offline::renderHits (rs, 1, 1.0, 4800);
    for (int i = 0; i < 4800; i += 50)
        REQUIRE (c.left[(size_t) i] == Approx (a.left[(size_t) i]).margin (1.0e-3));
}

TEST_CASE ("Live chain swap crossfades without a click")
{
    RumbleEngine e;
    e.prepare (fs, 256);
    EngineParams p;
    p.blend.on = false;
    p.monitor = Monitor::Rumble;
    e.setParams (p);
    e.postChain (0, ChainSpec::init());

    std::vector<float> l (256), r (256), all;
    for (int b = 0; b < 400; ++b)
    {
        if (b % 94 == 0) e.addHit (0, 1.0f);
        if (b == 150)
        {
            auto c = randomiseChain (7);
            e.postChain (0, c);
        }
        e.process (nullptr, nullptr, l.data(), r.data(), 256);
        all.insert (all.end(), l.begin(), l.end());
        if (b % 50 == 0) e.collectGarbage();
    }
    REQUIRE (allFinite (all));
    float maxJump = 0.0f;
    for (size_t i = 150 * 256 - 10; i < 150 * 256 + 3000; ++i)
        maxJump = std::max (maxJump, std::abs (all[i] - all[i - 1]));
    REQUIRE (maxJump < 0.05f);
}

TEST_CASE ("HandOver deletes only objects the audio thread can no longer use")
{
    struct Obj { std::uint64_t seq = 0; };
    HandOver<Obj> h;
    auto* a = h.post (std::make_unique<Obj>());
    Obj* active = h.adopt (nullptr, nullptr);
    REQUIRE (active == a);
    auto* b = h.post (std::make_unique<Obj>());
    h.collectGarbage();                                  // a still in use
    Obj* fresh = h.adopt (active, nullptr);
    REQUIRE (fresh == b);
    h.publish (b, a);                                    // a is fading
    h.collectGarbage();
    REQUIRE (a->seq == 1);                               // still alive (would crash under ASan otherwise)
    h.publish (b, nullptr);                              // fade done
    h.collectGarbage();
    REQUIRE (h.getLatest() == b);
}

TEST_CASE ("CPU: three busy chains at 48 kHz, 128-sample blocks", "[.bench]")
{
    RumbleEngine e;
    e.prepare (fs, 128);
    EngineParams p;
    p.blend.bandMode = true;
    e.setParams (p);
    for (int i = 0; i < kNumChains; ++i)
    {
        ChainSpec c = ChainSpec::init();
        c.modules.insert (c.modules.begin(), ModuleSpec::make (ModuleType::Delay));
        c.modules.push_back (ModuleSpec::make (ModuleType::Distortion));
        c.modules.push_back (ModuleSpec::make (ModuleType::Reverb));
        c.modules.push_back (ModuleSpec::make (ModuleType::Filter));
        e.postChain (i, c);
    }
    std::vector<float> l (128), r (128);
    const int blocks = (int) (10.0 * fs / 128);
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; ++b)
    {
        if (b % 188 == 0) e.addHit (0, 1.0f);
        e.process (nullptr, nullptr, l.data(), r.data(), 128);
    }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    WARN ("10 s of audio in " << secs << " s = " << secs * 10.0 << " % of one core");
}
