#include "Modules.h"
#include <cstdio>

namespace rumble
{
    namespace
    {
        const char* const kSyncChoices[] = { "Free", "1/4.", "1/4", "1/4t", "1/8.", "1/8", "1/8t", "1/16.", "1/16", "1/16t" };
        const char* const kDistModes[]   = { "Soft", "Hard", "Tube", "Fold", "Crush" };

        const std::array<ModuleInfo, kNumModuleTypes> kModules {{
            { ModuleType::Reverb, "reverb", "Reverb", 5, {{
                { "decay",    "Decay",     2, 150,  25, Unit::Seconds10, true },
                { "size",     "Size",      0, 100,  60, Unit::Percent },
                { "predelay", "Pre-Delay", 0, 200,   0, Unit::Ms },
                { "damping",  "Damping",   0, 100,  50, Unit::Percent },
                { "mix",      "Mix",       0, 100, 100, Unit::Percent } }} },
            { ModuleType::Delay, "delay", "Delay", 5, {{
                { "sync",     "Sync",      0,   9,   5, Unit::Choice, false, kSyncChoices },
                { "time",     "Time",      1, 2000, 250, Unit::Ms, true },
                { "feedback", "Feedback",  0,  95,  35, Unit::Percent },
                { "damping",  "Damping",   0, 100,  50, Unit::Percent },
                { "mix",      "Mix",       0, 100,  30, Unit::Percent } }} },
            { ModuleType::Distortion, "distortion", "Distortion", 5, {{
                { "drive",    "Drive",     0, 100,  40, Unit::Percent },
                { "mode",     "Mode",      0,   4,   0, Unit::Choice, false, kDistModes },
                { "tone",     "Tone",      0, 100,  70, Unit::Percent },
                { "mix",      "Mix",       0, 100, 100, Unit::Percent },
                { "output",   "Output",  -24,  12,   0, Unit::Db } }} },
            { ModuleType::Filter, "filter", "EQ / Filter", 5, {{
                { "hp",       "High Pass",   20,  2000,    20, Unit::Hz, true },
                { "lp",       "Low Pass",    40, 20000, 20000, Unit::Hz, true },
                { "bellfreq", "Bell Freq",   30,  5000,   100, Unit::Hz, true },
                { "bellgain", "Bell Gain",  -24,    24,     0, Unit::Db },
                { "bellq",    "Bell Q",       1,   100,    10, Unit::Q10 } }} },
            { ModuleType::Gain, "gain", "Gain", 2, {{
                { "level",    "Level",     -60,  12,   0, Unit::Db },
                { "width",    "Width",       0, 200, 100, Unit::Percent },
                {}, {}, {} }} },
        }};

        inline float clampf (float v, float lo, float hi) noexcept { return std::min (hi, std::max (lo, v)); }
        inline float macroOffset (float m) noexcept { return (m - 0.5f) * 2.0f; }   // -1 .. +1
    }

    const ModuleInfo& moduleInfo (ModuleType t) noexcept
    {
        return kModules[(size_t) std::clamp ((int) t, 0, kNumModuleTypes - 1)];
    }

    ModuleType moduleTypeFromId (const std::string& id, bool* ok) noexcept
    {
        for (auto& m : kModules)
            if (id == m.id)
            {
                if (ok) *ok = true;
                return m.type;
            }
        if (ok) *ok = false;
        return ModuleType::Gain;
    }

    std::string describeParam (const ParamInfo& p, float value)
    {
        const int v = (int) std::lround (value);
        char buf[64];
        switch (p.unit)
        {
            case Unit::Percent:   std::snprintf (buf, sizeof (buf), "%d %%", v); break;
            case Unit::Ms:        std::snprintf (buf, sizeof (buf), "%d ms", v); break;
            case Unit::Hz:        if (v >= 1000) std::snprintf (buf, sizeof (buf), "%.2f kHz", v / 1000.0);
                                  else           std::snprintf (buf, sizeof (buf), "%d Hz", v);
                                  break;
            case Unit::Db:        if (p.min <= -60 && v <= -60) std::snprintf (buf, sizeof (buf), "-inf dB");
                                  else           std::snprintf (buf, sizeof (buf), "%+d dB", v);
                                  break;
            case Unit::Seconds10: std::snprintf (buf, sizeof (buf), "%.1f s", v / 10.0); break;
            case Unit::Q10:       std::snprintf (buf, sizeof (buf), "Q %.1f", v / 10.0); break;
            case Unit::Choice:    std::snprintf (buf, sizeof (buf), "%s", p.choices != nullptr ? p.choices[std::clamp (v, p.min, p.max) - p.min] : "?"); break;
            case Unit::Plain:
            default:              std::snprintf (buf, sizeof (buf), "%d", v); break;
        }
        return buf;
    }

