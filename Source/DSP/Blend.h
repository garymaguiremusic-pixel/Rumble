#pragma once

#include "DspUtil.h"
#include <juce_dsp/juce_dsp.h>
#include <memory>

namespace rumble
{
    //==============================================================================
    /** Sidechain volume shape: at each hit the rumble ducks to (1 - depth) over Attack, stays
        there for Hold, then comes back up over Release along the curve. */
    struct EnvParams
    {
        float depth = 100.0f;      // %
        float attackMs = 1.0f;
        float holdMs = 40.0f;
        float releaseMs = 160.0f;
        float curve = 40.0f;       // -100..100: > 0 slow start (late swell), < 0 fast start
    };

    /** Rise from 0 to 1 over x = 0..1 with the curve. */
    float envCurve (float x, float curve) noexcept;

    /** The envelope's gain 'ms' after a hit that started from gain 'startGain'. */
    float envelopeGainAt (const EnvParams&, double ms, float startGain = 1.0f) noexcept;

    class DuckEnvelope
    {
    public:
        void prepare (double sampleRate) { fs = sampleRate; reset(); }
        void reset() noexcept            { running = false; gain = 1.0f; }
        void trigger() noexcept          { running = true; t = 0.0; startGain = gain; }
        float next (const EnvParams& p) noexcept
        {
            if (! running) return gain = 1.0f;
            const double ms = t * 1000.0 / fs;
            gain = envelopeGainAt (p, ms, startGain);
            t += 1.0;
            if (ms > (double) (std::max (0.5f, p.attackMs) + p.holdMs + std::max (0.5f, p.releaseMs)))
                running = false;
            return gain;
        }

    private:
        double fs = 48000.0, t = 0.0;
        float gain = 1.0f, startGain = 1.0f;
        bool running = false;
    };

    //==============================================================================
    /** Uniformly partitioned FFT convolution (overlap-save). Latency = blockSize samples. */
    class PartitionedConvolver
    {
    public:
        static constexpr int kBlock = 256;

        void prepare (int maxIrLength);
        void setImpulse (const float* ir, int length) noexcept;   // real-time safe once prepared
        void reset() noexcept;
        float processSample (float x) noexcept;

    private:
        void processBlock() noexcept;

        std::unique_ptr<juce::dsp::FFT> fft;
        int numPartitions = 0;
        std::vector<std::vector<float>> irSpectra;   // per partition, 2 * fftSize floats
        std::vector<std::vector<float>> inSpectra;   // frequency-domain delay line
        int fdlPos = 0;
        std::vector<float> inputWindow, work, acc, outBlock;
        int inPos = 0, outPos = 0;
    };

    //==============================================================================
    /** Splits stereo into low / mid / high. Minimum phase (Linkwitz-Riley 4th order, low band
        phase-matched with an all-pass) or linear phase (FIR, adds latency). */
    class BandSplitter
    {
    public:
        void prepare (double sampleRate, int maxBlock);
        void reset() noexcept;
        void setLinearPhase (bool linear) noexcept { linearPhase = linear; }
        bool isLinearPhase() const noexcept        { return linearPhase; }

        /** Latency of the linear-phase mode (0 in minimum phase). */
        int latency() const noexcept               { return linearPhase ? linearLatency : 0; }
        int linearPhaseLatency() const noexcept    { return linearLatency; }

        /** bands[band][channel][sample] */
        void process (const float* l, const float* r, int n, float lowHz, float highHz,
                      float* const* lowOut, float* const* midOut, float* const* highOut) noexcept;

        static void designLowPass (std::vector<float>& h, double cutoff, double fs);
        static int firLengthFor (double sampleRate) noexcept;
        static int linearLatencyFor (double sampleRate) noexcept { return (firLengthFor (sampleRate) - 1) / 2 + PartitionedConvolver::kBlock; }

