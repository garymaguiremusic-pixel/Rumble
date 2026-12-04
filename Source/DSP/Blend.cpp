#include "Blend.h"

namespace rumble
{
    //==============================================================================
    float envCurve (float x, float curve) noexcept
    {
        x = std::clamp (x, 0.0f, 1.0f);
        return std::pow (x, std::exp (std::clamp (curve, -100.0f, 100.0f) * 0.016f));
    }

    float envelopeGainAt (const EnvParams& p, double ms, float startGain) noexcept
    {
        const float floorGain = 1.0f - std::clamp (p.depth, 0.0f, 100.0f) * 0.01f;
        const double a = std::max (0.5f, p.attackMs), h = std::max (0.0f, p.holdMs), r = std::max (0.5f, p.releaseMs);
        if (ms < 0.0) return startGain;
        if (ms < a)   return startGain + (floorGain - startGain) * (float) (ms / a);
        if (ms < a + h) return floorGain;
        if (ms < a + h + r) return floorGain + (1.0f - floorGain) * envCurve ((float) ((ms - a - h) / r), p.curve);
        return 1.0f;
    }

    //==============================================================================
    // PartitionedConvolver
    //==============================================================================
    void PartitionedConvolver::prepare (int maxIrLength)
    {
        fft = std::make_unique<juce::dsp::FFT> (9);   // 512 = 2 * kBlock
        const int fftSize = 2 * kBlock;
        numPartitions = std::max (1, (maxIrLength + kBlock - 1) / kBlock);
        irSpectra.assign ((size_t) numPartitions, std::vector<float> ((size_t) fftSize * 2, 0.0f));
        inSpectra.assign ((size_t) numPartitions, std::vector<float> ((size_t) fftSize * 2, 0.0f));
        inputWindow.assign ((size_t) fftSize, 0.0f);
        work.assign ((size_t) fftSize * 2, 0.0f);
        acc.assign ((size_t) fftSize * 2, 0.0f);
        outBlock.assign ((size_t) kBlock, 0.0f);
        reset();
    }

    void PartitionedConvolver::reset() noexcept
    {
        for (auto& s : inSpectra) std::fill (s.begin(), s.end(), 0.0f);
        std::fill (inputWindow.begin(), inputWindow.end(), 0.0f);
        std::fill (outBlock.begin(), outBlock.end(), 0.0f);
        inPos = outPos = fdlPos = 0;
    }

    void PartitionedConvolver::setImpulse (const float* ir, int length) noexcept
    {
        const int fftSize = 2 * kBlock;
        for (int p = 0; p < numPartitions; ++p)
        {
            auto& spec = irSpectra[(size_t) p];
            std::fill (spec.begin(), spec.end(), 0.0f);
            for (int i = 0; i < kBlock; ++i)
            {
                const int k = p * kBlock + i;
                if (k < length) spec[(size_t) i] = ir[k];
            }
            fft->performRealOnlyForwardTransform (spec.data());
        }
        juce::ignoreUnused (fftSize);
    }

    void PartitionedConvolver::processBlock() noexcept
    {
        const int fftSize = 2 * kBlock;
        fdlPos = (fdlPos + 1) % numPartitions;
        auto& spec = inSpectra[(size_t) fdlPos];
        std::fill (spec.begin(), spec.end(), 0.0f);
        std::copy (inputWindow.begin(), inputWindow.end(), spec.begin());
        fft->performRealOnlyForwardTransform (spec.data());

        std::fill (acc.begin(), acc.end(), 0.0f);
        for (int p = 0; p < numPartitions; ++p)
        {
            const auto& x = inSpectra[(size_t) ((fdlPos - p + numPartitions) % numPartitions)];
            const auto& h = irSpectra[(size_t) p];
            for (int k = 0; k < fftSize; ++k)
            {
                const float xr = x[(size_t) (2 * k)], xi = x[(size_t) (2 * k + 1)];
                const float hr = h[(size_t) (2 * k)], hi = h[(size_t) (2 * k + 1)];
                acc[(size_t) (2 * k)]     += xr * hr - xi * hi;
                acc[(size_t) (2 * k + 1)] += xr * hi + xi * hr;
            }
        }
        std::copy (acc.begin(), acc.end(), work.begin());
        fft->performRealOnlyInverseTransform (work.data());
        for (int i = 0; i < kBlock; ++i)
            outBlock[(size_t) i] = work[(size_t) (kBlock + i)];

        // slide the input window: the current block becomes the previous one
        std::copy (inputWindow.begin() + kBlock, inputWindow.end(), inputWindow.begin());
    }

