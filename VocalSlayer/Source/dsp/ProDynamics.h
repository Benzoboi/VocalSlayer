#pragma once

#include "dsp/Biquad.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace vs
{
using gs::Biquad;
using gs::dbToGain;
using gs::timeCoef;

// Compressor with four characters:
//  Clean   - RMS detection, precise and transparent (VCA-like)
//  FET     - peak detection, very fast, a touch of saturation
//  Opto    - RMS detection, program-dependent release (slower after heavy compression)
//  Vari-Mu - the ratio grows with the level, very smooth
class StyledCompressor
{
public:
    enum Style { clean = 0, fet, opto, variMu };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        det = 0.0; grDb = 0.0; held = 0.0;
        sc.reset();
        sc2.reset();
        scFreq = -1.0;
    }

    void setParams (int styleIn, double thresholdDb, double ratioIn, double kneeDb, double attackMs, double releaseMsIn,
                    double makeupDbIn, bool autoMakeup, double mixIn, double scHpfHz)
    {
        style = styleIn;
        threshold = thresholdDb;
        ratio = std::max (1.0, ratioIn);
        knee = std::max (0.0, kneeDb);
        attack = timeCoef (std::max (0.01, attackMs) * 0.001, fs);
        releaseMs = std::max (5.0, releaseMsIn);
        release = timeCoef (releaseMs * 0.001, fs);
        detCoef = timeCoef ((style == fet ? 0.0002 : style == clean ? 0.005 : 0.010), fs);
        mix = std::clamp (mixIn, 0.0, 1.0);
        makeupDb = makeupDbIn;
        if (autoMakeup)   // restore the reduction at a nominal -20 dBFS RMS level
            makeupDb += 0.8 * std::max (0.0, (-20.0 - threshold) * (1.0 - 1.0 / ratio));
        if (scHpfHz != scFreq) { scFreq = scHpfHz; sc.setHighPass (fs, scHpfHz, 0.7071); sc2.setHighPass (fs, scHpfHz, 0.7071); }
    }

    inline float process (float x) noexcept
    {
        const double s = sc.process (x);
        updateGain (detect (std::abs (s), s * s));
        return apply (x);
    }

    // Stereo: one detector for both sides (the louder side leads), so the image stays put.
    inline void processStereo (float& l, float& r) noexcept
    {
        const double a = sc.process (l), b = sc2.process (r);
        updateGain (detect (std::max (std::abs (a), std::abs (b)), 0.5 * (a * a + b * b)));
        l = apply (l);
        r = apply (r);
    }

    double getGainReductionDb() const noexcept { return -grDb; }

private:
    inline double detect (double peak, double power) noexcept
    {
        if (style == fet)
        {
            det = peak > det ? peak : detCoef * det + (1.0 - detCoef) * peak;
            return 20.0 * std::log10 (det + 1.0e-9);
        }
        det = detCoef * det + (1.0 - detCoef) * power;
        return 10.0 * std::log10 (det + 1.0e-12);
    }

    inline void updateGain (double levelDb) noexcept
    {
        const double over = levelDb - threshold;
        double r = ratio;
        if (style == variMu) r = 1.0 + (ratio - 1.0) * std::clamp (over / 12.0, 0.15, 1.0);
        const double slope = 1.0 / r - 1.0;
        const double k = style == variMu ? std::max (knee, 10.0) : knee;
        double target;
        if (k > 0.0 && 2.0 * std::abs (over) <= k) target = slope * (over + k / 2.0) * (over + k / 2.0) / (2.0 * k);
        else if (over > 0.0)                         target = slope * over;
        else                                         target = 0.0;

        double rel = release;
        if (style == opto)   // longer release after sustained compression
        {
            held = 0.9995 * held + 0.0005 * (-grDb);
            rel = timeCoef (releaseMs * 0.001 * (1.0 + held / 4.0), fs);
        }
        const double c = target < grDb ? attack : rel;
        grDb = c * grDb + (1.0 - c) * target;
    }

    inline float apply (float x) const noexcept
    {
        double y = x * dbToGain (grDb + makeupDb);
        if (style == fet) y = std::tanh (1.2 * y) / 1.2;   // subtle FET colour
        return (float) (x + mix * (y - x));
    }

    double fs = 48000.0, det = 0.0, grDb = 0.0, held = 0.0, detCoef = 0.0;
    double threshold = -20.0, ratio = 2.0, knee = 6.0, attack = 0.0, release = 0.0, releaseMs = 100.0;
    double makeupDb = 0.0, mix = 1.0, scFreq = -1.0;
    int style = clean;
    Biquad sc, sc2;
};