    //==============================================================================
    void applyMacros (ModuleType t, const float* b, const Macros& m, float* e) noexcept
    {
        for (int i = 0; i < kMaxParams; ++i)
            e[i] = b[i];

        const float space = macroOffset (m.space), drive = macroOffset (m.drive), tone = macroOffset (m.tone);
        switch (t)
        {
            case ModuleType::Reverb:
                e[ReverbP::Decay]   = clampf (b[ReverbP::Decay] * std::pow (2.0f, space * 1.5f), 1.0f, 300.0f);
                e[ReverbP::Size]    = clampf (b[ReverbP::Size] + space * 35.0f, 0.0f, 100.0f);
                e[ReverbP::Damping] = clampf (b[ReverbP::Damping] - tone * 40.0f, 0.0f, 100.0f);
                break;
            case ModuleType::Delay:
                e[DelayP::Mix]      = clampf (b[DelayP::Mix] * std::pow (2.0f, space), 0.0f, 100.0f);
                e[DelayP::Feedback] = clampf (b[DelayP::Feedback] + space * 25.0f, 0.0f, 95.0f);
                e[DelayP::Damping]  = clampf (b[DelayP::Damping] - tone * 40.0f, 0.0f, 100.0f);
                break;
            case ModuleType::Distortion:
                e[DistortionP::Drive] = clampf (b[DistortionP::Drive] + drive * 50.0f, 0.0f, 100.0f);
                e[DistortionP::Tone]  = clampf (b[DistortionP::Tone] + tone * 40.0f, 0.0f, 100.0f);
                break;
            case ModuleType::Filter:
                e[FilterP::HighPass] = clampf (b[FilterP::HighPass] * std::pow (2.0f, tone), 20.0f, 2000.0f);
                e[FilterP::LowPass]  = clampf (b[FilterP::LowPass] * std::pow (4.0f, tone), 40.0f, 20000.0f);
                break;
            case ModuleType::Gain:
            case ModuleType::Count:
            default:
                break;
        }
    }

    bool macroAffects (ModuleType t, Macro m) noexcept
    {
        switch (t)
        {
            case ModuleType::Reverb:     return m == Macro::Space || m == Macro::Tone;
            case ModuleType::Delay:      return m == Macro::Space || m == Macro::Tone;
            case ModuleType::Distortion: return m == Macro::Drive || m == Macro::Tone;
            case ModuleType::Filter:     return m == Macro::Tone;
            case ModuleType::Gain:
            case ModuleType::Count:
            default:                     return false;
        }
    }

    std::unique_ptr<Module> createModule (ModuleType t)
    {
        switch (t)
        {
            case ModuleType::Reverb:     return std::make_unique<ReverbModule>();
            case ModuleType::Delay:      return std::make_unique<DelayModule>();
            case ModuleType::Distortion: return std::make_unique<DistortionModule>();
            case ModuleType::Filter:     return std::make_unique<FilterModule>();
            case ModuleType::Gain:
            case ModuleType::Count:
            default:                     return std::make_unique<GainModule>();
        }
    }

    //==============================================================================
    // Reverb
    //==============================================================================
    namespace
    {
        // Mutually prime-ish line lengths (ms at size scale 1), spread so the modes don't bunch up.
        constexpr double kLineMs[ReverbModule::kLines] = { 29.7, 37.1, 41.1, 43.7, 49.1, 53.3, 61.1, 67.7 };
        constexpr double kDiffMsL[ReverbModule::kDiffusers] = { 4.71, 3.63, 12.73, 9.31 };
        constexpr double kDiffMsR[ReverbModule::kDiffusers] = { 4.93, 3.37, 11.87, 9.97 };
        constexpr double kLfoHz[ReverbModule::kLines] = { 0.31, 0.47, 0.59, 0.73, 0.37, 0.53, 0.67, 0.41 };
        constexpr double kMaxScale = 2.0, kMinScale = 0.3;
        constexpr double kModMs = 0.35;

