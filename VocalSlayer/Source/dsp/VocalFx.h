#pragma once

#include "dsp/Biquad.h"
#include "dsp/Reverb.h"
#include <algorithm>
#include <cmath>

namespace vs
{
using gs::Biquad;
using gs::dbToGain;
using gs::timeCoef;

// Split-band de-esser: only the part of the signal above the split frequency
// is turned down, and only while sibilance dominates the spectrum.
class DeEsser
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        attack = timeCoef (0.0005, fs);
        release = timeCoef (0.030, fs);
        gainAttack = timeCoef (0.0008, fs);
        gainRelease = timeCoef (0.060, fs);
        freq = -1.0;
        reset();
    }

    void reset() { side.reset(); split.reset(); split2.reset(); envBand = envFull = 0.0; gain = 1.0; target = 1.0; }

    // Reduction per dB the S band rises above the threshold: steep, so the S sounds are caught firmly while
    // the vowels (whose band sits well below the threshold) stay untouched.
    static constexpr double ratio = 2.5;

    // thresholdDb: sibilance band power relative to the full signal where it starts.
    void setParams (double centreHz, double thresholdDb, double rangeDb, bool wideIn = false)
    {
        wide = wideIn;
        if (centreHz != freq)
        {
            freq = centreHz;
            side.setBandPass (fs, freq, 1.4);
            split.setLowPass (fs, std::min (freq * 0.7, 0.45 * fs), 0.7071);
            split2.setLowPass (fs, std::min (freq * 0.7, 0.45 * fs), 0.7071);
        }
        threshold = thresholdDb;
        range = rangeDb;
    }

    // Call once per chunk.
    void update()
    {
        if (range <= 0.0 || envFull < 1.0e-8) { target = 1.0; return; }
        const double rel = 10.0 * std::log10 ((envBand + 1.0e-14) / envFull);
        target = dbToGain (-std::clamp ((rel - threshold) * ratio, 0.0, range));
    }

    inline float process (float x) noexcept
    {
        const double s = side.process (x);
        follow (envBand, s * s);
        follow (envFull, (double) x * x);
        gain = (target < gain ? gainAttack : gainRelease) * (gain - target) + target;
        const float low = split.process (x);
        if (wide) return (float) (x * gain);   // wide band: the whole signal ducks
        return low + (float) gain * (x - low);
    }

    // Stereo: detected on the mid, the same reduction on both sides.
    inline void processStereo (float& l, float& r) noexcept
    {
        const float m = 0.5f * (l + r);
        const double s = side.process (m);
        follow (envBand, s * s);
        follow (envFull, (double) m * m);
        gain = (target < gain ? gainAttack : gainRelease) * (gain - target) + target;
        const float lowL = split.process (l), lowR = split2.process (r);
        if (wide) { l = (float) (l * gain); r = (float) (r * gain); return; }
        l = lowL + (float) gain * (l - lowL);
        r = lowR + (float) gain * (r - lowR);
    }

    double getReductionDb() const noexcept { return -20.0 * std::log10 (gain); }

private:
    inline void follow (double& env, double p) noexcept { env = (p > env ? attack : release) * (env - p) + p; }

    double fs = 48000.0, freq = -1.0, threshold = -10.0, range = 0.0;
    double attack = 0.0, release = 0.0, gainAttack = 0.0, gainRelease = 0.0;
    double envBand = 0.0, envFull = 0.0, gain = 1.0, target = 1.0;
    bool wide = false;
    Biquad side, split, split2;
};

// "Ride": slow automatic gain riding that evens out loud and quiet phrases
// before the compressors, like an engineer riding the fader.
class Leveler
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        speed = 250.0;
        envCoef = timeCoef (0.15, sampleRate);
        gainCoef = timeCoef (0.25, sampleRate);
        env = 0.0;
        gainDb = 0.0;
    }

    void setParams (double targetDbIn, double rangeDbIn, double speedMs = 250.0)
    {
        targetDb = targetDbIn;
        range = rangeDbIn;
        if (speedMs != speed) { speed = speedMs; gainCoef = timeCoef (std::max (0.02, speedMs * 0.001), fs); }
    }

    inline float process (float x) noexcept
    {
        return (float) (x * step ((double) x * x));
    }

    inline void processStereo (float& l, float& r) noexcept
    {
        const double g = step (0.5 * ((double) l * l + (double) r * r));
        l = (float) (l * g);
        r = (float) (r * g);
    }

private:
    inline double step (double power) noexcept
    {
        env = envCoef * env + (1.0 - envCoef) * power;
        if (range > 0.0)
        {
            const double levelDb = 10.0 * std::log10 (env + 1.0e-14);
            if (levelDb > -45.0)   // only ride while singing; hold during pauses
            {
                const double target = std::clamp (targetDb - levelDb, -range, range);
                gainDb = gainCoef * gainDb + (1.0 - gainCoef) * target;
            }
        }
        else
            gainDb *= gainCoef;
        return dbToGain (gainDb);
    }

    double fs = 48000.0, speed = 250.0, envCoef = 0.0, gainCoef = 0.0, env = 0.0, gainDb = 0.0, targetDb = -20.0, range = 0.0;
};

