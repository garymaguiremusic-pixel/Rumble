#include "RumbleEngine.h"

namespace rumble
{
    RumbleEngine::RumbleEngine()
    {
        prepare (48000.0, 512);
    }

    void RumbleEngine::prepare (double sampleRate, int maxBlock)
    {
        fs = sampleRate;
        maxBlockSize = std::max (1, maxBlock);

        for (auto* b : { &punchL, &punchR, &chainL, &chainR, &fadeL, &fadeR, &rumL, &rumR })
            b->assign ((size_t) kSubBlock, 0.0f);
        for (auto& b : bandBuf)
            b.assign ((size_t) kSubBlock, 0.0f);

        punch.prepare (fs);
        processing.prepare (fs);
        splitter.prepare (fs, kSubBlock);
        for (auto& e : env) e.prepare (fs);
        punchDelayL.setMaxSamples (splitter.linearPhaseLatency() + 8);
        punchDelayR.setMaxSamples (splitter.linearPhaseLatency() + 8);

        for (auto* s : { &punchGain, &rumbleGain, &phaseCos, &phaseSin, &blendOn, &clipWet, &clipDrive, &ceiling, &outGain, &powerGain, &bandMix })
            s->setTime (20.0, fs);
        for (auto& s : slots)
            s.gain.setTime (20.0, fs);
        switchStep = (float) (1.0 / (0.005 * fs));

        const double fastA = std::exp (-1.0 / (0.0005 * fs)), fastR = std::exp (-1.0 / (0.010 * fs)), slowR = std::exp (-1.0 / (0.150 * fs));
        detFastA = (float) fastA; detFastR = (float) fastR; detSlowR = (float) slowR;

        const int capLen = (int) (1.5 * fs);
        capL.assign ((size_t) capLen, 0.0f);
        capR.assign ((size_t) capLen, 0.0f);
        readyL.assign ((size_t) capLen, 0.0f);
        readyR.assign ((size_t) capLen, 0.0f);

        reset();
    }

    void RumbleEngine::reset()
    {
        punch.reset();
        processing.reset();
        splitter.reset();
        for (auto& e : env) e.reset();
        for (auto& h : hilPunch) h.reset();
        for (auto& h : hilRumble) h.reset();
        for (auto& o : os) o.reset();
        punchDelayL.reset();
        punchDelayR.reset();
        for (auto& s : slots)
        {
            if (s.active) s.active->reset();
            s.fading = nullptr;
            s.fade = 1.0f;
            s.gain.reset (0.0f);
        }
        numHits = 0;
        numPendingEnv = 0;
        clock = 0;
        cfgBand = params.blend.bandMode;
        cfgLinear = params.blend.linearPhase;
        splitter.setLinearPhase (cfgLinear);
        switchGain = 1.0f;

        punchGain.reset (1.0f); rumbleGain.reset (1.0f); phaseCos.reset (1.0f); phaseSin.reset (0.0f);
        blendOn.reset (params.blend.on ? 1.0f : 0.0f);
        clipWet.reset (0.0f); clipDrive.reset (1.0f); ceiling.reset (1.0f); outGain.reset (1.0f); powerGain.reset (1.0f); bandMix.reset (0.0f);
        detFast = detSlow = 0.0f;
        holdOff = 0;
        primed = false;
        capPos = -1;
    }

    //==============================================================================
    ChainDsp* RumbleEngine::postChain (int slot, const ChainSpec& spec)
    {
        return chainHand[(size_t) slot].post (std::make_unique<ChainDsp> (spec, fs, kSubBlock));
    }

    SampleData* RumbleEngine::postSample (std::unique_ptr<SampleData> s)
    {
        return sampleHand.post (std::move (s));
    }

    void RumbleEngine::collectGarbage()
    {
        for (auto& h : chainHand) h.collectGarbage();
        sampleHand.collectGarbage();
    }

    void RumbleEngine::setChainDirect (int slot, std::unique_ptr<ChainDsp> chain)
    {
        directMode = true;
        auto& s = slots[(size_t) slot];
        s.ownedActive = std::move (chain);
        s.active = s.ownedActive.get();
        s.fading = nullptr;
        s.fade = 1.0f;
    }

    void RumbleEngine::setSampleDirect (const SampleData* s)
    {
        directMode = true;
        directSample = s;
    }

    int RumbleEngine::latencyFor (const BlendParams& b, double sampleRate)
    {
        return Oversampler4x::kLatency + (b.bandMode && b.linearPhase ? BandSplitter::linearLatencyFor (sampleRate) : 0);
    }

    int RumbleEngine::getLatency() const noexcept
    {
        return latencyFor (params.blend, fs);
    }