        // two orthogonal output taps
        constexpr float kOutL[ReverbModule::kLines] = { 1, -1, 1, -1, 1, -1, 1, -1 };
        constexpr float kOutR[ReverbModule::kLines] = { 1, 1, -1, -1, 1, 1, -1, -1 };

        double sizeToScale (float size) noexcept { return kMinScale * std::pow (kMaxScale / kMinScale, std::clamp (size, 0.0f, 100.0f) / 100.0); }
        double dampingToHz (float d) noexcept    { return 20000.0 * std::pow (250.0 / 20000.0, std::clamp (d, 0.0f, 100.0f) / 100.0); }
    }

    void ReverbModule::prepare (double sampleRate, int)
    {
        fs = sampleRate;
        preL.setMaxSamples ((int) (0.25 * fs) + 4);
        preR.setMaxSamples ((int) (0.25 * fs) + 4);
        for (int i = 0; i < kDiffusers; ++i)
        {
            diffL[(size_t) i].line.setMaxSamples ((int) (kDiffMsL[i] * 0.001 * fs * kMaxScale) + 8);
            diffR[(size_t) i].line.setMaxSamples ((int) (kDiffMsR[i] * 0.001 * fs * kMaxScale) + 8);
        }
        for (int i = 0; i < kLines; ++i)
        {
            lines[(size_t) i].setMaxSamples ((int) ((kLineMs[i] * kMaxScale + kModMs * 2.0) * 0.001 * fs) + 8);
            const double w = kTwoPi * kLfoHz[i] / fs;
            lfoRotC[(size_t) i] = (float) std::cos (w);
            lfoRotS[(size_t) i] = (float) std::sin (w);
        }
        dcL.setup (fs);
        dcR.setup (fs);
        scale.setTime (150.0, fs);
        preDelay.setTime (60.0, fs);
        mix.setTime (20.0, fs);
        reset();
    }

    void ReverbModule::reset()
    {
        preL.reset(); preR.reset();
        for (auto& a : diffL) a.line.reset();
        for (auto& a : diffR) a.line.reset();
        for (auto& l : lines) l.reset();
        for (auto& d : damp) d.reset();
        for (int i = 0; i < kLines; ++i)
        {
            const double ph = kTwoPi * i / kLines;
            lfoCos[(size_t) i] = (float) std::cos (ph);
            lfoSin[(size_t) i] = (float) std::sin (ph);
        }
        dcL.reset(); dcR.reset();
        first = true;
    }