// Anti-aliased waveshapers (first-order ADAA).
struct Adaa
{
    enum Shape { softClip, tube, hardClip };

    static double logCosh (double v) noexcept
    {
        const double a = std::abs (v);
        return a > 15.0 ? a - 0.69314718055994531 : std::log (std::cosh (v));
    }

    static double f (Shape s, double x) noexcept
    {
        switch (s)
        {
            case tube:     return x >= 0.0 ? std::tanh (x) : std::tanh (0.6 * x) / 0.6;
            case hardClip: return std::clamp (x, -1.0, 1.0);
            default:       return std::tanh (x);
        }
    }

    static double F (Shape s, double x) noexcept   // antiderivative of f
    {
        switch (s)
        {
            case tube:     return x >= 0.0 ? logCosh (x) : logCosh (0.6 * x) / 0.36;
            case hardClip: return std::abs (x) <= 1.0 ? 0.5 * x * x : std::abs (x) - 0.5;
            default:       return logCosh (x);
        }
    }

    inline double process (Shape s, double x) noexcept
    {
        const double d = x - prev;
        const double y = std::abs (d) > 1.0e-6 ? (F (s, x) - F (s, prev)) / d : f (s, 0.5 * (x + prev));
        prev = x;
        return y;
    }

    double prev = 0.0;
};

// GRIT: six flavours of saturation/distortion, level-compensated so turning
// it up changes the character, not the loudness.
class Grit
{
public:
    enum Mode { tape = 0, tube, drive, fuzz, crush, phone };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        levelCoef = timeCoef (0.3, fs);
        dcBlock.setFirstOrderHighPass (fs, 20.0);
        mode = -1;
        reset();
    }

    void reset()
    {
        for (auto* b : { &pre1, &pre2, &post1, &post2, &dcBlock }) b->reset();
        shaper.prev = 0.0;
        inPow = outPow = 1.0e-6;
        holdCounter = 0;
        held = 0.0f;
    }

    void setParams (int newMode, double amountIn)
    {
        amount = std::clamp (amountIn, 0.0, 1.0);
        if (newMode != mode)
        {
            mode = newMode;
            for (auto* b : { &pre1, &pre2, &post1, &post2 }) b->setIdentity();
            switch (mode)
            {
                case drive: pre1.setHighPass (fs, 250.0, 0.7071); pre2.setPeak (fs, 1800.0, 0.8, 6.0); post1.setLowPass (fs, 8000.0, 0.7071); break;
                case fuzz:  pre1.setHighPass (fs, 200.0, 0.7071); post1.setLowPass (fs, 5500.0, 0.7071); post2.setLowPass (fs, 5500.0, 0.7071); break;
                case crush: post1.setLowPass (fs, std::min (12000.0, 0.45 * fs), 0.7071); break;
                case phone: pre1.setHighPass (fs, 500.0, 0.7071); pre2.setHighPass (fs, 500.0, 0.7071);
                            post1.setLowPass (fs, 3200.0, 0.7071); post2.setLowPass (fs, 3200.0, 0.7071); break;
                default: break;
            }
        }

        switch (mode)
        {
            case tape:  driveDb = 14.0 * amount; mix = 0.2 + 0.5 * amount; break;
            case tube:  driveDb = 18.0 * amount; mix = 0.3 + 0.5 * amount; break;
            case drive: driveDb = 6.0 + 24.0 * amount; mix = 0.4 + 0.6 * amount; break;
            case fuzz:  driveDb = 12.0 + 28.0 * amount; mix = 0.5 + 0.5 * amount; break;
            case crush: driveDb = 6.0 + 12.0 * amount; mix = 0.4 + 0.6 * amount;
                        bits = 12.0 - 8.0 * amount; holdSamples = 1 + (int) (amount * 5.0 * fs / 48000.0); break;
            default:    driveDb = 6.0 + 14.0 * amount; mix = 0.6 + 0.4 * amount; break;
        }
        driveGain = dbToGain (driveDb);
    }

    inline float process (float x) noexcept
    {
        if (amount <= 0.001) return x;

        double v = pre2.process (pre1.process (x)) * driveGain;
        switch (mode)
        {
            case tube:  v = shaper.process (Adaa::tube, v); break;
            case fuzz:  v = shaper.process (Adaa::hardClip, v); break;
            case crush:
            {
                v = shaper.process (Adaa::softClip, v);
                if (++holdCounter >= holdSamples) { holdCounter = 0; held = (float) v; }   // sample-rate reduction
                const double steps = std::pow (2.0, bits - 1.0);
                v = std::round (held * steps) / steps;                                       // bit reduction
                break;
            }
            default:    v = shaper.process (Adaa::softClip, v); break;
        }
        v = dcBlock.process (post2.process (post1.process ((float) v)));

        // Match the distorted level to the clean level.
        inPow = levelCoef * inPow + (1.0 - levelCoef) * (double) x * x;
        outPow = levelCoef * outPow + (1.0 - levelCoef) * v * v;
        const double comp = std::clamp (std::sqrt (inPow / (outPow + 1.0e-12)), 0.03, 4.0);
        return (float) (x + mix * (v * comp - x));
    }

