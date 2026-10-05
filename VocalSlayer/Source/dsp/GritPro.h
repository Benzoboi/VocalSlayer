#pragma once

#include "dsp/Biquad.h"
#include "ProDynamics.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace vs
{
// Anti-aliased (first-order ADAA) waveshapers used by the grit characters.
struct Shaper
{
    enum Shape { tanhShape, tube, hardClip, cubic, rectified, fold };

    static double logCosh (double v) noexcept
    {
        const double a = std::abs (v);
        return a > 15.0 ? a - 0.69314718055994531 : std::log (std::cosh (v));
    }

    static double f (Shape s, double x) noexcept
    {
        switch (s)
        {
            case tube:      return x >= 0.0 ? std::tanh (x) : std::tanh (0.6 * x) / 0.6;
            case hardClip:  return std::clamp (x, -1.0, 1.0);
            case cubic:     return std::abs (x) <= 1.0 ? x - x * x * x / 3.0 : (x > 0 ? 2.0 / 3.0 : -2.0 / 3.0);
            case rectified: return std::abs (std::tanh (x));
            case fold:      return std::sin (x);
            default:        return std::tanh (x);
        }
    }

    static double F (Shape s, double x) noexcept
    {
        switch (s)
        {
            case tube:      return x >= 0.0 ? logCosh (x) : logCosh (0.6 * x) / 0.36;
            case hardClip:  return std::abs (x) <= 1.0 ? 0.5 * x * x : std::abs (x) - 0.5;
            case cubic:     return std::abs (x) <= 1.0 ? 0.5 * x * x - x * x * x * x / 12.0 : 2.0 / 3.0 * std::abs (x) - 0.25;
            case rectified: return (x >= 0.0 ? 1.0 : -1.0) * logCosh (x);
            case fold:      return -std::cos (x);
            default:        return logCosh (x);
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

// One distortion stage with a character: its own pre/post voicing, shaper
// and digital effects.
class GritStage
{
public:
    enum Character { tape = 0, tube, transformer, console, overdrive, distortion, amp, fuzz, rectify, wavefold,
                     bitcrush, downsample, phone, megaphone };

    void prepare (double sampleRate) { fs = sampleRate; character = -1; reset(); }

    void reset()
    {
        for (auto* b : { &pre1, &pre2, &post1, &post2, &post3 }) b->reset();
        shaperA.prev = shaperB.prev = 0.0;
        hold = 0; held = 0.0;
    }

    void setCharacter (int c)
    {
        if (c == character) return;
        character = c;
        for (auto* b : { &pre1, &pre2, &post1, &post2, &post3 }) b->setIdentity();
        const double ny = 0.45 * fs;
        switch (c)
        {
            case tape:        post1.setLowPass (fs, std::min (14000.0, ny), 0.7071); break;
            case transformer: pre1.setLowShelf (fs, 100.0, 3.0); post1.setLowShelf (fs, 100.0, -3.0); break;
            case overdrive:   pre1.setHighPass (fs, 200.0, 0.7071); pre2.setPeak (fs, 1000.0, 0.8, 4.0); post1.setLowPass (fs, 7000.0, 0.7071); break;
            case distortion:  pre1.setHighPass (fs, 150.0, 0.7071); post1.setLowPass (fs, 6000.0, 0.7071); break;
            case amp:         pre1.setHighPass (fs, 120.0, 0.7071); pre2.setPeak (fs, 800.0, 0.7, 6.0);
                              post1.setLowPass (fs, 4500.0, 0.7071); post2.setLowPass (fs, 4500.0, 0.7071); post3.setPeak (fs, 2000.0, 1.0, 3.0); break;
            case fuzz:        pre1.setHighPass (fs, 250.0, 0.7071); post1.setLowPass (fs, 5000.0, 0.7071); break;
            case bitcrush:    post1.setLowPass (fs, std::min (12000.0, ny), 0.7071); break;
            case phone:       pre1.setHighPass (fs, 500.0, 0.7071); pre2.setHighPass (fs, 500.0, 0.7071);
                              post1.setLowPass (fs, 3200.0, 0.7071); post2.setLowPass (fs, 3200.0, 0.7071); break;
            case megaphone:   pre1.setHighPass (fs, 700.0, 0.9); pre2.setPeak (fs, 2000.0, 2.0, 8.0);
                              post1.setLowPass (fs, 4500.0, 0.9); post2.setLowPass (fs, 4500.0, 0.9); break;
            default: break;
        }
    }

    // drive in dB, bias 0..1 (asymmetry), returns the fully distorted signal.
    inline double process (double x, double driveDb, double bias) noexcept
    {
        const double g = dbToGain (driveDb);
        double v = pre2.process (pre1.process ((float) x)) * g;
        const double b = bias * 0.5;
        switch (character)
        {
            case tube:       v = shaperA.process (Shaper::tube, v + b); break;
            case console:    v = shaperA.process (Shaper::cubic, v * 0.7 + b) * 1.4; break;
            case distortion: v = shaperA.process (Shaper::hardClip, std::tanh (v) * 1.4 + b); break;
            case amp:        v = shaperA.process (Shaper::tube, v + 0.15 + b); break;
            case fuzz:       v = shaperA.process (Shaper::hardClip, v * 3.0 + b); break;
            case rectify:
            {
                const double r = 0.5 + 0.5 * bias;
                v = (1.0 - r) * shaperA.process (Shaper::tanhShape, v) + r * shaperB.process (Shaper::rectified, v);
                break;
            }
            case wavefold:   v = shaperA.process (Shaper::fold, v * 1.5 + b); break;
            case bitcrush:
            {
                v = shaperA.process (Shaper::tanhShape, v + b);
                const double bits = std::clamp (14.0 - driveDb * 0.3, 3.0, 14.0);
                const double steps = std::pow (2.0, bits - 1.0);
                v = std::round (v * steps) / steps;
                break;
            }
            case downsample:
            {
                v = shaperA.process (Shaper::tanhShape, v * 0.5 + b);
                const int factor = std::max (1, (int) (1.0 + driveDb * 0.4 * fs / 48000.0));
                if (++hold >= factor) { hold = 0; held = v; }
                v = held;
                break;
            }
            default:         v = shaperA.process (Shaper::tanhShape, v + b); break;   // tape, transformer, overdrive, phone, megaphone
        }
        return post3.process (post2.process (post1.process ((float) v)));
    }

private:
    double fs = 48000.0;
    int character = -1, hold = 0;
    double held = 0.0;
    Biquad pre1, pre2, post1, post2, post3;
    Shaper shaperA, shaperB;
};

// Full distortion path for one band: stage A (+ optional stage B), bias,
// level-dependent drive, tone and pre/post filters.
class GritPath
{
public:
    void prepare (double fs)
    {
        a.prepare (fs);
        b.prepare (fs);
        dcBlock.setFirstOrderHighPass (fs, 15.0);
        envCoef = timeCoef (0.02, fs);
        env = 0.0;
    }

    struct Settings
    {
        int modeA = 0, modeB = -1;          // -1 = stage 2 off
        double driveA = 12.0, driveB = 8.0, mixA = 1.0, mixB = 0.5, bias = 0.0, dynamics = 0.0;
    };

    void set (const Settings& s) { st = s; a.setCharacter (s.modeA); if (s.modeB >= 0) b.setCharacter (s.modeB); }

    inline double process (double x) noexcept
    {
        env = envCoef * env + (1.0 - envCoef) * x * x;
        // Dynamics: positive = louder parts distort more, negative = quieter parts distort more.
        const double levelDb = 10.0 * std::log10 (env + 1.0e-12);
        const double dynDb = std::clamp (st.dynamics * (levelDb + 20.0) * 0.6, -18.0, 18.0);

        double v = x + st.mixA * (a.process (x, std::max (0.0, st.driveA + dynDb), st.bias) - x);
        if (st.modeB >= 0) v = v + st.mixB * (b.process (v, std::max (0.0, st.driveB + dynDb), st.bias) - v);
        return dcBlock.process ((float) v);
    }

private:
    GritStage a, b;
    Settings st;
    Biquad dcBlock;
    double envCoef = 0.0, env = 0.0;
};

// GRIT Pro: pre/post filters, tone tilt, single-band or 3-band processing,
// automatic level matching and output trim.
class GritPro
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& p : paths) p.prepare (fs);
        lowX.reset(); highX.reset(); allpass.reset();
        levelCoef = timeCoef (0.3, fs);
        inPow = outPow = 1.0e-6;
        lcFreq = hcFreq = tone = -1.0;
    }

    struct Settings
    {
        double amount = 0.0;            // 0..1 master (Simple knob)
        GritPath::Settings path;
        double tone = 0.0;              // -1..1
        double lowCut = 20.0, highCut = 20000.0, outputDb = 0.0;
        bool punish = false, autoGain = true, multiband = false;
        double xLow = 250.0, xHigh = 3000.0;
        std::array<double, 3> bandAmount { 1.0, 1.0, 1.0 };
    };

    void set (const Settings& s)
    {
        st = s;
        active = s.amount > 0.001;
        GritPath::Settings p = s.path;
        const double driveScale = 0.4 + 0.6 * s.amount;
        p.driveA = p.driveA * driveScale + (s.punish ? 18.0 : 0.0);
        p.driveB = p.driveB * driveScale + (s.punish ? 12.0 : 0.0);
        p.mixA *= s.amount;
        p.mixB *= s.amount;
        if (s.multiband)
        {
            for (size_t i = 0; i < 3; ++i)
            {
                auto q = p;
                const double k = s.bandAmount[i];
                q.driveA *= std::min (k, 2.0);
                q.driveB *= std::min (k, 2.0);
                q.mixA *= std::min (k, 1.0);
                q.mixB *= std::min (k, 1.0);
                paths[i].set (q);
            }
            lowX.set (fs, s.xLow);
            highX.set (fs, std::max (s.xHigh, s.xLow * 1.5));
            allpass.set (fs, std::max (s.xHigh, s.xLow * 1.5));
        }
        else
            paths[0].set (p);

        if (s.lowCut != lcFreq) { lcFreq = s.lowCut; lowCut.setHighPass (fs, s.lowCut, 0.7071); }
        if (s.highCut != hcFreq) { hcFreq = s.highCut; highCut.setLowPass (fs, std::min (s.highCut, 0.45 * fs), 0.7071); }
        if (s.tone != tone)
        {
            tone = s.tone;
            tiltLow.setLowShelf (fs, 1000.0, -tone * 6.0);
            tiltHigh.setHighShelf (fs, 1000.0, tone * 6.0);
        }
        outGain = dbToGain (s.outputDb);
    }

    inline float process (float x) noexcept
    {
        if (! active) return x;
        const double in = lowCut.process (x);
        double v;
        if (st.multiband)
        {
            float low, rest, mid, high, apL, apH;
            lowX.split ((float) in, low, rest);
            highX.split (rest, mid, high);
            allpass.split (low, apL, apH);
            v = paths[0].process (apL + apH) + paths[1].process (mid) + paths[2].process (high);
        }
        else
            v = paths[0].process (in);
        v = highCut.process (tiltHigh.process (tiltLow.process ((float) v)));

        if (st.autoGain)
        {
            inPow = levelCoef * inPow + (1.0 - levelCoef) * (double) x * x;
            outPow = levelCoef * outPow + (1.0 - levelCoef) * v * v;
            v *= std::clamp (std::sqrt (inPow / (outPow + 1.0e-12)), 0.03, 4.0);
        }
        return (float) (v * outGain);
    }

private:
    double fs = 48000.0, levelCoef = 0.0, inPow = 1.0e-6, outPow = 1.0e-6, outGain = 1.0;
    double lcFreq = -1.0, hcFreq = -1.0, tone = -1.0;
    bool active = false;
    Settings st;
    std::array<GritPath, 3> paths;
    Crossover lowX, highX, allpass;
    Biquad lowCut, highCut, tiltLow, tiltHigh;
};

// Exciter: generates new harmonics from the top of the voice only, for air
// that sounds less harsh than an EQ boost.
class Exciter
{
public:
    void prepare (double sampleRate) { fs = sampleRate; freq = -1.0; tapeLp = -1.0; }

    // mode: 0 Tube (warm, even harmonics), 1 Tape (soft, rounded), 2 Bright (crisp, more odd harmonics).
    // drive 0..1: how many harmonics are generated.
    void set (double amountIn, double freqHz, int modeIn = 0, double driveIn = 0.5)
    {
        amount = amountIn;
        mode = modeIn;
        drive = 1.5 + 8.0 * std::clamp (driveIn, 0.0, 1.0);
        if (mode == 1 && tapeLp < 0.0) { tapeLp = 1.0; soften.setLowPass (fs, std::min (12000.0, 0.45 * fs), 0.7071); }
        if (freqHz != freq)
        {
            freq = freqHz;
            hp1.setHighPass (fs, std::min (freq, 0.4 * fs), 0.7071);
            hp2.setHighPass (fs, std::min (freq, 0.4 * fs), 0.7071);
        }
    }

    inline float process (float x) noexcept
    {
        if (amount <= 0.001) return x;
        const double h = hp1.process (x);
        double shaped;
        switch (mode)
        {
            case 1:  shaped = soften.process ((float) shaper.process (Shaper::tanhShape, h * drive)); break;
            case 2:  shaped = shaper.process (Shaper::hardClip, h * drive * 0.8) + 0.3 * shaperB.process (Shaper::rectified, h * drive); break;
            default: shaped = shaper.process (Shaper::tube, h * drive); break;
        }
        const double harmonics = hp2.process ((float) (shaped / drive * 1.6));
        return (float) (x + amount * 0.6 * harmonics);
    }

private:
    double fs = 48000.0, amount = 0.0, freq = -1.0, drive = 4.0, tapeLp = -1.0;
    int mode = 0;
    Biquad hp1, hp2, soften;
    Shaper shaper, shaperB;
};
} // namespace vs