    void RumbleEngine::addHit (int offset, float velocity) noexcept
    {
        if (numHits < (int) hits.size())
            hits[(size_t) numHits++] = { std::max (0, offset), velocity };
    }

    //==============================================================================
    bool RumbleEngine::fetchCapturedKick (SampleData& dest)
    {
        int expected = 0;
        if (! captureState.compare_exchange_strong (expected, 2))
            return false;
        bool got = false;
        if (captureReady.load())
        {
            dest.left.assign (readyL.begin(), readyL.begin() + capLength);
            dest.right.assign (readyR.begin(), readyR.begin() + capLength);
            dest.sampleRate = fs;
            dest.name = "Captured kick";
            captureReady.store (false);
            got = true;
        }
        captureState.store (0);
        return got;
    }

    bool RumbleEngine::detectTransient (float x) noexcept
    {
        detFast = x > detFast ? x + detFastA * (detFast - x) : x + detFastR * (detFast - x);
        detSlow = detFast > detSlow ? detSlow + 0.002f * (detFast - detSlow) : detFast + detSlowR * (detSlow - detFast);
        if (holdOff > 0)
        {
            --holdOff;
            return false;
        }
        if (detFast > 0.02f && detFast > detSlow * 3.0f + 0.005f)
        {
            holdOff = (int) (0.08 * fs);
            return true;
        }
        return false;
    }

    void RumbleEngine::startHit (float velocity, bool fromSidechain) noexcept
    {
        hitCounter.fetch_add (1, std::memory_order_relaxed);
        if (! fromSidechain)
            punch.trigger (velocity, params.punch);

        const int lat = (cfgBand && cfgLinear) ? splitter.linearPhaseLatency() : 0;
        if (numPendingEnv < (int) pendingEnv.size())
            pendingEnv[(size_t) numPendingEnv++] = clock + lat;
    }

    //==============================================================================
    void RumbleEngine::process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
    {
        // pick up new chains / samples
        if (! directMode)
        {
            for (int i = 0; i < kNumChains; ++i)
            {
                auto& s = slots[(size_t) i];
                if (auto* fresh = chainHand[(size_t) i].adopt (s.active, s.fading))
                {
                    s.fading = s.active;
                    s.active = fresh;
                    s.fade = s.fading != nullptr ? 0.0f : 1.0f;
                }
            }
            if (auto* fresh = sampleHand.adopt (const_cast<SampleData*> (sample), nullptr))
                sample = fresh;
        }
        else
        {
            sample = directSample;
        }

        // hits in time order
        std::sort (hits.begin(), hits.begin() + numHits, [] (const Hit& a, const Hit& b) { return a.offset < b.offset; });
        const bool sidechain = params.punch.source == PunchSource::Sidechain;

        int pos = 0, h = 0;
        while (pos < n)
        {
            while (h < numHits && hits[(size_t) h].offset <= pos)
            {
                if (! sidechain)
                    startHit (hits[(size_t) h].velocity, false);
                ++h;
            }
            int end = std::min (n, pos + kSubBlock);
            if (h < numHits)
                end = std::min (end, std::max (pos + 1, hits[(size_t) h].offset));
            renderSegment (inL != nullptr ? inL + pos : nullptr, inR != nullptr ? inR + pos : nullptr, outL + pos, outR + pos, end - pos);
            pos = end;
        }
        numHits = 0;

        if (! directMode)
        {
            for (int i = 0; i < kNumChains; ++i)
                chainHand[(size_t) i].publish (slots[(size_t) i].active, slots[(size_t) i].fading);
            sampleHand.publish (const_cast<SampleData*> (sample), nullptr);
        }
    }

