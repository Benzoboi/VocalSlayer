#pragma once

#include "GrainShifter.h"
#include "ProDynamics.h"
#include "dsp/Biquad.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace vs
{
using gs::Biquad;

// Chorus / flanger / phaser.
//  Chorus: 1-6 voices, each with its own slowly drifting delay, spread across
//  the stereo field. Flanger / phaser: rate, depth, feedback, stereo phase.
//  Rate can follow the song tempo. Mix = how much effect; High Cut darkens it.
class ProModulation
{
public:
    enum Type { chorus = 0, flanger, phaser };

    struct Settings
    {
        int type = chorus, voices = 2;
        double amount = 0.0, rateHz = 0.6, depth = 0.5, feedback = 0.3, delayMs = 16.0, width = 1.0, mix = 1.0, highCut = 12000.0;
    };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& d : lines) d.allocate ((int) (fs * 0.06));
        phase = 0.0; fbL = fbR = 0.0f;
        for (auto& s : apState) s.fill (0.0f);
        lastCut = -1.0;
    }

    void set (const Settings& s)
    {
        st = s;
        st.amount = std::clamp (s.amount, 0.0, 1.0);
        st.voices = std::clamp (s.voices, 1, 6);
        st.feedback = std::clamp (s.feedback, 0.0, 0.95);
        if (s.highCut != lastCut)
        {
            lastCut = s.highCut;
            lpL.setLowPass (fs, std::min (s.highCut, 0.45 * fs), 0.7071);
            lpR.setLowPass (fs, std::min (s.highCut, 0.45 * fs), 0.7071);
        }
    }

    inline void process (float xl, float xr, float& l, float& r) noexcept
    {
        phase += st.rateHz / fs;
        if (phase >= 1.0) phase -= 1.0;
        const float m = (float) (st.amount * st.mix);
        if (st.amount <= 0.001) { l = xl; r = xr; return; }
        const double twoPi = 2.0 * gs::pi;

        if (st.type == chorus)
        {
            lines[0].push (0.5f * (xl + xr) + 0.5f * (fbL + fbR) * (float) st.feedback * 0.5f);
            float wl = 0.0f, wr = 0.0f;
            const double d = (0.3 + 4.0 * st.depth) * 0.001 * fs;
            for (int v = 0; v < st.voices; ++v)
            {
                // Each voice: its own LFO phase and a slightly different base delay.
                const double ph = phase + (double) v / st.voices;
                const double base = (st.delayMs * (1.0 + 0.12 * v)) * 0.001 * fs;
                const float y = lines[0].read (1.0 + base + d * (0.5 + 0.5 * std::sin (twoPi * ph)));
                const double pan = st.voices == 1 ? 0.0 : st.width * (2.0 * v / (st.voices - 1) - 1.0);
                wl += y * (float) std::sqrt (0.5 * (1.0 - pan));
                wr += y * (float) std::sqrt (0.5 * (1.0 + pan));
            }
            const float norm = 1.0f / std::sqrt ((float) st.voices);
            fbL = lpL.process (wl * norm);
            fbR = lpR.process (wr * norm);
            l = xl + m * 0.9f * fbL;
            r = xr + m * 0.9f * fbR;
        }
        else if (st.type == flanger)
        {
            const double off = gs::pi * st.width;   // stereo: the sides sweep in opposite directions
            const double lfoL = 0.5 + 0.5 * std::sin (twoPi * phase), lfoR = 0.5 + 0.5 * std::sin (twoPi * phase + off);
            const double span = (0.3 + 6.0 * st.depth) * 0.001 * fs;
            lines[0].push (xl + fbL * (float) st.feedback);
            lines[1].push (xr + fbR * (float) st.feedback);
            fbL = lpL.process (lines[0].read (1.0 + 0.0003 * fs + span * lfoL));
            fbR = lpR.process (lines[1].read (1.0 + 0.0003 * fs + span * lfoR));
            l = (xl + m * fbL) / (1.0f + 0.5f * m);
            r = (xr + m * fbR) / (1.0f + 0.5f * m);
        }
        else
        {
            const double off = gs::pi * st.width;
            auto stage = [&] (int ch, float in, double lfo)
            {
                const double f = 200.0 * std::pow (1.0 + 20.0 * st.depth, lfo);
                const double t = std::tan (gs::pi * std::min (f, 0.45 * fs) / fs);
                const float c = (float) ((t - 1.0) / (t + 1.0));
                float v = in + (ch == 0 ? fbL : fbR) * (float) st.feedback;
                for (auto& s : apState[(size_t) ch])
                {
                    const float y = c * v + s;
                    s = v - c * y;
                    v = y;
                }
                (ch == 0 ? fbL : fbR) = v;
                return v;
            };
            const float wl = stage (0, xl, 0.5 + 0.5 * std::sin (twoPi * phase));
            const float wr = stage (1, xr, 0.5 + 0.5 * std::sin (twoPi * phase + off));
            l = xl * (1.0f - 0.5f * m) + 0.5f * m * lpL.process (wl);
            r = xr * (1.0f - 0.5f * m) + 0.5f * m * lpR.process (wr);
        }
    }