    void ReverbModule::process (float* l, float* r, int n, const float* v, const ProcessContext&)
    {
        const double t60 = std::max (0.1, v[ReverbP::Decay] / 10.0);
        const double targetScale = sizeToScale (v[ReverbP::Size]);
        const float targetPre = (float) (std::clamp (v[ReverbP::PreDelay], 0.0f, 200.0f) * 0.001 * fs);
        const float targetMix = std::clamp (v[ReverbP::Mix], 0.0f, 100.0f) * 0.01f;

        if (first)
        {
            scale.reset ((float) targetScale);
            preDelay.reset (targetPre);
            mix.reset (targetMix);
            first = false;
        }
        scale.setTarget ((float) targetScale);
        preDelay.setTarget (targetPre);
        mix.setTarget (targetMix);

        const double dampHz = dampingToHz (v[ReverbP::Damping]);
        for (auto& d : damp)
            d.setCutoff (dampHz, fs);

        // per-line feedback gains for the block (from the scale at the block start)
        std::array<float, kLines> g {};
        std::array<double, kLines> baseLen {};
        {
            const double s = scale.current;
            for (int i = 0; i < kLines; ++i)
            {
                baseLen[(size_t) i] = kLineMs[i] * 0.001 * fs;
                const double lenSec = kLineMs[i] * 0.001 * s;
                g[(size_t) i] = (float) std::pow (10.0, -3.0 * lenSec / t60);
            }
        }

        const double modDepth = kModMs * 0.001 * fs;
        const float inGain = 0.5f, outGain = 0.6f / std::sqrt ((float) kLines);
        constexpr float diffG = 0.62f;

        for (int s = 0; s < n; ++s)
        {
            const double sc = scale.next();
            const float pd = preDelay.next();
            const float m = mix.next();
            const float dryL = l[s], dryR = r[s];

            preL.push (dryL);
            preR.push (dryR);
            float xl = pd < 1.0f ? dryL : preL.read (pd);
            float xr = pd < 1.0f ? dryR : preR.read (pd);

            for (int i = 0; i < kDiffusers; ++i)
            {
                xl = diffL[(size_t) i].process (xl, kDiffMsL[i] * 0.001 * fs * sc, diffG);
                xr = diffR[(size_t) i].process (xr, kDiffMsR[i] * 0.001 * fs * sc, diffG);
            }

            // read every line (modulated), damp it and scale it by its decay gain
            std::array<float, kLines> o {}, fbv {};
            float sum = 0.0f;
            for (int i = 0; i < kLines; ++i)
            {
                // rotate the LFO phasor (a cheap sine)
                const float c = lfoCos[(size_t) i], sn = lfoSin[(size_t) i];
                lfoCos[(size_t) i] = c * lfoRotC[(size_t) i] - sn * lfoRotS[(size_t) i];
                lfoSin[(size_t) i] = c * lfoRotS[(size_t) i] + sn * lfoRotC[(size_t) i];

                const double d = baseLen[(size_t) i] * sc + modDepth * (1.0 + sn);
                o[(size_t) i] = lines[(size_t) i].read (d);
                fbv[(size_t) i] = damp[(size_t) i].process (o[(size_t) i]) * g[(size_t) i];
                sum += fbv[(size_t) i];
            }

            // Householder feedback matrix (lossless): f_i = d_i - (2/N) * sum(d)
            const float h = sum * (2.0f / (float) kLines);
            for (int i = 0; i < kLines; ++i)
            {
                const float in = ((i & 1) == 0 ? xl : xr) * inGain;
                lines[(size_t) i].push (fbv[(size_t) i] - h + in);
            }

            float wl = 0.0f, wr = 0.0f;
            for (int i = 0; i < kLines; ++i)
            {
                wl += kOutL[i] * o[(size_t) i];
                wr += kOutR[i] * o[(size_t) i];
            }
            wl = dcL.process (wl * outGain);
            wr = dcR.process (wr * outGain);

            l[s] = dryL + m * (wl - dryL);
            r[s] = dryR + m * (wr - dryR);
        }

        // keep the LFO phasors on the unit circle (rounding drifts them slowly)
        for (int i = 0; i < kLines; ++i)
        {
            const float mag = std::sqrt (lfoCos[(size_t) i] * lfoCos[(size_t) i] + lfoSin[(size_t) i] * lfoSin[(size_t) i]);
            if (mag > 0.0f) { lfoCos[(size_t) i] /= mag; lfoSin[(size_t) i] /= mag; }
        }
    }

    //==============================================================================
    // Delay
    //==============================================================================
    double DelayModule::delayMs (const float* v, double bpm) noexcept
    {
        const int sync = (int) std::lround (v[DelayP::Sync]);
        if (sync <= 0)
            return std::clamp ((double) v[DelayP::Time], 1.0, 2000.0);
        return std::min (3900.0, syncDivisionBeats (sync - 1) * 60000.0 / std::max (20.0, bpm));
    }

    void DelayModule::prepare (double sampleRate, int)
    {
        fs = sampleRate;
        lineL.setMaxSamples ((int) (4.0 * fs) + 8);
        lineR.setMaxSamples ((int) (4.0 * fs) + 8);
        hpL.setup (fs); hpR.setup (fs);
        time.setTime (120.0, fs);
        mix.setTime (20.0, fs);
        feedback.setTime (20.0, fs);
        reset();
    }

    void DelayModule::reset()
    {
        lineL.reset(); lineR.reset();
        lpL.reset(); lpR.reset(); hpL.reset(); hpR.reset();
        first = true;
    }

