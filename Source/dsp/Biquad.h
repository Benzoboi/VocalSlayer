#pragma once

#include <cmath>

namespace gs
{
constexpr double pi = 3.14159265358979323846;

// Transposed direct form II biquad, RBJ cookbook coefficients.
struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    inline float process (float in) noexcept
    {
        const double x = in;
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }

    void reset() noexcept { z1 = z2 = 0.0; }

    void setIdentity() noexcept { set (1.0, 0.0, 0.0, 1.0, 0.0, 0.0); }

    void set (double B0, double B1, double B2, double A0, double A1, double A2) noexcept
    {
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0;
        a1 = A1 / A0; a2 = A2 / A0;
    }

    void setPeak (double fs, double f, double q, double gainDb) noexcept
    {
        if (std::abs (gainDb) < 0.01) { setIdentity(); return; }
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * pi * f / fs, c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        set (1.0 + alpha * A, -2.0 * c, 1.0 - alpha * A,
             1.0 + alpha / A, -2.0 * c, 1.0 - alpha / A);
    }

    void setLowShelf (double fs, double f, double gainDb) noexcept
    {
        if (std::abs (gainDb) < 0.01) { setIdentity(); return; }
        const double A = std::pow (10.0, gainDb / 40.0), sA = std::sqrt (A);
        const double w = 2.0 * pi * f / fs, c = std::cos (w), alpha = std::sin (w) / 2.0 * std::sqrt (2.0);
        set (A * ((A + 1) - (A - 1) * c + 2 * sA * alpha),
             2 * A * ((A - 1) - (A + 1) * c),
             A * ((A + 1) - (A - 1) * c - 2 * sA * alpha),
             (A + 1) + (A - 1) * c + 2 * sA * alpha,
             -2 * ((A - 1) + (A + 1) * c),
             (A + 1) + (A - 1) * c - 2 * sA * alpha);
    }

    void setHighShelf (double fs, double f, double gainDb) noexcept
    {
        if (std::abs (gainDb) < 0.01) { setIdentity(); return; }
        const double A = std::pow (10.0, gainDb / 40.0), sA = std::sqrt (A);
        const double w = 2.0 * pi * f / fs, c = std::cos (w), alpha = std::sin (w) / 2.0 * std::sqrt (2.0);
        set (A * ((A + 1) + (A - 1) * c + 2 * sA * alpha),
             -2 * A * ((A - 1) + (A + 1) * c),
             A * ((A + 1) + (A - 1) * c - 2 * sA * alpha),
             (A + 1) - (A - 1) * c + 2 * sA * alpha,
             2 * ((A - 1) - (A + 1) * c),
             (A + 1) - (A - 1) * c - 2 * sA * alpha);
    }

    void setHighPass (double fs, double f, double q) noexcept
    {
        const double w = 2.0 * pi * f / fs, c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
    }

    void setFirstOrderHighPass (double fs, double f) noexcept
    {
        const double K = std::tan (pi * f / fs);
        set (1.0, -1.0, 0.0, 1.0 + K, K - 1.0, 0.0);
    }

    void setLowPass (double fs, double f, double q) noexcept
    {
        const double w = 2.0 * pi * f / fs, c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
    }

    void setNotch (double fs, double f, double q) noexcept
    {
        const double w = 2.0 * pi * f / fs, c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        set (1.0, -2.0 * c, 1.0, 1 + alpha, -2 * c, 1 - alpha);
    }

    // Band-pass with 0 dB peak gain, used for detector side-chains.
    void setBandPass (double fs, double f, double q) noexcept
    {
        const double w = 2.0 * pi * f / fs, c = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        set (alpha, 0.0, -alpha, 1 + alpha, -2 * c, 1 - alpha);
    }
};

// One-pole low-pass, used for damping and smoothing.
struct OnePoleLowPass
{
    float a = 0.0f, z = 0.0f;
    void setCutoff (double fs, double f) noexcept { a = (float) std::exp (-2.0 * pi * f / fs); }
    inline float process (float x) noexcept { z = x + a * (z - x); return z; }
    void reset() noexcept { z = 0.0f; }
};

inline double dbToGain (double db) noexcept { return std::pow (10.0, db / 20.0); }
inline double timeCoef (double seconds, double fs) noexcept { return std::exp (-1.0 / (seconds * fs)); }
} // namespace gs