private:
    double fs = 48000.0, phase = 0.0, lastCut = -1.0;
    Settings st;
    std::array<gs::DelayLine, 2> lines;
    float fbL = 0.0f, fbR = 0.0f;
    std::array<std::array<float, 6>, 2> apState {};
    Biquad lpL, lpR;
};
// Width tools: micro-shift (tiny opposite pitch shifts + short delays per side),
// Haas delay and a final mid/side width.
class WidthTools
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        shiftL.prepare (fs, 40.0);
        shiftR.prepare (fs, 40.0);
        shiftL.setRatio (std::pow (2.0, 9.0 / 1200.0));
        shiftR.setRatio (std::pow (2.0, -9.0 / 1200.0));
        dL.allocate ((int) (0.05 * fs));
        dR.allocate ((int) (0.05 * fs));
        hpL.setHighPass (fs, 200.0, 0.7071);
        hpR.setHighPass (fs, 200.0, 0.7071);
    }

    void set (double microshiftIn, double haasMs, double widthIn)
    {
        microshift = microshiftIn;
        haas = haasMs * 0.001 * fs;
        width = widthIn;
    }

    // Adds the micro-shift voices to l/r (from the mono voice x) and applies Haas.
    inline void process (float x, float& l, float& r) noexcept
    {
        dL.push (x);
        dR.push (r);
        if (microshift > 0.001)
        {
            const float a = hpL.process (shiftL.process (dL.read (1.0 + 0.007 * fs)));
            const float b = hpR.process (shiftR.process (dL.read (1.0 + 0.011 * fs)));
            l += (float) (0.6 * microshift) * a;
            r += (float) (0.6 * microshift) * b;
        }
        if (haas > 0.5) r = dR.read (1.0 + haas);
    }

    // Final mid/side width on the complete stereo output.
    inline void applyWidth (float& l, float& r) const noexcept
    {
        const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * (float) width;
        l = mid + side;
        r = mid - side;
    }

private:
    double fs = 48000.0, microshift = 0.0, haas = 0.0, width = 1.0;
    GrainShifter shiftL, shiftR;
    gs::DelayLine dL, dR;
    Biquad hpL, hpR;
};

// FAN: the "singing into a fan" effect. Rotating blades chop the voice at the
// blade rate (soft tremolo up to hard chopping), with a small Doppler wobble
// and a phasey whoosh; left and right can be offset for a spinning image.
// Speed changes glide with inertia, so automating the speed spins the fan up or down.
class Fan
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        dL.allocate ((int) (0.01 * fs));
        dR.allocate ((int) (0.01 * fs));
        phase = 0.0;
        speed = -1.0;
    }

    void set (double amountIn, double speedHz, double shapeIn, double wobbleIn, double inertiaSec, double stereoIn)
    {
        amount = std::clamp (amountIn, 0.0, 1.0);
        targetSpeed = std::max (0.05, speedHz);
        if (speed < 0.0) speed = targetSpeed;
        shape = shapeIn; wobble = wobbleIn; stereo = stereoIn;
        inertiaCoef = inertiaSec > 0.001 ? gs::timeCoef (inertiaSec / 3.0, fs) : 0.0;
    }

    inline void process (float& l, float& r) noexcept
    {
        speed = targetSpeed + (speed - targetSpeed) * inertiaCoef;
        phase += speed / fs;
        if (phase >= 1.0) phase -= 1.0;
        dL.push (l);
        dR.push (r);
        if (amount <= 0.001) return;

        l = blade (phase, dL, l);
        r = blade (phase + 0.5 * stereo, dR, r);
    }