    void DelayModule::process (float* l, float* r, int n, const float* v, const ProcessContext& ctx)
    {
        const float targetTime = (float) (delayMs (v, ctx.bpm) * 0.001 * fs);
        const float targetMix = std::clamp (v[DelayP::Mix], 0.0f, 100.0f) * 0.01f;
        const float targetFb = std::clamp (v[DelayP::Feedback], 0.0f, 95.0f) * 0.01f;
        if (first)
        {
            time.reset (targetTime); mix.reset (targetMix); feedback.reset (targetFb);
            first = false;
        }
        time.setTarget (targetTime); mix.setTarget (targetMix); feedback.setTarget (targetFb);

        const double dampHz = dampingToHz (v[DelayP::Damping]);
        lpL.setCutoff (dampHz, fs);
        lpR.setCutoff (dampHz, fs);

        for (int s = 0; s < n; ++s)
        {
            const double d = time.next();
            const float m = mix.next(), fb = feedback.next();
            const float tl = lineL.read (d), tr = lineR.read (d);
            lineL.push (l[s] + fb * hpL.process (lpL.process (tl)));
            lineR.push (r[s] + fb * hpR.process (lpR.process (tr)));
            l[s] += m * (tl - l[s]);
            r[s] += m * (tr - r[s]);
        }
    }

    //==============================================================================
    // Distortion
    //==============================================================================
    float DistortionModule::shape (DistortionMode mode, float x) noexcept
    {
        switch (mode)
        {
            case DistortionMode::Hard: return std::clamp (x, -1.0f, 1.0f);
            case DistortionMode::Tube: return std::tanh (x + 0.25f) - 0.24491866f;   // tanh(0.25): even harmonics
            case DistortionMode::Fold: return std::sin (x * (float) (kPi * 0.5));
            case DistortionMode::Crush:
            case DistortionMode::Soft:
            default:                   return std::tanh (x);
        }
    }

    void DistortionModule::prepare (double sampleRate, int)
    {
        fs = sampleRate;
        dcL.setup (fs); dcR.setup (fs);
        pre.setTime (20.0, fs);
        mix.setTime (20.0, fs);
        out.setTime (20.0, fs);
        reset();
    }

    void DistortionModule::reset()
    {
        for (auto& t : tone) t.reset();
        dcL.reset(); dcR.reset();
        holdL = holdR = holdCount = 0.0f;
        first = true;
    }

    void DistortionModule::process (float* l, float* r, int n, const float* v, const ProcessContext&)
    {
        const float drive = std::clamp (v[DistortionP::Drive], 0.0f, 100.0f) * 0.01f;
        const auto mode = (DistortionMode) std::clamp ((int) std::lround (v[DistortionP::Mode]), 0, 4);
        const float targetPre = std::pow (10.0f, drive * 36.0f / 20.0f);   // 0 .. +36 dB
        const float targetMix = std::clamp (v[DistortionP::Mix], 0.0f, 100.0f) * 0.01f;
        const float targetOut = dbToGain (v[DistortionP::Output], -100.0f);
        if (first)
        {
            pre.reset (targetPre); mix.reset (targetMix); out.reset (targetOut);
            first = false;
        }
        pre.setTarget (targetPre); mix.setTarget (targetMix); out.setTarget (targetOut);

        const double toneHz = 500.0 * std::pow (40.0, std::clamp (v[DistortionP::Tone], 0.0f, 100.0f) / 100.0);
        for (auto& t : tone)
            t.setCutoff (toneHz, fs);

        // bitcrush: bit depth 16 -> 3 and sample-rate reduction 1x -> 16x with Drive
        const float bits = 16.0f - drive * 13.0f;
        const float steps = std::pow (2.0f, bits - 1.0f);
        const float holdLen = 1.0f + drive * 15.0f;

        for (int s = 0; s < n; ++s)
        {
            const float g = pre.next(), m = mix.next(), o = out.next();
            float wl, wr;
            if (mode == DistortionMode::Crush)
            {
                holdCount -= 1.0f;
                if (holdCount <= 0.0f)
                {
                    holdCount += holdLen;
                    holdL = std::round (std::clamp (l[s], -1.0f, 1.0f) * steps) / steps;
                    holdR = std::round (std::clamp (r[s], -1.0f, 1.0f) * steps) / steps;
                }
                wl = holdL; wr = holdR;
            }
            else
            {
                wl = shape (mode, l[s] * g);
                wr = shape (mode, r[s] * g);
                if (mode == DistortionMode::Tube)
                {
                    wl = dcL.process (wl);
                    wr = dcR.process (wr);
                }
            }
            wl = tone[1].process (tone[0].process (wl));
            wr = tone[3].process (tone[2].process (wr));
            l[s] = (l[s] + m * (wl - l[s])) * o;
            r[s] = (r[s] + m * (wr - r[s])) * o;
        }
    }