// Linkwitz-Riley 4th-order crossover (two cascaded Butterworth sections).
class Crossover
{
public:
    void set (double fs, double f)
    {
        if (f == freq) return;
        freq = f;
        for (auto& b : lp) b.setLowPass (fs, f, 0.7071);
        for (auto& b : hp) b.setHighPass (fs, f, 0.7071);
    }
    void reset() { for (auto& b : lp) b.reset(); for (auto& b : hp) b.reset(); freq = -1.0; }
    inline void split (float x, float& low, float& high) noexcept
    {
        low = lp[1].process (lp[0].process (x));
        high = hp[1].process (hp[0].process (x));
    }

private:
    double freq = -1.0;
    std::array<Biquad, 2> lp, hp;
};

// 3-band compressor. The low band passes through the high crossover's
// all-pass so the three bands sum back flat.
class Multiband
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        lowX.reset(); highX.reset(); allpass.reset();
        for (auto& c : comps) c.prepare (fs);
    }

    void setParams (double lowHz, double highHz, const std::array<double, 3>& thr, const std::array<double, 3>& ratio,
                    const std::array<double, 3>& gain)
    {
        lowX.set (fs, lowHz);
        highX.set (fs, std::max (highHz, lowHz * 1.5));
        allpass.set (fs, std::max (highHz, lowHz * 1.5));
        for (size_t i = 0; i < 3; ++i)
        {
            comps[i].setParams (StyledCompressor::clean, thr[i], ratio[i], 6.0, 10.0, 120.0, 0.0, false, 1.0, 20.0);
            gains[i] = (float) dbToGain (gain[i]);
        }
    }

    inline float process (float x) noexcept
    {
        float low, rest, mid, high, apLow, apHigh;
        lowX.split (x, low, rest);
        highX.split (rest, mid, high);
        allpass.split (low, apLow, apHigh);
        low = apLow + apHigh;
        return comps[0].process (low) * gains[0] + comps[1].process (mid) * gains[1] + comps[2].process (high) * gains[2];
    }

    double getGainReductionDb (int band) const noexcept { return comps[(size_t) band].getGainReductionDb(); }

private:
    double fs = 48000.0;
    Crossover lowX, highX, allpass;
    std::array<StyledCompressor, 3> comps;
    std::array<float, 3> gains { 1.0f, 1.0f, 1.0f };
};

// Noise gate with attack, hold, release, range and 3 dB hysteresis.
class ProGate
{
public:
    void prepare (double sampleRate) { fs = sampleRate; env = 0.0; gain = 1.0; holdLeft = 0; open = false; }

    void setParams (double thresholdDb, double rangeDb, double attackMs, double holdMs, double releaseMs)
    {
        enabled = thresholdDb > -79.5;
        threshold = thresholdDb;
        floorGain = dbToGain (-std::max (0.0, rangeDb));
        attack = timeCoef (std::max (0.05, attackMs) * 0.001, fs);
        release = timeCoef (std::max (5.0, releaseMs) * 0.001, fs);
        holdSamples = (int) (holdMs * 0.001 * fs);
        envCoef = timeCoef (0.002, fs);
    }

    inline float process (float x) noexcept
    {
        if (! enabled) { gain = 1.0; return x; }
        return (float) (x * step (std::abs ((double) x)));
    }

    inline void processStereo (float& l, float& r) noexcept
    {
        if (! enabled) { gain = 1.0; return; }
        const double g = step (std::max (std::abs ((double) l), std::abs ((double) r)));
        l = (float) (l * g);
        r = (float) (r * g);
    }

