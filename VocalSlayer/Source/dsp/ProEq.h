#pragma once

#include "dsp/Biquad.h"
#include <array>
#include <complex>

namespace vs
{
using gs::Biquad;

// One EQ band's settings (plain values).
struct EqBandSettings
{
    bool on = false, dynamic = false;
    int type = 0, slope = 1;          // see EqType; slope 0..3 = 12/24/36/48 dB/oct
    float freq = 1000.0f, gain = 0.0f, q = 0.7f, threshold = -24.0f, range = -4.0f;
};

// RBJ biquads with an explicit Q for shelves (the shared Biquad uses S = 1).
struct EqDesign
{
    static void shelf (Biquad& b, double fs, double f, double q, double gainDb, bool high)
    {
        if (std::abs (gainDb) < 0.01) { b.setIdentity(); return; }
        const double A = std::pow (10.0, gainDb / 40.0), sA = std::sqrt (A);
        const double w = 2.0 * gs::pi * f / fs, c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        if (! high)
            b.set (A * ((A + 1) - (A - 1) * c + 2 * sA * alpha), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - 2 * sA * alpha),
                   (A + 1) + (A - 1) * c + 2 * sA * alpha, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - 2 * sA * alpha);
        else
            b.set (A * ((A + 1) + (A - 1) * c + 2 * sA * alpha), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - 2 * sA * alpha),
                   (A + 1) - (A - 1) * c + 2 * sA * alpha, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - 2 * sA * alpha);
    }

    // Fills up to 4 biquads for one band; returns how many are used.
    static int design (const EqBandSettings& s, double fs, double gainDb, std::array<Biquad, 4>& out)
    {
        const double f = std::clamp ((double) s.freq, 10.0, 0.47 * fs);
        const double q = std::clamp ((double) s.q, 0.1, 18.0);
        switch (s.type)
        {
            case 0: out[0].setPeak (fs, f, q, gainDb); return 1;                           // bell
            case 1: shelf (out[0], fs, f, std::min (q, 2.0), gainDb, false); return 1;     // low shelf
            case 2: shelf (out[0], fs, f, std::min (q, 2.0), gainDb, true); return 1;      // high shelf
            case 3: case 4:                                                                  // low / high cut
            {
                // Butterworth cascades: 12, 24, 36, 48 dB/oct. 12 dB/oct uses the band Q (resonance).
                static const std::array<std::array<double, 4>, 4> qs { { { 0.7071, 0, 0, 0 },
                                                                         { 0.5412, 1.3066, 0, 0 },
                                                                         { 0.5176, 0.7071, 1.9319, 0 },
                                                                         { 0.5098, 0.6013, 0.9000, 2.5629 } } };
                const int n = std::clamp (s.slope, 0, 3) + 1;
                for (int i = 0; i < n; ++i)
                {
                    const double qi = n == 1 ? q : qs[(size_t) n - 1][(size_t) i];
                    if (s.type == 3) out[(size_t) i].setHighPass (fs, f, qi);
                    else             out[(size_t) i].setLowPass (fs, f, qi);
                }
                return n;
            }
            case 5: out[0].setNotch (fs, f, q); return 1;                                   // notch
            case 6: out[0].setBandPass (fs, f, q); return 1;                                // band pass
            default:                                                                         // tilt around f
                shelf (out[0], fs, f, 0.5, -gainDb * 0.5, false);
                shelf (out[1], fs, f, 0.5, gainDb * 0.5, true);
                return 2;
        }
    }

    // Magnitude of a biquad at frequency f (for drawing the curve).
    static double magnitude (const Biquad& b, double fs, double f)
    {
        const std::complex<double> z = std::polar (1.0, -2.0 * gs::pi * f / fs);
        const auto num = b.b0 + b.b1 * z + b.b2 * z * z;
        const auto den = 1.0 + b.a1 * z + b.a2 * z * z;
        return std::abs (num / den);
    }
};

// 8-band parametric EQ with per-band dynamics (a band's gain moves towards
// gain + range while the band's level is above its threshold).
class ProEq
{
public:
    static constexpr int numBands = 8;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        attack = gs::timeCoef (0.005, fs);
        release = gs::timeCoef (0.120, fs);
        for (auto& b : bands) { b = Band(); }
    }

    // Call once per chunk with the current settings.
    void setBand (int i, const EqBandSettings& s)
    {
        auto& b = bands[(size_t) i];
        const bool changed = s.on != b.s.on || s.type != b.s.type || s.slope != b.s.slope || s.freq != b.s.freq
                          || s.gain != b.s.gain || s.q != b.s.q || s.dynamic != b.s.dynamic;
        b.s = s;
        if (! s.on) return;
        if (s.dynamic)
        {
            if (changed) b.side.setBandPass (fs, std::clamp ((double) s.freq, 20.0, 0.45 * fs), std::clamp ((double) s.q, 0.3, 8.0));
            const double levelDb = 10.0 * std::log10 (b.env + 1.0e-14);
            const double over = std::clamp ((levelDb - s.threshold) / 10.0, 0.0, 1.0);
            const double g = s.gain + s.range * over;
            if (changed || std::abs (g - b.appliedGain) > 0.05)
            {
                b.appliedGain = g;
                b.count = EqDesign::design (s, fs, g, b.stages);
            }
        }
        else if (changed)
        {
            b.appliedGain = s.gain;
            b.count = EqDesign::design (s, fs, s.gain, b.stages);
        }
    }

    inline float process (float x) noexcept
    {
        for (auto& b : bands)
        {
            if (! b.s.on) continue;
            if (b.s.dynamic)
            {
                const double sd = b.side.process (x);
                const double p = sd * sd;
                b.env = (p > b.env ? attack : release) * (b.env - p) + p;
            }
            for (int i = 0; i < b.count; ++i) x = b.stages[(size_t) i].process (x);
        }
        return x;
    }

    // Current (possibly dynamic) gain of a band, for the display.
    float getAppliedGain (int i) const noexcept { return (float) bands[(size_t) i].appliedGain; }

private:
    struct Band
    {
        EqBandSettings s { false, false, -1, -1, -1.0f, 1.0e9f, -1.0f, 0.0f, 0.0f };
        std::array<Biquad, 4> stages;
        Biquad side;
        int count = 0;
        double env = 0.0, appliedGain = 0.0;
    };

    double fs = 48000.0, attack = 0.0, release = 0.0;
    std::array<Band, numBands> bands;
};
} // namespace vs