private:
    inline float blade (double ph, gs::DelayLine& line, float dry) const noexcept
    {
        const double c = std::cos (2.0 * gs::pi * ph);
        // Shape: 0 = smooth sine tremolo, 1 = hard chop (steep sigmoid of the cosine).
        const double k = 1.0 + 30.0 * shape * shape;
        const double open = 0.5 + 0.5 * std::tanh (c * k) / std::tanh (k);
        // Makeup keeps the chopped voice about as loud as the dry one.
        const double makeup = 1.0 / (1.0 - 0.4 * amount);
        const double gain = (1.0 - amount * 0.95 * (1.0 - open)) * makeup;
        // Doppler wobble: the delay swings with the blades.
        const double delay = (1.0 + wobble * 1.5 * (0.5 + 0.5 * c)) * 0.001 * fs;
        const float moved = line.read (1.0 + delay);
        const float v = dry + (float) (wobble * amount) * (moved - dry);
        return (float) (v * gain);
    }

    double fs = 48000.0, phase = 0.0, speed = -1.0, targetSpeed = 12.0, inertiaCoef = 0.0;
    double amount = 0.0, shape = 0.5, wobble = 0.4, stereo = 0.3;
    gs::DelayLine dL, dR;
};
// Double: 2 or 4 copies of the voice, each slightly late, slightly detuned and
// drifting in time, panned out. Tightness = how exactly the copies follow the lead.
class DoublerPro
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        line.allocate ((int) (fs * 0.08));
        for (size_t i = 0; i < 4; ++i)
        {
            shifters[i].prepare (fs, 35.0);
            hp[i].setHighPass (fs, 180.0, 0.7071);
            lp[i].setLowPass (fs, 9000.0, 0.7071);
        }
        phase = 0.0;
    }

    void set (double amountIn, int voicesIn, double spreadIn, double delayMsIn, double detuneCents, double tightIn)
    {
        amount = amountIn; voices = voicesIn; spread = spreadIn; delayMs = delayMsIn; tight = tightIn;
        static constexpr double sign[4] = { 1.0, -1.0, 0.6, -0.6 };
        for (size_t i = 0; i < 4; ++i) shifters[i].setRatio (std::pow (2.0, sign[i] * detuneCents / 1200.0));
    }

    inline void process (float x, float& outL, float& outR) noexcept
    {
        line.push (x);
        phase += 1.0 / fs;
        outL = outR = 0.0f;
        if (amount <= 0.001) return;
        static constexpr double rates[4] = { 0.37, 0.29, 0.23, 0.31 }, offs[4] = { 1.0, 1.45, 0.75, 1.2 };
        static constexpr double pans[4] = { -1.0, 1.0, -0.55, 0.55 };
        const double drift = (1.0 - tight) * 3.0;   // ms of timing looseness
        for (int v = 0; v < voices; ++v)
        {
            const double d = (delayMs * offs[v] + drift * std::sin (2.0 * gs::pi * rates[v] * phase + v)) * 0.001 * fs;
            float y = shifters[(size_t) v].process (line.read (1.0 + std::max (8.0, d)));
            y = lp[(size_t) v].process (hp[(size_t) v].process (y));
            const double pan = pans[v] * spread;
            outL += y * (float) std::sqrt (0.5 * (1.0 - pan));
            outR += y * (float) std::sqrt (0.5 * (1.0 + pan));
        }
        const float g = (float) (amount * 0.7 / std::sqrt ((double) voices / 2.0));
        outL *= g;
        outR *= g;
    }

private:
    double fs = 48000.0, phase = 0.0, amount = 0.0, spread = 1.0, delayMs = 16.0, tight = 0.5;
    int voices = 2;
    gs::DelayLine line;
    std::array<GrainShifter, 4> shifters;
    std::array<Biquad, 4> hp, lp;
};

