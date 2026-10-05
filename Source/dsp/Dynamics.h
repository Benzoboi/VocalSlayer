#pragma once

#include "Biquad.h"
#include <algorithm>

namespace gs
{
// Bell cut that only engages when a band gets too loud relative to the whole signal.
// Relative detection keeps it independent of the recording level.
class DynamicEq
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        attack = timeCoef (0.005, fs);
        release = timeCoef (0.120, fs);
        f = bw = 0.0;   // forces the side-chain filter to be rebuilt for the new rate
        reset();
    }

    void reset()
    {
        side.reset(); eq.reset();
        envBand = envFull = 0.0;
        cutDb = 0.0;
    }

    // thresholdDb: band power relative to full-band power where cutting starts.
    // slope: dB of cut per dB above the threshold.
    void setParams (double freq, double q, double thresholdDb, double maxCutDb, double slopeIn = 1.0)
    {
        if (freq != f || q != bw) side.setBandPass (fs, freq, q);
        f = freq; bw = q; threshold = thresholdDb; maxCut = maxCutDb; slope = slopeIn;
    }

    // Call once per chunk, before processing its samples.
    void updateCoefficients()
    {
        double target = 0.0;
        if (maxCut > 0.0 && envFull > 1.0e-7)
        {
            const double relDb = 10.0 * std::log10 ((envBand + 1.0e-12) / envFull);
            target = std::clamp ((relDb - threshold) * slope, 0.0, maxCut);
        }
        cutDb = target;
        eq.setPeak (fs, f, bw, -cutDb);
    }

    inline float process (float x) noexcept
    {
        const double s = side.process (x);
        follow (envBand, s * s);
        follow (envFull, (double) x * x);
        return eq.process (x);
    }

    double getCutDb() const noexcept { return cutDb; }

private:
    inline void follow (double& env, double p) noexcept
    {
        const double k = p > env ? attack : release;
        env = k * env + (1.0 - k) * p;
    }

    double fs = 48000.0, attack = 0.0, release = 0.0;
    double f = 0.0, bw = 0.0, threshold = 0.0, maxCut = 0.0, slope = 1.0;
    double envBand = 0.0, envFull = 0.0, cutDb = 0.0;
    Biquad side, eq;
};

// Feed-forward RMS compressor with soft knee. No lookahead, so zero latency.
class Compressor
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        detCoef = timeCoef (0.005, fs);
        reset();
    }

    void reset() { det = 0.0; grDb = 0.0; }

    // Level detector averaging time. Short = peak-like (FET style), long = RMS (opto style).
    void setDetectorTime (double ms) { detCoef = timeCoef (ms * 0.001, fs); }

    void setParams (double thresholdDb, double ratioIn, double attackMs, double releaseMs, double makeupDbIn)
    {
        threshold = thresholdDb;
        ratio = ratioIn;
        attack = timeCoef (attackMs * 0.001, fs);
        release = timeCoef (releaseMs * 0.001, fs);
        makeupDb = makeupDbIn;
    }

    inline float process (float x) noexcept
    {
        det = detCoef * det + (1.0 - detCoef) * ((double) x * x);
        const double levelDb = 10.0 * std::log10 (det + 1.0e-12);
        const double over = levelDb - threshold;
        const double slope = 1.0 / ratio - 1.0;

        double target;
        if (2.0 * over < -knee)                 target = 0.0;
        else if (2.0 * std::abs (over) <= knee) target = slope * (over + knee / 2.0) * (over + knee / 2.0) / (2.0 * knee);
        else                                    target = slope * over;

        const double k = target < grDb ? attack : release;
        grDb = k * grDb + (1.0 - k) * target;
        return (float) (x * dbToGain (grDb + makeupDb));
    }

    double getGainReductionDb() const noexcept { return -grDb; }

private:
    double fs = 48000.0, detCoef = 0.0, det = 0.0, grDb = 0.0;
    double threshold = -20.0, ratio = 2.0, attack = 0.0, release = 0.0, makeupDb = 0.0;
    static constexpr double knee = 6.0;
};

// Instant-attack peak limiter. Safety stage only, not a loudness maximiser.
class Limiter
{
public:
    void prepare (double sampleRate)
    {
        release = timeCoef (0.080, sampleRate);
        gain = 1.0;
    }

    void setCeilingDb (double db) { ceiling = dbToGain (db); }