    bool isOpen() const noexcept { return gain > 0.7; }

private:
    inline double step (double a) noexcept
    {
        env = a > env ? a : envCoef * env + (1.0 - envCoef) * a;
        const double levelDb = 20.0 * std::log10 (env + 1.0e-9);
        if (levelDb > threshold) { open = true; holdLeft = holdSamples; }
        else if (levelDb < threshold - 3.0)
        {
            if (holdLeft > 0) --holdLeft;
            else open = false;
        }
        const double target = open ? 1.0 : floorGain;
        gain = (target > gain ? attack : release) * (gain - target) + target;
        return gain;
    }

    double fs = 48000.0, env = 0.0, gain = 1.0, floorGain = 0.1, threshold = -80.0;
    double attack = 0.0, release = 0.0, envCoef = 0.0;
    int holdSamples = 0, holdLeft = 0;
    bool open = false, enabled = false;
};

// Pro look-ahead limiter.
//  - Drive pushes the signal into the limiter, the ceiling is never exceeded
//    (true peak: inter-sample peaks estimated by 4x cubic interpolation).
//  - Look-ahead 0.1..5 ms. The delay is always the maximum (5 ms), so changing
//    the look-ahead never changes the plugin latency.
//  - Release in ms, or Auto: fast after short peaks, slower while it keeps limiting.
//  - Styles: Modern (clean, loud), Transparent (smooth, slow), Punchy (lets the
//    attack through, then clips it softly), Aggressive (soft clipper before the
//    limiter, fast release), Safe (no clipping, slow and gentle).
//  - Stereo link 0..100 %: 100 % = both sides get the same gain.
class LookaheadLimiter
{
public:
    enum Style { modern = 0, transparent, punchy, aggressive, safe };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        maxLook = std::max (2, (int) std::round (0.005 * fs));
        size = maxLook + 8;
        bufL.assign ((size_t) size, 0.0f);
        bufR.assign ((size_t) size, 0.0f);
        needL.assign ((size_t) size, 1.0f);
        needR.assign ((size_t) size, 1.0f);
        pos = 0;
        gainL = gainR = 1.0;
        grAverage = 0.0;
        histL.fill (0.0f);
        histR.fill (0.0f);
        setParams (-1.0, true);
    }

    int getLatency() const noexcept { return maxLook; }

    void setParams (double ceilingDb, bool truePeakIn, bool zeroLatencyIn = false, double driveDb = 0.0, double releaseMsIn = 60.0,
                    bool autoReleaseIn = true, double lookaheadMs = 1.5, int styleIn = modern, double linkIn = 1.0)
    {
        style = styleIn;
        // Safe: 0.3 dB extra margin and always true peak (streaming / broadcast delivery).
        ceiling = dbToGain (ceilingDb - (style == safe ? 0.3 : 0.0));
        truePeak = truePeakIn || style == safe;
        zeroLatency = zeroLatencyIn;
        drive = dbToGain (driveDb);
        releaseMs = std::max (1.0, releaseMsIn);
        autoRelease = autoReleaseIn;
        look = std::clamp ((int) std::round (lookaheadMs * 0.001 * fs), 1, maxLook);
        if (style == transparent || style == safe) look = maxLook;   // the gentlest, longest gain ramp
        link = std::clamp (linkIn, 0.0, 1.0);
        const double attackShare = style == punchy ? 0.35 : 1.0;   // punchy ramps late: the attack stays
        attackStep = 1.0 / std::max (1.0, look * attackShare);
    }

    inline void process (float& l, float& r) noexcept
    {
        double xl = l * drive, xr = r * drive;
        if (style == aggressive)   // soft clipper at the ceiling in front: dense and loud
        {
            const double k = ceiling;
            xl = k * std::tanh (xl / k);
            xr = k * std::tanh (xr / k);
        }

        if (zeroLatency)   // tracking: instant, no look-ahead
        {
            const double a = std::max (std::abs (xl), std::abs (xr));
            const double t = a > ceiling ? ceiling / a : 1.0;
            gainL = t < gainL ? t : t + (gainL - t) * releaseCoef (gainL);
            l = (float) std::clamp (xl * gainL, -ceiling, ceiling);
            r = (float) std::clamp (xr * gainL, -ceiling, ceiling);
            gainR = gainL;
            return;
        }

        const double pl = peakOf (xl, histL), pr = peakOf (xr, histR);
        const double linkedPeak = std::max (pl, pr);
        const double effL = link * linkedPeak + (1.0 - link) * pl, effR = link * linkedPeak + (1.0 - link) * pr;

        bufL[(size_t) pos] = (float) xl;
        bufR[(size_t) pos] = (float) xr;
        needL[(size_t) pos] = effL > ceiling ? (float) (ceiling / effL) : 1.0f;
        needR[(size_t) pos] = effR > ceiling ? (float) (ceiling / effR) : 1.0f;
        pos = (pos + 1) % size;

        // Gain needed by the samples that will leave within the look-ahead window.
        const int outIdx = (pos - 1 - maxLook + 2 * size) % size;
        float minL = 1.0f, minR = 1.0f;
        for (int i = 0; i <= look; ++i)
        {
            const size_t k = (size_t) ((outIdx + i) % size);
            minL = std::min (minL, needL[k]);
            minR = std::min (minR, needR[k]);
        }
        step (gainL, minL);
        step (gainR, minR);

        const double gr = -20.0 * std::log10 (std::min (gainL, gainR));
        grAverage += (gr - grAverage) * 0.0005;

        double ol = bufL[(size_t) outIdx] * gainL, or_ = bufR[(size_t) outIdx] * gainR;
        if (style == punchy)   // the transient that got through is clipped softly
        {
            const double k = ceiling;
            ol = std::abs (ol) > 0.8 * k ? std::copysign (0.8 * k + 0.2 * k * std::tanh ((std::abs (ol) - 0.8 * k) / (0.2 * k)), ol) : ol;
            or_ = std::abs (or_) > 0.8 * k ? std::copysign (0.8 * k + 0.2 * k * std::tanh ((std::abs (or_) - 0.8 * k) / (0.2 * k)), or_) : or_;
        }
        l = (float) std::clamp (ol, -ceiling, ceiling);   // hard safety at the ceiling
        r = (float) std::clamp (or_, -ceiling, ceiling);
    }

    double getGainReductionDb() const noexcept { return -20.0 * std::log10 (std::min (gainL, gainR)); }