// Stereo imager for the finished stereo vocal (voice + effects):
//  - Stereoize makes a mono voice wide by adding a decorrelated side signal.
//    L = M + S, R = M - S, so the mono sum is unchanged: no phase problems in mono.
//    Natural: all-pass decorrelation. Wide: short comb. Haas: short delay.
//  - Three-band width (low / mid / high) on the side signal.
//  - Mono bass: the side signal is removed below the chosen frequency.
//  - Pan / balance.
class StereoImager
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        static constexpr double apMs[4] = { 2.3, 3.7, 5.3, 7.1 };
        for (size_t i = 0; i < 4; ++i) { diff[i].line.allocate ((int) (0.01 * fs)); diff[i].delay = apMs[i] * 0.001 * fs; }
        comb.allocate ((int) (0.03 * fs));
        bpLow.setHighPass (fs, 250.0, 0.7071);
        bpHigh.setLowPass (fs, std::min (10000.0, 0.45 * fs), 0.7071);
        lowX.reset(); highX.reset(); allpass.reset();
        monoFreq = -1.0;
        corrLR = corrLL = corrRR = 0.0;
        corrCoef = gs::timeCoef (0.3, fs);
    }

    struct Settings
    {
        double stereoize = 0.0;
        int mode = 0;   // natural, wide, haas
        double lowWidth = 1.0, midWidth = 1.0, highWidth = 1.0, xLow = 300.0, xHigh = 4000.0, monoBass = 120.0, pan = 0.0;
        bool on = true;
    };

    void set (const Settings& s)
    {
        st = s;
        lowX.set (fs, s.xLow);
        highX.set (fs, std::max (s.xHigh, s.xLow * 1.5));
        allpass.set (fs, std::max (s.xHigh, s.xLow * 1.5));
        if (s.monoBass != monoFreq)
        {
            monoFreq = s.monoBass;
            mono1.setHighPass (fs, std::max (20.0, s.monoBass), 0.7071);
            mono2.setHighPass (fs, std::max (20.0, s.monoBass), 0.7071);
        }
    }

    inline void process (float& l, float& r) noexcept
    {
        if (st.on)
        {
            float mid = 0.5f * (l + r), side = 0.5f * (l - r);

            // Stereoize: a decorrelated copy of the mid becomes extra side signal.
            float d = bpHigh.process (bpLow.process (mid));
            comb.push (d);
            if (st.mode == 0)
            {
                for (auto& ap : diff)
                {
                    const float z = ap.line.read (ap.delay);
                    const float v = d - 0.6f * z;
                    ap.line.push (v);
                    d = z + 0.6f * v;
                }
            }
            else
                d = comb.read (1.0 + (st.mode == 1 ? 0.012 : 0.018) * fs);
            side += (float) (st.stereoize * (st.mode == 0 ? 0.9 : 0.6)) * d;

            // Three-band width on the side, then mono bass.
            float lo, rest, mi, hi, apL, apH;
            lowX.split (side, lo, rest);
            highX.split (rest, mi, hi);
            allpass.split (lo, apL, apH);
            side = (float) (st.lowWidth * (apL + apH) + st.midWidth * mi + st.highWidth * hi);
            side = mono2.process (mono1.process (side));

            l = mid + side;
            r = mid - side;
            // Balance: turning towards one side lowers the other side.
            const double p = std::clamp (st.pan, -1.0, 1.0);
            if (p > 0.0) l *= (float) (1.0 - p);
            if (p < 0.0) r *= (float) (1.0 + p);
        }

        // Correlation: +1 = mono, 0 = wide, below 0 = phase problems in mono.
        corrLR = corrCoef * corrLR + (1.0 - corrCoef) * (double) l * r;
        corrLL = corrCoef * corrLL + (1.0 - corrCoef) * (double) l * l;
        corrRR = corrCoef * corrRR + (1.0 - corrCoef) * (double) r * r;
    }

    float getCorrelation() const noexcept
    {
        const double den = std::sqrt (corrLL * corrRR);
        return den > 1.0e-10 ? (float) std::clamp (corrLR / den, -1.0, 1.0) : 1.0f;
    }

private:
    struct Diffuser { gs::DelayLine line; double delay = 1.0; };
    double fs = 48000.0, monoFreq = -1.0, corrLR = 0.0, corrLL = 0.0, corrRR = 0.0, corrCoef = 0.0;
    Settings st;
    std::array<Diffuser, 4> diff;
    gs::DelayLine comb;
    Biquad bpLow, bpHigh, mono1, mono2;
    Crossover lowX, highX, allpass;
};
} // namespace vs