    private:
        double fs = 48000.0;
        bool linearPhase = false;
        // minimum phase
        std::array<LR4Split, 2> splitLow, splitHigh;
        std::array<std::array<Biquad, 1>, 2> lowAllPass;
        double curLow = 0.0, curHigh = 0.0;
        // linear phase
        int firLength = 0, linearLatency = 0;
        std::array<PartitionedConvolver, 2> convLow, convHigh;
        std::array<DelayLine, 2> dryDelay;
        std::vector<float> irLow, irHigh;
        double firLow = 0.0, firHigh = 0.0;
    };

    //==============================================================================
    /** 90-degree phase-difference network (two all-pass chains). out = a*cos + b*sin rotates
        the phase by any angle across the audio band; 'a' alone is the reference path. */
    class HilbertPair
    {
    public:
        void reset() noexcept;
        void process (float x, float& a, float& b) noexcept;
        float processA (float x) noexcept;   // the reference path only

    private:
        struct Section { float c = 0.0f, x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
                         float process (float x) noexcept { const float y = c * (x + y2) - x2; x2 = x1; x1 = x; y2 = y1; y1 = flushDenormal (y); return y; } };
        std::array<Section, 4> pathA = makePath (true), pathB = makePath (false);
        float delayA = 0.0f;
        static std::array<Section, 4> makePath (bool a);
    };

    //==============================================================================
    /** 4x oversampling with two linear-phase half-band FIR stages. Constant latency of
        kLatency samples at the base rate. */
    class Oversampler4x
    {
    public:
        static constexpr int kLatency = 40;   // 32/2 + 16/4 + 16/4 + 32/2 at the base rate (decimation phases chosen to make it whole)

        Oversampler4x();
        void reset() noexcept;
        void upsample (float x, float* out4) noexcept;     // 1 -> 4 samples
        float downsample (const float* in4) noexcept;      // 4 -> 1 sample

    private:
        /** Half-band FIR: every other tap is zero, so only the non-zero taps are kept. */
        struct Fir
        {
            std::vector<float> h;              // full impulse response (for setup)
            std::vector<int> tapIndex;         // non-zero taps
            std::vector<float> tapCoef;
            std::vector<float> hist;           // doubled ring buffer: contiguous reads, no wrap checks
            int pos = 0, len = 0;
            void init (std::vector<float> coeffs)
            {
                h = std::move (coeffs);
                len = (int) h.size();
                tapIndex.clear(); tapCoef.clear();
                for (int k = 0; k < len; ++k)
                    if (std::abs (h[(size_t) k]) > 1.0e-9f) { tapIndex.push_back (k); tapCoef.push_back (h[(size_t) k]); }
                hist.assign ((size_t) len * 2, 0.0f);
                pos = 0;
            }
            void push (float x) noexcept
            {
                pos = pos == 0 ? len - 1 : pos - 1;
                hist[(size_t) pos] = x;
                hist[(size_t) (pos + len)] = x;
            }
            float output() const noexcept
            {
                const float* x = hist.data() + pos;    // x[k] = input k samples ago
                float acc = 0.0f;
                const size_t n = tapIndex.size();
                for (size_t i = 0; i < n; ++i)
                    acc += tapCoef[i] * x[tapIndex[i]];
                return acc;
            }
        };
        static std::vector<float> halfband (int length);
        Fir up1, up2a, down1, down2;
    };

    //==============================================================================
    enum class ClipMode : int { Hard = 0, Soft, Curve };

    /** The user-drawn clip curve: output level (0..1 of the ceiling) for input levels 0..2x
        the ceiling, sampled at kCurvePoints. */
    constexpr int kCurvePoints = 33;
    using ClipCurve = std::array<float, kCurvePoints>;
    ClipCurve defaultClipCurve() noexcept;

    /** Clip transfer for one sample (x already includes the clip gain). */
    float clipSample (ClipMode, float x, float ceiling, const ClipCurve&) noexcept;
}