    // Stereo-linked so the image does not shift when one side limits.
    inline void process (float& l, float& r) noexcept
    {
        const double a = std::max (std::abs ((double) l), std::abs ((double) r));
        const double target = a > ceiling ? ceiling / a : 1.0;
        gain = target < gain ? target : target + (gain - target) * release;
        l = (float) (l * gain);
        r = (float) (r * gain);
    }

    double getGainReductionDb() const noexcept { return -20.0 * std::log10 (gain); }

private:
    double ceiling = 0.89, release = 0.0, gain = 1.0;
};

// Downward expander that turns down hiss and hum between phrases.
class Expander
{
public:
    void prepare (double fs)
    {
        envAttack = timeCoef (0.001, fs);
        envRelease = timeCoef (0.060, fs);
        open = timeCoef (0.002, fs);
        close = timeCoef (0.150, fs);
        holdSamples = (int) (0.060 * fs);
        reset();
    }

    void reset() { env = 0.0; gainDb = 0.0; holdCounter = 0; }

    void setParams (double thresholdDbIn, double rangeDbIn) { threshold = thresholdDbIn; range = rangeDbIn; }

    inline float process (float x) noexcept
    {
        if (range <= 0.0) return x;

        const double a = std::abs ((double) x);
        env = (a > env ? envAttack : envRelease) * (env - a) + a;
        const double levelDb = 20.0 * std::log10 (env + 1.0e-12);

        double target = 0.0;
        if (levelDb >= threshold)      holdCounter = holdSamples;
        else if (holdCounter > 0)      --holdCounter;
        else                           target = std::max (-range, (levelDb - threshold) * 2.0);   // 1:3 below threshold

        gainDb = (target > gainDb ? open : close) * (gainDb - target) + target;
        return (float) (x * dbToGain (gainDb));
    }

private:
    double envAttack = 0.0, envRelease = 0.0, open = 0.0, close = 0.0;
    double env = 0.0, gainDb = 0.0, threshold = -70.0, range = 0.0;
    int holdSamples = 0, holdCounter = 0;
};

// Compares a fast and a slow envelope to find note attacks, then softens
// (amount < 0) or emphasises (amount > 0) them.
class TransientShaper
{
public:
    void prepare (double fs)
    {
        fastAttack = timeCoef (0.0003, fs);
        slowAttack = timeCoef (0.020, fs);
        release = timeCoef (0.060, fs);
        reset();
    }

    void reset() { fast = slow = 0.0; }

    void setAmount (double a) { amount = a; }

    inline float process (float x) noexcept
    {
        const double a = std::abs ((double) x);
        fast = (a > fast ? fastAttack : release) * (fast - a) + a;
        slow = (a > slow ? slowAttack : release) * (slow - a) + a;
        if (std::abs (amount) < 1.0e-3 || slow < 1.0e-6) return x;

        const double diffDb = 20.0 * std::log10 ((fast + 1.0e-12) / (slow + 1.0e-12));
        const double g = std::clamp (amount * std::max (0.0, diffDb), -9.0, 6.0);
        return (float) (x * dbToGain (g));
    }

private:
    double fastAttack = 0.0, slowAttack = 0.0, release = 0.0, fast = 0.0, slow = 0.0, amount = 0.0;
};

// Gentle tape-like saturation. First-order antiderivative anti-aliasing (ADAA)
// keeps aliasing low without oversampling, so there is no added latency.
class Saturator
{
public:
    void prepare (double fs)
    {
        dcBlock.setFirstOrderHighPass (fs, 15.0);
        reset();
    }

    void reset() { prev = bias; dcBlock.reset(); }

    void setParams (double driveDb, double mixIn)
    {
        drive = dbToGain (driveDb);
        mix = mixIn;
    }

    inline float process (float x) noexcept
    {
        if (mix <= 0.0) return x;

        const double u = drive * x + bias;
        const double d = u - prev;
        const double y = std::abs (d) > 1.0e-5 ? (logCosh (u) - logCosh (prev)) / d
                                                : std::tanh (0.5 * (u + prev));
        prev = u;
        const double sat = dcBlock.process ((float) ((y - std::tanh (bias)) / drive));
        return (float) (x + mix * (sat - x));
    }

private:
    static double logCosh (double v) noexcept
    {
        const double a = std::abs (v);
        return a > 15.0 ? a - 0.69314718055994531 : std::log (std::cosh (v));
    }

    static constexpr double bias = 0.12;   // slight asymmetry adds warm even harmonics
    double drive = 1.0, mix = 0.0, prev = bias;
    Biquad dcBlock;
};
} // namespace gs
