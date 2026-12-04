#include "Punch.h"

namespace rumble
{
    void PunchSynth::prepare (double sampleRate)
    {
        fs = sampleRate;
        chokeStep = (float) (1.0 / (0.005 * fs));
        reset();
    }

    void PunchSynth::reset()
    {
        for (auto& v : voices) v = Voice();
        next = 0;
    }

    float PunchSynth::velocityGain (float velocity, float sensitivity) noexcept
    {
        const float s = std::clamp (sensitivity, 0.0f, 100.0f) * 0.01f;
        return 1.0f - s + s * std::clamp (velocity, 0.0f, 1.0f);
    }

    void PunchSynth::trigger (float velocity, const PunchParams& p)
    {
        for (auto& v : voices)
            if (v.active)
                v.choking = true;

        auto& v = voices[(size_t) next];
        next = (next + 1) % (int) voices.size();
        v = Voice();
        v.active = true;
        v.gain = velocityGain (velocity, p.velSens);
        v.noise.state = 0x9e3779b9u;   // same click every hit
    }

    bool PunchSynth::isPlaying() const noexcept
    {
        for (auto& v : voices)
            if (v.active) return true;
        return false;
    }

    void PunchSynth::process (float* l, float* r, int n, const PunchParams& p, const SampleData* sample) noexcept
    {
        const double dt = 1.0 / fs;
        const float level = dbToGain (p.levelDb, -100.0f);

        for (auto& v : voices)
        {
            if (! v.active)
                continue;

            if (p.source == PunchSource::Sample)
            {
                if (sample == nullptr || sample->length() == 0)
                {
                    v.active = false;
                    continue;
                }
                const double step = sample->sampleRate / fs;
                const int len = sample->length();
                const bool stereo = ! sample->right.empty();
                for (int s = 0; s < n; ++s)
                {
                    const int i = (int) v.samplePos;
                    if (i >= len - 1) { v.active = false; break; }
                    const float f = (float) (v.samplePos - i);
                    const float sl = sample->left[(size_t) i] + f * (sample->left[(size_t) i + 1] - sample->left[(size_t) i]);
                    const float sr = stereo ? sample->right[(size_t) i] + f * (sample->right[(size_t) i + 1] - sample->right[(size_t) i]) : sl;
                    if (v.choking) { v.choke -= chokeStep; if (v.choke <= 0.0f) { v.active = false; break; } }
                    const float g = v.gain * v.choke * level;
                    l[s] += sl * g;
                    r[s] += sr * g;
                    v.samplePos += step;
                }
                continue;
            }

            // synth
            const double tau = std::max (0.001, p.sweepMs * 0.001 / 3.0);
            const double decay = std::max (0.02, p.decayMs * 0.001);
            const float click = std::clamp (p.click, 0.0f, 100.0f) * 0.01f;
            const float drv = 1.0f + std::clamp (p.drive, 0.0f, 100.0f) * 0.05f;
            const float drvNorm = 1.0f / std::tanh (drv);
            const float hpA = (float) std::exp (-kTwoPi * 1500.0 / fs);

            for (int s = 0; s < n; ++s)
            {
                const double t = v.t;
                const double f = p.pitchHz * std::pow (2.0, (p.sweepSemis / 12.0) * std::exp (-t / tau));
                v.phase += f * dt;
                if (v.phase >= 1.0) v.phase -= 1.0;

                const double attack = std::min (1.0, t / 0.0003);
                const double amp = attack * std::exp (-6.9 * t / decay);
                float x = (float) (std::sin (kTwoPi * v.phase) * amp);

                if (click > 0.0f && t < 0.02)
                {
                    // short high-passed noise burst on top of the sine
                    const float nz = v.noise.nextBipolar();
                    const float hp = hpA * (v.hpState + nz - v.hpPrev);
                    v.hpPrev = nz;
                    v.hpState = hp;
                    x += hp * click * 0.6f * (float) std::exp (-t / 0.0015);
                }

                x = std::tanh (x * drv) * drvNorm;

                if (v.choking) { v.choke -= chokeStep; if (v.choke <= 0.0f) { v.active = false; break; } }
                const float out = x * v.gain * v.choke * level * 0.9f;
                l[s] += out;
                r[s] += out;
                v.t += dt;
                if (amp < 1.0e-4 && t > 0.01) { v.active = false; break; }
            }
        }
    }
}