    float PartitionedConvolver::processSample (float x) noexcept
    {
        const float y = outBlock[(size_t) inPos];
        inputWindow[(size_t) (kBlock + inPos)] = x;
        if (++inPos >= kBlock)
        {
            processBlock();
            inPos = 0;
        }
        return y;
    }

    //==============================================================================
    // BandSplitter
    //==============================================================================
    void BandSplitter::designLowPass (std::vector<float>& h, double cutoff, double sampleRate)
    {
        const int n = (int) h.size();
        const int m = (n - 1) / 2;
        const double fc = std::clamp (cutoff, 10.0, sampleRate * 0.45) / sampleRate;
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double k = i - m;
            const double sinc = k == 0 ? 2.0 * fc : std::sin (kTwoPi * fc * k) / (kPi * k);
            const double w = 0.42 - 0.5 * std::cos (kTwoPi * i / (n - 1)) + 0.08 * std::cos (2.0 * kTwoPi * i / (n - 1));   // Blackman
            h[(size_t) i] = (float) (sinc * w);
            sum += sinc * w;
        }
        for (auto& v : h)
            v = (float) (v / sum);   // unity at DC
    }

    int BandSplitter::firLengthFor (double sampleRate) noexcept
    {
        // about 85 ms of FIR (odd length): sharp enough for crossovers down to ~60 Hz
        const int n = (int) std::lround (4095.0 * sampleRate / 48000.0);
        return std::max (1023, (n & 1) == 0 ? n + 1 : n);
    }

    void BandSplitter::prepare (double sampleRate, int)
    {
        fs = sampleRate;
        firLength = firLengthFor (fs);
        linearLatency = linearLatencyFor (fs);
        irLow.assign ((size_t) firLength, 0.0f);
        irHigh.assign ((size_t) firLength, 0.0f);
        for (auto& c : convLow)  c.prepare (firLength);
        for (auto& c : convHigh) c.prepare (firLength);
        for (auto& d : dryDelay) d.setMaxSamples (linearLatency + 4);
        firLow = firHigh = 0.0;
        curLow = curHigh = 0.0;
        reset();
    }

    void BandSplitter::reset() noexcept
    {
        for (auto& s : splitLow) s.reset();
        for (auto& s : splitHigh) s.reset();
        for (auto& ch : lowAllPass) for (auto& b : ch) b.reset();
        for (auto& c : convLow) c.reset();
        for (auto& c : convHigh) c.reset();
        for (auto& d : dryDelay) d.reset();
    }

    void BandSplitter::process (const float* l, const float* r, int n, float lowHz, float highHz,
                                float* const* lowOut, float* const* midOut, float* const* highOut) noexcept
    {
        const double lo = std::clamp ((double) lowHz, 20.0, fs * 0.2);
        const double hi = std::clamp ((double) highHz, lo * 1.25, fs * 0.45);
        const float* in[2] = { l, r };

        if (! linearPhase)
        {
            if (lo != curLow || hi != curHigh)
            {
                curLow = lo; curHigh = hi;
                for (auto& s : splitLow) s.setup (lo, fs);
                for (auto& s : splitHigh) s.setup (hi, fs);
                const auto ap = BiquadCoeffs::allPass (hi, 0.70710678, fs);
                for (auto& ch : lowAllPass) ch[0].c = ap;
            }
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < n; ++s)
                {
                    float low, rest, mid, high;
                    splitLow[(size_t) c].process (in[c][s], low, rest);
                    splitHigh[(size_t) c].process (rest, mid, high);
                    lowOut[c][s] = lowAllPass[(size_t) c][0].process (low);
                    midOut[c][s] = mid;
                    highOut[c][s] = high;
                }
            return;
        }

        // linear phase: low = x*hLow, mid = x*hHigh - x*hLow, high = delayed x - x*hHigh
        if (std::abs (lo - firLow) > 0.25 || std::abs (hi - firHigh) > 0.25)
        {
            firLow = lo; firHigh = hi;
            designLowPass (irLow, lo, fs);
            designLowPass (irHigh, hi, fs);
            for (auto& cv : convLow)  cv.setImpulse (irLow.data(), firLength);
            for (auto& cv : convHigh) cv.setImpulse (irHigh.data(), firLength);
        }
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < n; ++s)
            {
                const float x = in[c][s];
                const float yl = convLow[(size_t) c].processSample (x);
                const float yh = convHigh[(size_t) c].processSample (x);
                const float dry = dryDelay[(size_t) c].readInt (linearLatency);
                dryDelay[(size_t) c].push (x);
                lowOut[c][s] = yl;
                midOut[c][s] = yh - yl;
                highOut[c][s] = dry - yh;
            }
    }

    //==============================================================================
    // HilbertPair (Olli Niemitalo's 90-degree all-pass pair; path A has one extra sample of delay)
    //==============================================================================
    std::array<HilbertPair::Section, 4> HilbertPair::makePath (bool a)
    {
        static const double ca[] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
        static const double cb[] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        std::array<Section, 4> p {};
        for (int i = 0; i < 4; ++i)
            p[(size_t) i].c = (float) ((a ? ca[i] : cb[i]) * (a ? ca[i] : cb[i]));
        return p;
    }

    void HilbertPair::reset() noexcept
    {
        for (auto& s : pathA) { s.x1 = s.x2 = s.y1 = s.y2 = 0.0f; }
        for (auto& s : pathB) { s.x1 = s.x2 = s.y1 = s.y2 = 0.0f; }
        delayA = 0.0f;
    }

    void HilbertPair::process (float x, float& a, float& b) noexcept
    {
        float ya = x, yb = x;
        for (auto& s : pathA) ya = s.process (ya);
        for (auto& s : pathB) yb = s.process (yb);
        a = delayA;
        delayA = ya;
        b = yb;
    }

    float HilbertPair::processA (float x) noexcept
    {
        float a, b;
        process (x, a, b);
        return a;
    }

    //==============================================================================
    // Oversampler4x
    //==============================================================================
    std::vector<float> Oversampler4x::halfband (int length)
    {
        std::vector<float> h ((size_t) length);
        const int m = (length - 1) / 2;
        double sum = 0.0;
        for (int i = 0; i < length; ++i)
        {
            const double k = i - m;
            const double sinc = k == 0 ? 0.5 : std::sin (kPi * k * 0.5) / (kPi * k);
            const double w = 0.42 - 0.5 * std::cos (kTwoPi * i / (length - 1)) + 0.08 * std::cos (2.0 * kTwoPi * i / (length - 1));
            h[(size_t) i] = (float) (sinc * w);
            sum += sinc * w;
        }
        for (auto& v : h)
            v = (float) (v / sum);
        return h;
    }

    Oversampler4x::Oversampler4x()
    {
        auto init = [] (Fir& f, int len) { f.init (halfband (len)); };
        init (up1, 65); init (down1, 65);
        init (up2a, 33); init (down2, 33);
    }

    void Oversampler4x::reset() noexcept
    {
        for (auto* f : { &up1, &up2a, &down1, &down2 })
        {
            std::fill (f->hist.begin(), f->hist.end(), 0.0f);
            f->pos = 0;
        }
    }

    void Oversampler4x::upsample (float x, float* out4) noexcept
    {
        float mid[2];
        up1.push (x * 2.0f); mid[0] = up1.output();
        up1.push (0.0f);     mid[1] = up1.output();
        for (int i = 0; i < 2; ++i)
        {
            up2a.push (mid[i] * 2.0f); out4[i * 2]     = up2a.output();
            up2a.push (0.0f);          out4[i * 2 + 1] = up2a.output();
        }
    }

    float Oversampler4x::downsample (const float* in4) noexcept
    {
        float mid[2];
        for (int i = 0; i < 2; ++i)
        {
            // decimation phase chosen so the total latency is a whole number of samples
            down2.push (in4[i * 2]);
            mid[i] = down2.output();
            down2.push (in4[i * 2 + 1]);
        }
        down1.push (mid[0]);
        const float y = down1.output();
        down1.push (mid[1]);
        return y;
    }

    //==============================================================================
    ClipCurve defaultClipCurve() noexcept
    {
        ClipCurve c {};
        for (int i = 0; i < kCurvePoints; ++i)
        {
            const float u = 2.0f * (float) i / (float) (kCurvePoints - 1);
            c[(size_t) i] = u < 0.6f ? u : 0.6f + 0.4f * std::tanh ((u - 0.6f) / 0.4f);
        }
        return c;
    }

    float clipSample (ClipMode mode, float x, float c, const ClipCurve& curve) noexcept
    {
        c = std::max (1.0e-4f, c);
        switch (mode)
        {
            case ClipMode::Hard: return std::clamp (x, -c, c);
            case ClipMode::Soft: return c * std::tanh (x / c);
            case ClipMode::Curve:
            default:
            {
                const float u = std::abs (x) / c;
                const float pos = u * 0.5f * (float) (kCurvePoints - 1);
                float v;
                if (pos >= (float) (kCurvePoints - 1))
                    v = curve[(size_t) kCurvePoints - 1];
                else
                {
                    const int i = (int) pos;
                    const float f = pos - (float) i;
                    v = curve[(size_t) i] + f * (curve[(size_t) i + 1] - curve[(size_t) i]);
                }
                return (x < 0.0f ? -c : c) * std::min (1.0f, v);
            }
        }
    }
}
