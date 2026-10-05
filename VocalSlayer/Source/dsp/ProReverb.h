#pragma once

#include "GrainShifter.h"
#include "dsp/Biquad.h"
#include <algorithm>
#include <array>
#include <vector>

namespace vs
{
using gs::Biquad;

// Pro reverb: early reflections + input diffusion + 8-line feedback delay
// network with two-band decay (bass multiply / high damping), modulation,
// freeze, and per-algorithm extras (shimmer, gate, reverse).
class ProReverb
{
public:
    enum Algo { plate = 0, room, hall, chamber, ambience, shimmer, gated, reversed };

    struct Settings
    {
        int algo = plate;
        double preDelayMs = 40.0, decay = 1.6, size = 0.6, early = 0.3, diffusion = 0.7, damping = 0.5;
        double bassMult = 1.0, bassX = 300.0, modRate = 0.7, modDepth = 0.3;
        double lowCut = 300.0, highCut = 9000.0, width = 1.0, shimmerSemis = 12.0, gateMs = 300.0;
        bool freeze = false;
    };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        predelay.allocate ((int) (0.3 * fs));
        erLine.allocate ((int) (0.2 * fs));
        for (auto& l : lines) l.allocate ((int) (0.2 * fs));
        for (auto& d : diffusers) { d.line.allocate ((int) (0.02 * fs)); d.delay = 0.005 * fs; d.g = 0.6f; }
        shifter.prepare (fs, 70.0);
        shimmerHp.setHighPass (fs, 500.0, 0.7071);
        for (auto* b : { &revL, &revR, &playL, &playR }) b->assign ((size_t) (1.6 * fs), 0.0f);
        revPos = 0;
        revLen = (int) (0.5 * fs);
        gateGain = 0.0; gateEnv = 0.0; gateHold = 0;
        phases.fill (0.0);
        for (auto& s : lowState) s = 0.0f;
        shimmerFb = 0.0f;
        configured = false;
        makeEarlyPattern();
    }

    void set (const Settings& s)
    {
        const bool structural = ! configured || s.algo != st.algo || s.size != st.size || s.diffusion != st.diffusion;
        const bool decayChanged = structural || s.decay != st.decay || s.damping != st.damping || s.bassMult != st.bassMult
                               || s.freeze != st.freeze;
        const bool filters = ! configured || s.lowCut != st.lowCut || s.highCut != st.highCut || s.bassX != st.bassX;
        st = s;
        configured = true;

        if (structural)
        {
            static constexpr double lineScale[] = { 0.9, 0.45, 1.6, 0.8, 0.35, 1.6, 0.9, 1.6 };
            static constexpr double baseMs[8] = { 11.3, 13.9, 16.7, 19.1, 23.3, 26.9, 31.7, 37.1 };
            const double scale = lineScale[std::clamp (s.algo, 0, 7)] * (0.5 + s.size);
            for (int i = 0; i < 8; ++i) length[(size_t) i] = baseMs[i] * scale * 0.001 * fs;
            static constexpr double apMs[4] = { 3.1, 4.7, 7.3, 9.9 };
            const float g = (float) (0.3 + 0.45 * s.diffusion);
            for (size_t i = 0; i < 4; ++i) { diffusers[i].delay = apMs[i] * (0.6 + 0.8 * s.size) * 0.001 * fs; diffusers[i].g = g; }
            static constexpr double erSpanMs[] = { 0.0, 35.0, 80.0, 55.0, 28.0, 80.0, 40.0, 80.0 };
            erSpan = erSpanMs[std::clamp (s.algo, 0, 7)] * (0.5 + s.size) * 0.001 * fs;
        }
        if (decayChanged)
        {
            const double t60Low = std::max (0.05, s.decay * s.bassMult);
            const double t60High = std::max (0.05, s.decay * (1.0 - 0.85 * s.damping) * (s.algo == chamber ? 0.8 : 1.0));
            for (size_t i = 0; i < 8; ++i)
            {
                gLow[i] = s.freeze ? 1.0f : (float) std::pow (10.0, -3.0 * length[i] / (t60Low * fs));
                gHigh[i] = s.freeze ? 1.0f : (float) std::pow (10.0, -3.0 * length[i] / (t60High * fs));
            }
        }
        if (filters)
        {
            inHp.setHighPass (fs, s.lowCut, 0.7071);
            inLp.setLowPass (fs, std::min (s.highCut, 0.45 * fs), 0.7071);
            bassCoef = (float) std::exp (-2.0 * gs::pi * s.bassX / fs);
        }
        preSamples = std::clamp (s.preDelayMs * 0.001 * fs, 1.0, (double) predelay.maxDelay() - 2.0);
        shifter.setRatio (std::pow (2.0, s.shimmerSemis / 12.0));
        nextRevLen = (int) std::clamp (s.decay * 0.5 * fs, 0.3 * fs, 1.5 * fs);
    }