    //==============================================================================
    // Filter
    //==============================================================================
    void FilterModule::prepare (double sampleRate, int)
    {
        fs = sampleRate;
        reset();
    }

    void FilterModule::reset()
    {
        for (auto& ch : bq)
            for (auto& b : ch)
                b.reset();
        first = true;
    }

    void FilterModule::updateCoefficients()
    {
        const double* q = butterworthQs (2);
        const auto h0 = BiquadCoeffs::highPass (hp, q[0], fs), h1 = BiquadCoeffs::highPass (hp, q[1], fs);
        const auto l0 = BiquadCoeffs::lowPass (lp, q[0], fs),  l1 = BiquadCoeffs::lowPass (lp, q[1], fs);
        const auto pk = BiquadCoeffs::peak (bf, bqv, bg, fs);
        for (auto& ch : bq)
        {
            ch[0].c = h0; ch[1].c = h1; ch[2].c = l0; ch[3].c = l1; ch[4].c = pk;
        }
    }

    void FilterModule::process (float* l, float* r, int n, const float* v, const ProcessContext&)
    {
        const double thp = std::clamp ((double) v[FilterP::HighPass], 20.0, 2000.0);
        const double tlp = std::clamp ((double) v[FilterP::LowPass], 40.0, 20000.0);
        const double tbf = std::clamp ((double) v[FilterP::BellFreq], 30.0, 5000.0);
        const double tbg = std::clamp ((double) v[FilterP::BellGain], -24.0, 24.0);
        const double tbq = std::clamp ((double) v[FilterP::BellQ] / 10.0, 0.1, 10.0);

        // glide the corner frequencies (per block, in the log domain) so moves never click
        const double k = first ? 1.0 : 1.0 - std::exp (-(double) n / (0.03 * fs));
        hp  = std::exp (std::log (hp) + (std::log (thp) - std::log (hp)) * k);
        lp  = std::exp (std::log (lp) + (std::log (tlp) - std::log (lp)) * k);
        bf  = std::exp (std::log (bf) + (std::log (tbf) - std::log (bf)) * k);
        bg += (tbg - bg) * k;
        bqv += (tbq - bqv) * k;
        first = false;
        updateCoefficients();

        const bool doHp = hp > 20.5, doLp = lp < 19900.0, doBell = std::abs (bg) > 0.01;
        for (int s = 0; s < n; ++s)
        {
            float xl = l[s], xr = r[s];
            if (doHp)   { xl = bq[0][1].process (bq[0][0].process (xl)); xr = bq[1][1].process (bq[1][0].process (xr)); }
            if (doLp)   { xl = bq[0][3].process (bq[0][2].process (xl)); xr = bq[1][3].process (bq[1][2].process (xr)); }
            if (doBell) { xl = bq[0][4].process (xl);                   xr = bq[1][4].process (xr); }
            l[s] = xl; r[s] = xr;
        }
    }

    //==============================================================================
    // Gain
    //==============================================================================
    void GainModule::prepare (double sampleRate, int)
    {
        gain.setTime (20.0, sampleRate);
        width.setTime (20.0, sampleRate);
        first = true;
    }

    void GainModule::process (float* l, float* r, int n, const float* v, const ProcessContext&)
    {
        const float tg = dbToGain (v[GainP::Level]);
        const float tw = std::clamp (v[GainP::Width], 0.0f, 200.0f) * 0.01f;
        if (first) { gain.reset (tg); width.reset (tw); first = false; }
        gain.setTarget (tg); width.setTarget (tw);

        for (int s = 0; s < n; ++s)
        {
            const float g = gain.next(), w = width.next();
            const float mid = (l[s] + r[s]) * 0.5f, side = (l[s] - r[s]) * 0.5f * w;
            l[s] = (mid + side) * g;
            r[s] = (mid - side) * g;
        }
    }
}
