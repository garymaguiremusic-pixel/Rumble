#pragma once

#include "DspUtil.h"
#include <memory>
#include <string>

namespace rumble
{
    enum class PunchSource : int { Synth = 0, Sample, Sidechain };

    struct PunchParams
    {
        PunchSource source = PunchSource::Synth;
        float pitchHz = 50.0f;      // body pitch the sweep lands on
        float sweepSemis = 36.0f;   // how far above the body pitch the hit starts
        float sweepMs = 40.0f;      // pitch sweep time
        float decayMs = 320.0f;     // amplitude decay to -60 dB
        float click = 30.0f;        // 0..100
        float drive = 20.0f;        // 0..100
        float velSens = 50.0f;      // 0..100
        float levelDb = 0.0f;
    };

    /** A loaded (or captured) kick sample. */
    struct SampleData
    {
        std::vector<float> left, right;
        double sampleRate = 48000.0;
        std::string name;
        std::uint64_t seq = 0;   // for HandOver

        int length() const noexcept { return (int) left.size(); }
    };

    /** The punch: a synthesised kick (sine with pitch and amplitude envelopes, click and drive)
        or a sample, retriggered by MIDI. A new hit chokes the previous one over 5 ms. */
    class PunchSynth
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void trigger (float velocity, const PunchParams&);

        /** Adds the punch into l / r. 'sample' is used when the source is Sample. */
        void process (float* l, float* r, int n, const PunchParams&, const SampleData* sample) noexcept;

        bool isPlaying() const noexcept;

        /** Gain for a MIDI velocity (0..1) with the Velocity sensitivity (0..100). */
        static float velocityGain (float velocity, float sensitivity) noexcept;

    private:
        struct Voice
        {
            bool active = false;
            double t = 0.0;         // seconds since the hit
            double phase = 0.0;     // oscillator phase (cycles)
            double samplePos = 0.0;
            float gain = 1.0f;
            float choke = 1.0f;     // 1 while playing, falls to 0 when choked
            bool choking = false;
            float hpState = 0.0f, hpPrev = 0.0f;
            FastRandom noise;
        };

        double fs = 48000.0;
        std::array<Voice, 2> voices;
        int next = 0;
        float chokeStep = 0.0f;
    };
}