    inline void process (float in, float& outL, float& outR) noexcept
    {
        const float dry = st.freeze ? 0.0f : in;
        float x = inLp.process (inHp.process (dry));
        predelay.push (x);
        x = predelay.read (1.0 + preSamples);

        // Early reflections from a sparse multi-tap pattern.
        erLine.push (x);
        float erL = 0.0f, erR = 0.0f;
        if (erSpan > 1.0)
            for (size_t i = 0; i < taps; ++i)
            {
                const float v = erLine.read (1.0 + tapTime[i] * erSpan) * tapGain[i];
                (i % 2 == 0 ? erL : erR) += v;
            }

        // Diffusion, then the tank (fed by the reflections too for density).
        float d = x + 0.3f * (erL + erR) + shimmerFb;
        for (auto& ap : diffusers)
        {
            const float z = ap.line.read (ap.delay);
            const float v = d - ap.g * z;
            ap.line.push (v);
            d = z + ap.g * v;
        }

        std::array<float, 8> o;
        float sum = 0.0f;
        const double depth = st.modDepth * 0.6 * 0.001 * fs;
        for (size_t i = 0; i < 8; ++i)
        {
            phases[i] += st.modRate * (0.8 + 0.06 * (double) i) / fs;
            if (phases[i] >= 1.0) phases[i] -= 1.0;
            const float v = lines[i].read (length[i] + depth * std::sin (2.0 * gs::pi * phases[i]));
            // Two-band decay: lows and highs die away at their own rate.
            lowState[i] = v + bassCoef * (lowState[i] - v);
            o[i] = gLow[i] * lowState[i] + gHigh[i] * (v - lowState[i]);
            sum += o[i];
        }
        const float h = sum * 0.25f;
        static constexpr float inSign[8] = { 1, -1, 1, -1, 1, 1, -1, -1 };
        static constexpr float outSign[8] = { 1, 1, -1, 1, 1, -1, -1, -1 };
        float lateL = 0.0f, lateR = 0.0f;
        for (size_t i = 0; i < 8; ++i)
        {
            lines[i].push (o[i] - h + d * inSign[i]);
            if (i % 2 == 0) lateL += o[i] * outSign[i];
            else            lateR += o[i] * outSign[i];
        }
        lateL *= 0.35f;
        lateR *= 0.35f;

        if (st.algo == shimmer)   // octave-up (or any interval) feedback, high-passed
            shimmerFb = shimmerHp.process (shifter.process (0.5f * (lateL + lateR))) * 0.45f;
        else
            shimmerFb = 0.0f;

        const float erLevel = (float) st.early * (st.algo == plate ? 0.0f : 1.0f);
        const float lateLevel = st.algo == ambience ? 0.45f : 1.0f;
        float l = erL * erLevel * 0.5f + lateL * lateLevel;
        float r = erR * erLevel * 0.5f + lateR * lateLevel;

        if (st.algo == gated)
        {
            const double a = std::abs ((double) in);
            gateEnv = a > gateEnv ? a : 0.999 * gateEnv;
            if (gateEnv > 0.01) gateHold = (int) (st.gateMs * 0.001 * fs);
            const double target = gateHold > 0 ? 1.0 : 0.0;
            if (gateHold > 0) --gateHold;
            gateGain += (target - gateGain) * (target > gateGain ? 0.01 : 0.0015);
            l *= (float) gateGain;
            r *= (float) gateGain;
        }
        else if (st.algo == reversed)
        {
            revL[(size_t) revPos] = l;
            revR[(size_t) revPos] = r;
            const int back = revLen - 1 - revPos;
            const float w = std::min (1.0f, std::min ((float) revPos, (float) back) / (float) (0.005 * fs));
            l = playL[(size_t) back] * w * 1.5f;
            r = playR[(size_t) back] * w * 1.5f;
            if (++revPos >= revLen)
            {
                std::swap (revL, playL);
                std::swap (revR, playR);
                revPos = 0;
                revLen = nextRevLen;
            }
        }

        const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * (float) st.width;
        outL = mid + side;
        outR = mid - side;
    }

private:
    void makeEarlyPattern()
    {
        // Fixed pseudo-random reflection pattern (times 0..1 of the span, decaying gains).
        uint32_t seed = 12345;
        auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (double) (seed >> 8) / 16777216.0; };
        for (size_t i = 0; i < taps; ++i)
        {
            tapTime[i] = 0.05 + 0.95 * ((double) i + rnd()) / (double) taps;
            tapGain[i] = (float) (std::pow (0.85, (double) i) * (rnd() > 0.5 ? 1.0 : -1.0) * 0.6);
        }
    }

    static constexpr size_t taps = 12;
    double fs = 48000.0, preSamples = 1.0, erSpan = 0.0;
    Settings st;
    bool configured = false;
    gs::DelayLine predelay, erLine;
    std::array<gs::DelayLine, 8> lines;
    struct Diffuser { gs::DelayLine line; double delay = 1.0; float g = 0.6f; };   // pre-allocated, retuned without allocation
    std::array<Diffuser, 4> diffusers;
    std::array<double, 8> length {}, phases {};
    std::array<float, 8> gLow {}, gHigh {}, lowState {};
    float bassCoef = 0.9f, shimmerFb = 0.0f;
    std::array<double, taps> tapTime {};
    std::array<float, taps> tapGain {};
    Biquad inHp, inLp, shimmerHp;
    GrainShifter shifter;
    std::vector<float> revL, revR, playL, playR;
    int revPos = 0, revLen = 24000, nextRevLen = 24000;
    double gateGain = 0.0, gateEnv = 0.0;
    int gateHold = 0;
};
} // namespace vs