private:
    inline double peakOf (double x, std::array<float, 4>& h) const noexcept
    {
        double peak = std::abs (x);
        h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = (float) x;
        if (truePeak)
            for (int k = 1; k < 4; ++k)
            {
                const float t = k / 4.0f, y0 = h[0], y1 = h[1], y2 = h[2], y3 = h[3];
                const float v = y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)));
                peak = std::max (peak, (double) std::abs (v) * 1.02);
            }
        return peak;
    }

    inline double releaseCoef (double g) const noexcept
    {
        double ms = releaseMs;
        if (autoRelease)   // short peaks recover fast, sustained limiting recovers slowly (no pumping)
            ms = 20.0 + 380.0 * std::clamp (grAverage / 4.0, 0.0, 1.0);
        static constexpr double styleScale[] = { 1.0, 1.8, 0.6, 0.3, 2.5 };
        ms *= styleScale[std::clamp (style, 0, 4)];
        (void) g;
        return timeCoef (ms * 0.001, fs);
    }

    inline void step (double& g, float target) noexcept
    {
        if (target < g) g = std::max ((double) target, g - attackStep);   // ramp down inside the look-ahead
        else            g = target + (g - target) * releaseCoef (g);
        if (style == transparent || style == safe)   // gain may only rise as fast as a slow follower: no audible pumping
        {
            double& s = (&g == &gainL) ? smoothL : smoothR;
            s += (g - s) * 0.002;
            g = std::min (g, std::max (s, target * 1.0));
        }
    }

    double fs = 48000.0, ceiling = 0.89, drive = 1.0, releaseMs = 60.0, attackStep = 0.02, link = 1.0;
    double gainL = 1.0, gainR = 1.0, grAverage = 0.0, smoothL = 1.0, smoothR = 1.0;
    int maxLook = 240, look = 72, size = 248, pos = 0, style = modern;
    bool truePeak = true, zeroLatency = false, autoRelease = true;
    std::vector<float> bufL, bufR, needL, needR;
    std::array<float, 4> histL {}, histR {};
};
} // namespace vs