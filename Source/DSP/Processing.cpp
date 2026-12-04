#include "Processing.h"

namespace rumble
{
    void ProcessingStage::prepare (double sampleRate)
    {
        fs = sampleRate;
        width.setTime (20.0, fs);
        drive.setTime (20.0, fs);
        power.setTime (20.0, fs);
        slopeStep = (float) (1.0 / (0.02 * fs));
        reset();
    }

    void ProcessingStage::reset()
    {
        for (auto& ch : lp) for (auto& b : ch) b.reset();
        for (auto& ch : lpOld) for (auto& b : ch) b.reset();
        for (auto& m : mono) m.reset();
        for (auto& s : shelf) s.reset();
        slopeFade = 1.0f;
        first = true;
    }

    void ProcessingStage::setFilters (int numSections, double hz)
    {
        const double* q = butterworthQs (numSections);
        for (auto& ch : lp)
            for (int i = 0; i < numSections; ++i)
                ch[(size_t) i].c = BiquadCoeffs::lowPass (hz, q[i], fs);
        if (slopeFade < 1.0f)
        {
            const double* qo = butterworthQs (oldSections);
            for (auto& ch : lpOld)
                for (int i = 0; i < oldSections; ++i)
                    ch[(size_t) i].c = BiquadCoeffs::lowPass (hz, qo[i], fs);
        }
    }

    float ProcessingStage::driveShape (int mode, float x) noexcept
    {
        switch (mode)
        {
            case 1:  return std::clamp (x, -1.0f, 1.0f);
            case 2:  return std::tanh (x + 0.25f) - 0.24491866f;
            default: return std::tanh (x);
        }
    }

    double ProcessingStage::responseDb (const ProcessingParams& p, double f, double sampleRate) noexcept
    {
        const int n = slopeSections (p.slope);
        const double* q = butterworthQs (n);
        double mag = 1.0;
        for (int i = 0; i < n; ++i)
            mag *= BiquadCoeffs::lowPass (p.lowPassHz, q[i], sampleRate).magnitudeAt (f, sampleRate);
        mag *= BiquadCoeffs::lowShelf (p.toneHz, 0.70710678, p.toneDb, sampleRate).magnitudeAt (f, sampleRate);
        return 20.0 * std::log10 (std::max (1.0e-9, mag));
    }

    void ProcessingStage::process (float* l, float* r, int n, const ProcessingParams& p) noexcept
    {
        const int wantSections = slopeSections (p.slope);
        const double k = first ? 1.0 : 1.0 - std::exp (-(double) n / (0.03 * fs));
        auto glideLog = [k] (double& cur, double target) { cur = std::exp (std::log (cur) + (std::log (target) - std::log (cur)) * k); };
        glideLog (lpHz, std::clamp ((double) p.lowPassHz, 20.0, 20000.0));
        glideLog (monoHz, std::clamp ((double) p.monoHz, 20.0, 1000.0));
        glideLog (toneHz, std::clamp ((double) p.toneHz, 20.0, 1000.0));
        toneDb += (p.toneDb - toneDb) * k;

        if (first)
        {
            sections = wantSections;
            width.reset (p.width * 0.01f);
            drive.reset (p.drive * 0.01f);
            power.reset (p.on ? 1.0f : 0.0f);
            first = false;
        }
        else if (wantSections != sections)
        {
            // crossfade from the old slope to the new one over 20 ms
            lpOld = lp;
            oldSections = sections;
            sections = wantSections;
            for (auto& ch : lp) for (auto& b : ch) b.reset();
            slopeFade = 0.0f;
        }
        setFilters (sections, lpHz);
        for (auto& m : mono)
            m.setup (monoHz, fs);
        const auto sh = BiquadCoeffs::lowShelf (toneHz, 0.70710678, toneDb, fs);
        for (auto& s : shelf)
            s.c = sh;

        width.setTarget (std::clamp (p.width, 0.0f, 200.0f) * 0.01f);
        drive.setTarget (std::clamp (p.drive, 0.0f, 100.0f) * 0.01f);
        power.setTarget (p.on ? 1.0f : 0.0f);

        if (! power.isSmoothing() && power.current == 0.0f)
            return;   // bypassed

        const int mode = p.driveMode;
        for (int s = 0; s < n; ++s)
        {
            const float inL = l[s], inR = r[s];
            float x[2] = { inL, inR };

            for (int c = 0; c < 2; ++c)
            {
                float y = x[c];
                for (int i = 0; i < sections; ++i)
                    y = lp[(size_t) c][(size_t) i].process (y);
                if (slopeFade < 1.0f)
                {
                    float yo = x[c];
                    for (int i = 0; i < oldSections; ++i)
                        yo = lpOld[(size_t) c][(size_t) i].process (yo);
                    y = yo + slopeFade * (y - yo);
                }
                x[c] = y;
            }
            if (slopeFade < 1.0f)
                slopeFade = std::min (1.0f, slopeFade + slopeStep);

            // bass mono + width above the crossover
            float lowL, highL, lowR, highR;
            mono[0].process (x[0], lowL, highL);
            mono[1].process (x[1], lowR, highR);
            const float lowMono = 0.5f * (lowL + lowR);
            const float w = width.next();
            const float mid = 0.5f * (highL + highR), side = 0.5f * (highL - highR) * w;
            float yl = lowMono + mid + side;
            float yr = lowMono + mid - side;

            yl = shelf[0].process (yl);
            yr = shelf[1].process (yr);

            const float d = drive.next();
            if (d > 0.0f)
            {
                const float g = std::pow (10.0f, d * 24.0f / 20.0f);   // up to +24 dB into the shaper
                const float makeup = 1.0f / std::sqrt (g);
                const float wetAmt = std::min (1.0f, d * 10.0f);
                yl += wetAmt * (driveShape (mode, yl * g) * makeup - yl);
                yr += wetAmt * (driveShape (mode, yr * g) * makeup - yr);
            }

            const float pw = power.next();
            l[s] = inL + pw * (yl - inL);
            r[s] = inR + pw * (yr - inR);
        }
    }
}