    void RumbleEngine::renderSegment (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
    {
        const auto& p = params;
        const bool sidechain = p.punch.source == PunchSource::Sidechain;

        // ---- 1. punch -----------------------------------------------------------
        std::fill (punchL.begin(), punchL.begin() + n, 0.0f);
        std::fill (punchR.begin(), punchR.begin() + n, 0.0f);
        if (sidechain)
        {
            const float lvl = dbToGain (p.punch.levelDb, -100.0f);
            for (int s = 0; s < n; ++s)
            {
                const float l = inL != nullptr ? inL[s] : 0.0f;
                const float r = inR != nullptr ? inR[s] : l;
                punchL[(size_t) s] = l * lvl;
                punchR[(size_t) s] = r * lvl;

                if (detectTransient (std::max (std::abs (l), std::abs (r))))
                {
                    // the previous capture ends at the next hit
                    if (capPos > (int) (0.15 * fs))
                    {
                        int expected = 0;
                        if (captureState.compare_exchange_strong (expected, 1))
                        {
                            std::copy (capL.begin(), capL.begin() + capPos, readyL.begin());
                            std::copy (capR.begin(), capR.begin() + capPos, readyR.begin());
                            capLength = capPos;
                            captureReady.store (true);
                            captureState.store (0);
                        }
                    }
                    capPos = 0;
                    const auto saved = clock;
                    clock += s;
                    startHit (1.0f, true);
                    clock = saved;
                }
                if (capPos >= 0 && capPos < (int) capL.size())
                {
                    capL[(size_t) capPos] = l;
                    capR[(size_t) capPos] = r;
                    ++capPos;
                }
            }
        }
        else
        {
            punch.process (punchL.data(), punchR.data(), n, p.punch, sample);
        }

        // ---- 2. rumble chains -----------------------------------------------------
        std::fill (rumL.begin(), rumL.begin() + n, 0.0f);
        std::fill (rumR.begin(), rumR.begin() + n, 0.0f);
        bool anySolo = false;
        for (auto& c : p.chains) anySolo = anySolo || c.solo;

        for (int i = 0; i < kNumChains; ++i)
        {
            auto& slot = slots[(size_t) i];
            const auto& cc = p.chains[(size_t) i];
            const bool monitorOk = p.monitor == Monitor::Full || p.monitor == Monitor::Rumble || p.monitor == Monitor::Punch
                                || (int) p.monitor - (int) Monitor::Rumble1 == i;
            const bool audible = p.chainsOn && cc.on && (! anySolo || cc.solo) && monitorOk;
            slot.gain.setTarget (audible ? dbToGain (cc.volumeDb) : 0.0f);
            if (! primed)
                slot.gain.reset (slot.gain.target);

            if (slot.active == nullptr)
                continue;

            ProcessContext ctx;
            ctx.bpm = tempo;
            ctx.macros = cc.macros;

            std::copy (punchL.begin(), punchL.begin() + n, chainL.begin());
            std::copy (punchR.begin(), punchR.begin() + n, chainR.begin());
            slot.active->process (chainL.data(), chainR.data(), n, ctx);

            if (slot.fading != nullptr)
            {
                std::copy (punchL.begin(), punchL.begin() + n, fadeL.begin());
                std::copy (punchR.begin(), punchR.begin() + n, fadeR.begin());
                slot.fading->process (fadeL.data(), fadeR.data(), n, ctx);
                const float step = (float) (1.0 / (0.03 * fs));
                for (int s = 0; s < n; ++s)
                {
                    slot.fade = std::min (1.0f, slot.fade + step);
                    chainL[(size_t) s] = fadeL[(size_t) s] + slot.fade * (chainL[(size_t) s] - fadeL[(size_t) s]);
                    chainR[(size_t) s] = fadeR[(size_t) s] + slot.fade * (chainR[(size_t) s] - fadeR[(size_t) s]);
                }
                if (slot.fade >= 1.0f)
                    slot.fading = nullptr;
            }

            for (int s = 0; s < n; ++s)
            {
                const float g = slot.gain.next();
                rumL[(size_t) s] += chainL[(size_t) s] * g;
                rumR[(size_t) s] += chainR[(size_t) s] * g;
            }
        }

        // ---- 3. processing ------------------------------------------------------------
        processing.process (rumL.data(), rumR.data(), n, p.processing);

        // ---- 4. blend -------------------------------------------------------------------
        const auto& b = p.blend;
        const bool wantSwitch = b.bandMode != cfgBand || (b.bandMode && b.linearPhase != cfgLinear);

        const int lat = (cfgBand && cfgLinear) ? splitter.linearPhaseLatency() : 0;
        float* lowOut[2]  = { bandBuf[0].data(), bandBuf[1].data() };
        float* midOut[2]  = { bandBuf[2].data(), bandBuf[3].data() };
        float* highOut[2] = { bandBuf[4].data(), bandBuf[5].data() };
        if (cfgBand)
            splitter.process (rumL.data(), rumR.data(), n, b.xoverLow, b.xoverHigh, lowOut, midOut, highOut);

        const bool punchAudible = p.monitor == Monitor::Full || p.monitor == Monitor::Punch;
        const bool rumbleAudible = p.monitor != Monitor::Punch;
        const float mix = std::clamp (b.mix, 0.0f, 100.0f) * 0.01f;
        punchGain.setTarget (punchAudible ? (b.on ? dbToGain (b.punchDb) * std::min (1.0f, 2.0f * (1.0f - mix)) : 1.0f) : 0.0f);
        rumbleGain.setTarget (rumbleAudible ? (b.on ? dbToGain (b.rumbleDb) * std::min (1.0f, 2.0f * mix) : 1.0f) : 0.0f);
        const double phase = b.on ? b.phaseDeg * kPi / 180.0 : 0.0;
        phaseCos.setTarget ((float) std::cos (phase));
        phaseSin.setTarget ((float) std::sin (phase));
        blendOn.setTarget (b.on ? 1.0f : 0.0f);
        clipWet.setTarget (b.on && b.clipOn && p.power ? 1.0f : 0.0f);
        clipDrive.setTarget (dbToGain (b.clipGainDb, -100.0f));
        ceiling.setTarget (dbToGain (b.ceilingDb, -100.0f));
        outGain.setTarget (dbToGain (p.outputDb, -100.0f));
        powerGain.setTarget (p.power ? 1.0f : 0.0f);
        if (! primed)
        {
            for (auto* sm : { &punchGain, &rumbleGain, &phaseCos, &phaseSin, &blendOn, &clipWet, &clipDrive, &ceiling, &outGain, &powerGain })
                sm->reset (sm->target);
            primed = true;
        }

        for (int s = 0; s < n; ++s)
        {
            const std::int64_t t = clock + s;
            for (int k = 0; k < numPendingEnv;)
            {
                if (pendingEnv[(size_t) k] <= t)
                {
                    for (auto& e : env) e.trigger();
                    pendingEnv[(size_t) k] = pendingEnv[(size_t) --numPendingEnv];
                }
                else
                    ++k;
            }

            float g[kNumEnvelopes];
            for (int e = 0; e < kNumEnvelopes; ++e)
                g[e] = env[(size_t) e].next (b.env[(size_t) e]);

            const float bo = blendOn.next();
            float rl, rr;
            if (cfgBand)
            {
                const float g1 = 1.0f + bo * (g[1] - 1.0f), g2 = 1.0f + bo * (g[2] - 1.0f), g3 = 1.0f + bo * (g[3] - 1.0f);
                rl = lowOut[0][s] * g1 + midOut[0][s] * g2 + highOut[0][s] * g3;
                rr = lowOut[1][s] * g1 + midOut[1][s] * g2 + highOut[1][s] * g3;
            }
            else
            {
                const float g0 = 1.0f + bo * (g[0] - 1.0f);
                rl = rumL[(size_t) s] * g0;
                rr = rumR[(size_t) s] * g0;
            }

            float pl = punchL[(size_t) s], pr = punchR[(size_t) s];
            if (lat > 0)
            {
                const float dl = punchDelayL.readInt (lat), dr = punchDelayR.readInt (lat);
                punchDelayL.push (pl);
                punchDelayR.push (pr);
                pl = dl; pr = dr;
            }

            // phase rotation of the rumble against the punch (both through the same reference path)
            const float pc = phaseCos.next(), ps = phaseSin.next();
            float aL, bL, aR, bR;
            hilRumble[0].process (rl, aL, bL);
            hilRumble[1].process (rr, aR, bR);
            pl = hilPunch[0].processA (pl);
            pr = hilPunch[1].processA (pr);

            const float pg = punchGain.next(), rg = rumbleGain.next() * powerGain.next();
            float sumL = pl * pg + (aL * pc + bL * ps) * rg;
            float sumR = pr * pg + (aR * pc + bR * ps) * rg;

            // band mode / linear phase switches happen at a silent moment (5 ms fade)
            if (wantSwitch)
                switchGain = std::max (0.0f, switchGain - switchStep);
            else
                switchGain = std::min (1.0f, switchGain + switchStep);
            sumL *= switchGain;
            sumR *= switchGain;

            // clipper, 4x oversampled
            const float cw = clipWet.next(), cd = clipDrive.next(), ce = ceiling.next();
            float up[4];
            float* io[2] = { &sumL, &sumR };
            for (int c = 0; c < 2; ++c)
            {
                os[(size_t) c].upsample (*io[c], up);
                if (cw > 0.0f)
                    for (float& u : up)
                        u += cw * (clipSample (b.clipMode, u * cd, ce, clipCurve) - u);
                *io[c] = os[(size_t) c].downsample (up);
            }

            const float og = outGain.next();
            outL[s] = sumL * og;
            outR[s] = sumR * og;
        }
        clock += n;

        if (wantSwitch && switchGain <= 0.0f)
        {
            cfgBand = b.bandMode;
            cfgLinear = b.linearPhase;
            splitter.setLinearPhase (cfgLinear);
            splitter.reset();
            punchDelayL.reset();
            punchDelayR.reset();
            numPendingEnv = 0;
        }
    }
}
