#pragma once

#include "DspUtil.h"

namespace rumble
{
    struct ProcessingParams
    {
        bool on = true;
        float lowPassHz = 300.0f;
        int slope = 1;              // 0 = 12, 1 = 24, 2 = 48 dB/oct
        float monoHz = 120.0f;      // mono below this
        float width = 100.0f;       // %, above the mono crossover only
        float toneDb = 0.0f;        // low shelf gain
        float toneHz = 60.0f;       // low shelf frequency
        float drive = 0.0f;         // 0..100
        int driveMode = 0;          // 0 soft, 1 hard, 2 tube
    };

    inline int slopeSections (int slope) noexcept { return slope <= 0 ? 1 : slope == 1 ? 2 : 4; }

    /** Fixed-order processing of the summed rumble bus:
        low pass -> bass mono -> width (above the crossover) -> low-shelf tone -> drive. */
    class ProcessingStage
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void process (float* l, float* r, int n, const ProcessingParams&) noexcept;

        /** Static response of the low pass + tone for the display (dB). */
        static double responseDb (const ProcessingParams&, double f, double fs) noexcept;

        static float driveShape (int mode, float x) noexcept;

    private:
        void setFilters (int sections, double lpHz);

        double fs = 48000.0;
        std::array<std::array<Biquad, 4>, 2> lp;          // per channel
        std::array<std::array<Biquad, 4>, 2> lpOld;       // previous slope while crossfading
        int sections = 2, oldSections = 2;
        float slopeFade = 1.0f, slopeStep = 0.0f;
        std::array<LR4Split, 2> mono;
        std::array<Biquad, 2> shelf;
        double lpHz = 300.0, monoHz = 120.0, toneHz = 60.0, toneDb = 0.0;
        Smoother width, drive, power;
        bool first = true;
    };
}
