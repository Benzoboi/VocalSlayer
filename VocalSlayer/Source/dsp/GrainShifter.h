#pragma once

#include "dsp/Reverb.h"
#include <cmath>

namespace vs
{
// Simple two-tap granular pitch shifter (no pitch detection). Good for effect
// paths (shimmer, delay pitch, micro-shift), not for a lead vocal.
class GrainShifter
{
public:
    void prepare (double sampleRate, double grainMs = 60.0)
    {
        fs = sampleRate;
        grain = grainMs * 0.001 * fs;
        line.allocate ((int) (grain * 2.0) + 8);
        phase = 0.0;
    }

    void setRatio (double r) { ratio = r; }

    inline float process (float x) noexcept
    {
        line.push (x);
        if (std::abs (ratio - 1.0) < 1.0e-6) return x;
        // The read position moves relative to the write position at (1 - ratio);
        // two taps half a grain apart are cross-faded to hide the jumps.
        phase += (1.0 - ratio) / grain;
        phase -= std::floor (phase);
        const double p2 = std::fmod (phase + 0.5, 1.0);
        const float a = line.read (1.0 + phase * grain), b = line.read (1.0 + p2 * grain);
        const float wa = (float) std::sin (gs::pi * phase), wb = (float) std::sin (gs::pi * p2);
        return a * wa * wa + b * wb * wb;
    }

private:
    double fs = 48000.0, grain = 2880.0, ratio = 1.0, phase = 0.0;
    gs::DelayLine line;
};
} // namespace vs