private:
    double fs = 48000.0, amount = 0.0, driveDb = 0.0, driveGain = 1.0, mix = 0.0, bits = 12.0;
    double levelCoef = 0.0, inPow = 1.0e-6, outPow = 1.0e-6;
    int mode = -1, holdSamples = 1, holdCounter = 0;
    float held = 0.0f;
    Biquad pre1, pre2, post1, post2, dcBlock;
    Adaa shaper;
};

// Doubler: two slowly drifting delayed copies panned left and right, like a
// double-tracked vocal. High-passed so it adds width, not mud.
class Doubler
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        a.allocate ((int) (fs * 0.04));
        b.allocate ((int) (fs * 0.04));
        hpA.setHighPass (fs, 180.0, 0.7071);
        hpB.setHighPass (fs, 180.0, 0.7071);
        lpA.setLowPass (fs, 9000.0, 0.7071);
        lpB.setLowPass (fs, 9000.0, 0.7071);
        phase = 0.0;
    }

    void reset() { a.clear(); b.clear(); }

    inline void process (float x, float& outL, float& outR) noexcept
    {
        phase += 1.0 / fs;
        const double modA = 1.2 * std::sin (2.0 * gs::pi * 0.37 * phase) + 0.4 * std::sin (2.0 * gs::pi * 1.13 * phase);
        const double modB = 1.2 * std::sin (2.0 * gs::pi * 0.29 * phase + 1.7) + 0.4 * std::sin (2.0 * gs::pi * 0.91 * phase);
        a.push (x);
        b.push (x);
        outL = lpA.process (hpA.process (a.read ((13.0 + modA) * 0.001 * fs)));
        outR = lpB.process (hpB.process (b.read ((19.0 + modB) * 0.001 * fs)));
    }

private:
    double fs = 48000.0, phase = 0.0;
    gs::DelayLine a, b;
    Biquad hpA, hpB, lpA, lpB;
};

// Vocal echo: slapback (mono, single repeat) or tempo-synced ping-pong.
class VocalEcho
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        left.allocate ((int) (fs * 3.0));
        right.allocate ((int) (fs * 3.0));
        hp.setHighPass (fs, 350.0, 0.7071);
        lp.setLowPass (fs, 5000.0, 0.7071);
        fbLp.setCutoff (fs, 4000.0);
        current = -1.0;
    }

    void reset() { left.clear(); right.clear(); hp.reset(); lp.reset(); fbLp.reset(); current = -1.0; }

    void setParams (double seconds, double feedbackIn, bool slapIn)
    {
        target = std::clamp (seconds * fs, 1.0, (double) left.maxDelay() - 2.0);
        if (current < 0.0) current = target;
        feedback = (float) feedbackIn;
        slap = slapIn;
    }

    inline void process (float in, float& outL, float& outR) noexcept
    {
        current += (target - current) * 0.0005;
        const float x = lp.process (hp.process (in));
        const float l = left.read (current);
        const float r = right.read (current);
        if (slap)
        {
            left.push (x + fbLp.process (l) * feedback * 0.4f);
            right.push (0.0f);
            outL = outR = l;
        }
        else
        {
            left.push (x + fbLp.process (r) * feedback);
            right.push (l * feedback);
            outL = l;
            outR = r;
        }
    }

private:
    double fs = 48000.0, target = 1.0, current = -1.0;
    float feedback = 0.3f;
    bool slap = false;
    gs::DelayLine left, right;
    Biquad hp, lp;
    gs::OnePoleLowPass fbLp;
};

// Ducks the echo and reverb while the singer is singing, so the effects bloom
// in the gaps and the words stay clear.
class Ducker
{
public:
    void prepare (double sampleRate)
    {
        attack = timeCoef (0.005, sampleRate);
        release = timeCoef (0.300, sampleRate);
        env = 0.0;
    }

    void setAmount (double a) { amount = a; }

    inline float gainFor (float dry) noexcept
    {
        const double p = (double) dry * dry;
        env = (p > env ? attack : release) * (env - p) + p;
        if (amount <= 0.0) return 1.0f;
        const double levelDb = 10.0 * std::log10 (env + 1.0e-14);
        const double depth = std::clamp ((levelDb + 45.0) / 25.0, 0.0, 1.0);
        return (float) dbToGain (-amount * 14.0 * depth);
    }

private:
    double attack = 0.0, release = 0.0, env = 0.0, amount = 0.0;
};
} // namespace vs
