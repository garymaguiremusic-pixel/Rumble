#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

// Small, allocation-free DSP building blocks shared by every module. No JUCE here, so the
// tests can check them directly.
namespace rumble
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kTwoPi = 2.0 * kPi;

    /** dB to linear gain; anything at or below 'floorDb' is silence (the "-inf" end of a knob). */
    inline float dbToGain (float db, float floorDb = -60.0f) noexcept
    {
        return db <= floorDb ? 0.0f : std::pow (10.0f, db * 0.05f);
    }

    inline float gainToDb (float g, float floorDb = -120.0f) noexcept
    {
        return g > 0.0f ? std::max (floorDb, 20.0f * std::log10 (g)) : floorDb;
    }

    inline float flushDenormal (float v) noexcept   { return std::abs (v) < 1.0e-15f ? 0.0f : v; }
    inline double flushDenormal (double v) noexcept { return std::abs (v) < 1.0e-30 ? 0.0 : v; }

    //==============================================================================
    /** One-pole parameter smoother (reaches ~99 % of a step after 'ms'). */
    struct Smoother
    {
        float current = 0.0f, target = 0.0f, coef = 1.0f;

        void setTime (double ms, double sampleRate) noexcept
        {
            const double samples = std::max (1.0, ms * 0.001 * sampleRate);
            coef = (float) (1.0 - std::exp (std::log (0.01) / samples));
        }
        void reset (float v) noexcept       { current = target = v; }
        void setTarget (float v) noexcept   { target = v; }
        float next() noexcept
        {
            current += (target - current) * coef;
            if (std::abs (target - current) < 1.0e-6f)
                current = target;
            return current;
        }
        bool isSmoothing() const noexcept   { return current != target; }
    };

    //==============================================================================
    /** Biquad coefficients (RBJ cookbook), normalised by a0. */
    struct BiquadCoeffs
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

        static BiquadCoeffs lowPass (double f, double q, double fs) noexcept;
        static BiquadCoeffs highPass (double f, double q, double fs) noexcept;
        static BiquadCoeffs allPass (double f, double q, double fs) noexcept;
        static BiquadCoeffs peak (double f, double q, double gainDb, double fs) noexcept;
        static BiquadCoeffs lowShelf (double f, double q, double gainDb, double fs) noexcept;

        /** Magnitude response at 'f' (for the displays). */
        double magnitudeAt (double f, double fs) const noexcept;
    };

    inline double clampFreq (double f, double fs) noexcept { return std::clamp (f, 5.0, fs * 0.49); }

    inline BiquadCoeffs BiquadCoeffs::lowPass (double f, double q, double fs) noexcept
    {
        const double w = kTwoPi * clampFreq (f, fs) / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), a0 = 1.0 + a;
        return { (1.0 - c) * 0.5 / a0, (1.0 - c) / a0, (1.0 - c) * 0.5 / a0, -2.0 * c / a0, (1.0 - a) / a0 };
    }

    inline BiquadCoeffs BiquadCoeffs::highPass (double f, double q, double fs) noexcept
    {
        const double w = kTwoPi * clampFreq (f, fs) / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), a0 = 1.0 + a;
        return { (1.0 + c) * 0.5 / a0, -(1.0 + c) / a0, (1.0 + c) * 0.5 / a0, -2.0 * c / a0, (1.0 - a) / a0 };
    }

    inline BiquadCoeffs BiquadCoeffs::allPass (double f, double q, double fs) noexcept
    {
        const double w = kTwoPi * clampFreq (f, fs) / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), a0 = 1.0 + a;
        return { (1.0 - a) / a0, -2.0 * c / a0, 1.0, -2.0 * c / a0, (1.0 - a) / a0 };
    }

    inline BiquadCoeffs BiquadCoeffs::peak (double f, double q, double gainDb, double fs) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = kTwoPi * clampFreq (f, fs) / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), a0 = 1.0 + a / A;
        return { (1.0 + a * A) / a0, -2.0 * c / a0, (1.0 - a * A) / a0, -2.0 * c / a0, (1.0 - a / A) / a0 };
    }

    inline BiquadCoeffs BiquadCoeffs::lowShelf (double f, double q, double gainDb, double fs) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = kTwoPi * clampFreq (f, fs) / fs, c = std::cos (w), s = std::sin (w);
        const double a = s / (2.0 * q), sq = 2.0 * std::sqrt (A) * a;
        const double a0 = (A + 1.0) + (A - 1.0) * c + sq;
        return { A * ((A + 1.0) - (A - 1.0) * c + sq) / a0,
                 2.0 * A * ((A - 1.0) - (A + 1.0) * c) / a0,
                 A * ((A + 1.0) - (A - 1.0) * c - sq) / a0,
                 -2.0 * ((A - 1.0) + (A + 1.0) * c) / a0,
                 ((A + 1.0) + (A - 1.0) * c - sq) / a0 };
    }

    inline double BiquadCoeffs::magnitudeAt (double f, double fs) const noexcept
    {
        const double w = kTwoPi * f / fs;
        const double cr1 = std::cos (w), ci1 = -std::sin (w), cr2 = std::cos (2.0 * w), ci2 = -std::sin (2.0 * w);
        const double nr = b0 + b1 * cr1 + b2 * cr2, ni = b1 * ci1 + b2 * ci2;
        const double dr = 1.0 + a1 * cr1 + a2 * cr2, di = a1 * ci1 + a2 * ci2;
        return std::sqrt ((nr * nr + ni * ni) / std::max (1.0e-30, dr * dr + di * di));
    }

    /** Transposed direct form II biquad, one channel, double state. */
    struct Biquad
    {
        BiquadCoeffs c;
        double s1 = 0.0, s2 = 0.0;

        void reset() noexcept { s1 = s2 = 0.0; }
        float process (float xin) noexcept
        {
            const double x = xin;
            const double y = c.b0 * x + s1;
            s1 = flushDenormal (c.b1 * x - c.a1 * y + s2);
            s2 = flushDenormal (c.b2 * x - c.a2 * y);
            return (float) y;
        }
    };

    /** Butterworth section Qs for cascades of 1, 2 or 4 biquads (12 / 24 / 48 dB per octave). */
    inline const double* butterworthQs (int sections) noexcept
    {
        static const double q1[] = { 0.70710678 };
        static const double q2[] = { 0.54119610, 1.30656296 };
        static const double q4[] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };
        return sections >= 4 ? q4 : sections == 2 ? q2 : q1;
    }

    //==============================================================================
    /** One-pole low pass (used for loop damping and tone controls). */
    struct OnePoleLP
    {
        float a = 0.0f, z = 0.0f;   // y = x + a (y1 - x)

        void setCutoff (double f, double fs) noexcept { a = (float) std::exp (-kTwoPi * clampFreq (f, fs) / fs); }
        void reset() noexcept { z = 0.0f; }
        float process (float x) noexcept { z = flushDenormal (x + a * (z - x)); return z; }
    };

    /** DC blocker (about 10 Hz). */
    struct DcBlocker
    {
        float r = 0.9987f, x1 = 0.0f, y1 = 0.0f;
        void setup (double fs) noexcept { r = (float) std::exp (-kTwoPi * 10.0 / fs); }
        void reset() noexcept { x1 = y1 = 0.0f; }
        float process (float x) noexcept { const float y = x - x1 + r * y1; x1 = x; y1 = flushDenormal (y); return y; }
    };

    //==============================================================================
    /** Linkwitz-Riley 4th-order two-way split (two cascaded Butterworth 2nd-order sections per side).
        low + high is a 2nd-order all-pass, so the bands sum flat in magnitude. */
    struct LR4Split
    {
        std::array<Biquad, 2> lp, hp;

        void setup (double f, double fs) noexcept
        {
            const auto l = BiquadCoeffs::lowPass (f, 0.70710678, fs), h = BiquadCoeffs::highPass (f, 0.70710678, fs);
            for (auto& b : lp) b.c = l;
            for (auto& b : hp) b.c = h;
        }
        void reset() noexcept { for (auto& b : lp) b.reset(); for (auto& b : hp) b.reset(); }
        void process (float x, float& low, float& high) noexcept
        {
            low = lp[1].process (lp[0].process (x));
            high = hp[1].process (hp[0].process (x));
        }
    };

    //==============================================================================
    /** Circular delay line with linear-interpolated fractional reads. */
    class DelayLine
    {
    public:
        void setMaxSamples (int n) { buffer.assign ((size_t) std::max (4, n + 2), 0.0f); write = 0; }
        void reset() noexcept      { std::fill (buffer.begin(), buffer.end(), 0.0f); write = 0; }
        int size() const noexcept  { return (int) buffer.size(); }

        void push (float x) noexcept
        {
            buffer[(size_t) write] = x;
            if (++write >= (int) buffer.size()) write = 0;
        }

        /** Sample written 'delay' samples ago (delay >= 1 is the last one pushed). */
        float read (double delay) const noexcept
        {
            const int n = (int) buffer.size();
            delay = std::clamp (delay, 1.0, (double) (n - 2));
            const int i = (int) delay;
            const float frac = (float) (delay - i);
            int r0 = write - i;     if (r0 < 0) r0 += n;
            int r1 = r0 - 1;        if (r1 < 0) r1 += n;
            return buffer[(size_t) r0] + frac * (buffer[(size_t) r1] - buffer[(size_t) r0]);
        }

        float readInt (int delay) const noexcept
        {
            const int n = (int) buffer.size();
            int r = write - std::clamp (delay, 1, n - 1);
            if (r < 0) r += n;
            return buffer[(size_t) r];
        }

    private:
        std::vector<float> buffer;
        int write = 0;
    };

    //==============================================================================
    /** Deterministic RNG (xorshift) for noise sources, so renders are repeatable. */
    struct FastRandom
    {
        std::uint32_t state = 0x12345678u;
        float nextBipolar() noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (float) ((double) state / 2147483648.0 - 1.0);
        }
    };

    /** Musical note lengths for synced delays, in quarter notes. */
    inline double syncDivisionBeats (int index) noexcept
    {
        // 1/4. 1/4 1/4t 1/8. 1/8 1/8t 1/16. 1/16 1/16t
        static const double beats[] = { 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0 };
        return beats[std::clamp (index, 0, 8)];
    }

    inline const char* syncDivisionName (int index) noexcept
    {
        static const char* names[] = { "1/4.", "1/4", "1/4t", "1/8.", "1/8", "1/8t", "1/16.", "1/16", "1/16t" };
        return names[std::clamp (index, 0, 8)];
    }
}
