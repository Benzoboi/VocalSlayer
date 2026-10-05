#pragma once

#include "VocalFx.h"
#include <array>
#include <vector>

namespace vs
{
// STUTTER: tempo-synced beat effects. On beats chosen by the amount (higher =
// more beats), a slice at the start of the beat is captured and then
//   Repeat  - repeated for the rest of the beat,
//   Gate    - the live signal is chopped on and off at the slice rate,
//   Reverse - repeated backwards.
// Variation randomly doubles or halves the slice on some beats. Deterministic
// per beat, so a loop stutters the same way every time.
class Stutter
{
public:
    enum Mode { repeat = 0, gate, reverse };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        bufL.assign ((size_t) (fs * 2.5), 0.0f);
        bufR.assign ((size_t) (fs * 2.5), 0.0f);
        currentBeat = -1;
        active = false;
        mix = 0.0f;
        freePpq = 0.0;
        fade = std::max (8, (int) (0.003 * fs));
    }

    void setParams (double amountIn, int rateIndex, double bpmIn, int modeIn = repeat, double wetIn = 1.0, double variationIn = 0.0)
    {
        amount = std::clamp (amountIn, 0.0, 1.0);
        static constexpr double beats[] = { 1.0, 0.5, 0.25, 0.125 };
        sliceBeats = beats[std::clamp (rateIndex, 0, 3)];
        bpm = std::clamp (bpmIn, 30.0, 300.0);
        mode = modeIn;
        wet = (float) std::clamp (wetIn, 0.0, 1.0);
        variation = std::clamp (variationIn, 0.0, 1.0);
    }

    void startBlock (double ppq, bool playing) noexcept { position = playing ? ppq : freePpq; }

    inline void process (float& l, float& r) noexcept
    {
        const double step = bpm / 60.0 / fs;
        const auto beat = (int64_t) std::floor (position);
        position += step;
        freePpq = position;

        if (beat != currentBeat)
        {
            currentBeat = beat;
            const double h = hash ((double) beat * 12.9898), h2 = hash ((double) beat * 78.233);
            active = amount > 0.0 && h < amount;
            double beats = sliceBeats;
            if (h2 < variation) beats *= h2 < variation * 0.5 ? 0.5 : 2.0;
            sliceLen = std::clamp ((int) (beats * 60.0 / bpm * fs), 16, (int) bufL.size() - 1);
            recPos = playPos = 0;
        }

        const float targetMix = active ? wet : 0.0f;
        mix += (targetMix - mix) / (float) fade;
        if (mix <= 0.0001f && ! active) return;

        float outL = l, outR = r;
        if (mode == gate)
        {
            const int p = (int) ((position - (double) currentBeat) * 60.0 / bpm * fs) % sliceLen;
            const float open = p < sliceLen / 2 ? 1.0f : 0.0f;
            gateGain += (open - gateGain) * 0.02f;   // short ramp, no clicks
            outL = l * gateGain;
            outR = r * gateGain;
        }
        else if (recPos < sliceLen)
        {
            bufL[(size_t) recPos] = l;
            bufR[(size_t) recPos] = r;
            ++recPos;
        }
        else if (active)
        {
            int p = playPos % sliceLen;
            if (mode == reverse) p = sliceLen - 1 - p;
            // Short fades at the slice edges avoid clicks at each repeat.
            const float w = std::min (1.0f, std::min ((float) p, (float) (sliceLen - 1 - p)) / (float) fade);
            outL = bufL[(size_t) p] * w;
            outR = bufR[(size_t) p] * w;
            ++playPos;
        }
        l = l * (1.0f - mix) + outL * mix;
        r = r * (1.0f - mix) + outR * mix;
    }

private:
    static double hash (double v) { const double h = std::sin (v) * 43758.5453; return h - std::floor (h); }

    double fs = 48000.0, amount = 0.0, sliceBeats = 0.25, bpm = 120.0, position = 0.0, freePpq = 0.0, variation = 0.0;
    std::vector<float> bufL, bufR;
    int64_t currentBeat = -1;
    bool active = false;
    int sliceLen = 1, recPos = 0, playPos = 0, fade = 144, mode = repeat;
    float mix = 0.0f, wet = 1.0f, gateGain = 1.0f;
};

// FILTER with four types, a tempo-synced LFO and an envelope follower (auto-wah).
//  Sweep: left = dark low-pass, right = telephone band-pass, centre = open.
//  Low / High / Band Pass: the knob sets the cutoff from 20 Hz (left) to 20 kHz (right).
class FilterSweep
{
public:
    enum Type { sweep = 0, lowPass, highPass, bandPass };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& s : svf) s = {};
        env = 0.0;
        counter = 0;
        envAtt = gs::timeCoef (0.005, fs);
        envRel = gs::timeCoef (0.15, fs);
    }

    // value -1..1, resonance 0..1, lfoDepth 0..1, lfoBeats (LFO period), envAmount 0..1.
    void setParams (int typeIn, double valueIn, double resonance, double lfoDepthIn, double lfoBeatsIn, double envAmountIn, double bpmIn)
    {
        type = typeIn;
        value = std::clamp (valueIn, -1.0, 1.0);
        res = std::clamp (resonance, 0.0, 1.0);
        lfoDepth = lfoDepthIn;
        lfoBeats = lfoBeatsIn;
        envAmount = envAmountIn;
        bpm = std::clamp (bpmIn, 30.0, 300.0);
        active = type != sweep || std::abs (value) > 0.005 || lfoDepth > 0.001 || envAmount > 0.001;
    }

    // Host position at the start of the block (keeps the LFO locked to the song).
    void startBlock (double ppq, bool playing) noexcept { if (playing) position = ppq; }

    inline void process (float& l, float& r) noexcept
    {
        const double a = 0.5 * (std::abs ((double) l) + std::abs ((double) r));
        env = (a > env ? envAtt : envRel) * (env - a) + a;
        position += bpm / 60.0 / fs;
        if (! active) return;

        if (counter-- <= 0)   // recompute the filter every 16 samples (modulated cutoff)
        {
            counter = 15;
            const double lfo = std::sin (2.0 * gs::pi * position / std::max (0.0625, lfoBeats));
            const double envPos = std::clamp ((20.0 * std::log10 (env + 1.0e-9) + 40.0) / 34.0, 0.0, 1.0);
            const double mod = lfo * lfoDepth + envPos * envAmount;
            updateCoefficients (mod);
        }
        l = (float) runChain (0, l);
        r = (float) runChain (2, r);
    }

private:
    struct State { double ic1 = 0.0, ic2 = 0.0; };

    void updateCoefficients (double mod)
    {
        const double ny = 0.45 * fs;
        if (type == sweep)
        {
            const double v = std::clamp (value + mod, -1.0, 1.0);
            const double a = std::abs (v);
            if (v < 0.0) { lpHz = 20000.0 * std::pow (350.0 / 20000.0, a); hpHz = 20.0; }
            else         { lpHz = 20000.0 * std::pow (2600.0 / 20000.0, a); hpHz = 20.0 * std::pow (900.0 / 20.0, a); }
            q = 0.6 + (0.3 + 4.0 * res) * a;
        }
        else
        {
            const double pos = std::clamp (0.5 + 0.5 * value + 0.5 * mod, 0.0, 1.0);
            const double f = 20.0 * std::pow (1000.0, pos);
            lpHz = type == lowPass || type == bandPass ? f : 20000.0;
            hpHz = type == highPass || type == bandPass ? (type == bandPass ? f * 0.7 : f) : 20.0;
            if (type == bandPass) lpHz = f * 1.4;
            q = 0.7 + 6.0 * res;
        }
        gLp = std::tan (gs::pi * std::min (lpHz, ny) / fs);
        gHp = std::tan (gs::pi * std::min (hpHz, ny) / fs);
    }

    inline double runChain (int i, double x) noexcept { return run (i + 1, run (i, x, gLp, true), gHp, false); }

    // Topology-preserving-transform state-variable filter (Zavalishin).
    inline double run (int i, double x, double g, bool lowpass) noexcept
    {
        auto& s = svf[(size_t) i];
        const double k = 1.0 / q;
        const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double v3 = x - s.ic2;
        const double v1 = a1 * s.ic1 + a2 * v3;
        const double v2 = s.ic2 + a2 * s.ic1 + a3 * v3;
        s.ic1 = 2.0 * v1 - s.ic1;
        s.ic2 = 2.0 * v2 - s.ic2;
        return lowpass ? v2 : x - k * v1 - v2;
    }

    double fs = 48000.0, value = 0.0, res = 0.3, lfoDepth = 0.0, lfoBeats = 1.0, envAmount = 0.0, bpm = 120.0, position = 0.0;
    double lpHz = 20000.0, hpHz = 20.0, q = 0.75, gLp = 1.0, gHp = 0.001, env = 0.0, envAtt = 0.0, envRel = 0.0;
    int type = sweep, counter = 0;
    bool active = false;
    std::array<State, 4> svf {};
};

// REVERSE: reverse reverb. A big reverb is recorded in tempo-synced slices and
// each slice is played backwards, so the tail swells up into the next phrase.
class ReverseVerb
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        reverb.prepare (fs);
        reverb.configure (gs::Reverb::hall, 1.0);
        reverb.setPreDelayMs (10.0);
        const auto maxLen = (size_t) (fs * 4.2);
        for (auto* b : { &recL, &recR, &playL, &playR }) b->assign (maxLen, 0.0f);
        pos = 0;
        segLen = nextLen = (int) (0.5 * fs);
        fade = (int) (0.005 * fs);
    }

    // lengthBeats: slice length in beats; decaySec: reverb decay.
    void setParams (double amountIn, double bpm, double lengthBeats = 1.0, double decaySec = 2.5)
    {
        amount = std::clamp (amountIn, 0.0, 1.0);
        nextLen = (int) std::clamp (60.0 / std::clamp (bpm, 30.0, 300.0) * lengthBeats * fs, 0.2 * fs, 4.0 * fs);
        reverb.configure (gs::Reverb::hall, std::clamp (decaySec / 2.6, 0.2, 3.5));
    }

    inline void process (float send, float& l, float& r) noexcept
    {
        float rl = 0.0f, rr = 0.0f;
        reverb.process (send, rl, rr);
        recL[(size_t) pos] = rl;
        recR[(size_t) pos] = rr;

        const int back = segLen - 1 - pos;
        const float w = std::min (1.0f, std::min ((float) pos, (float) back) / (float) fade);
        l = playL[(size_t) back] * w * (float) (amount * 1.6);
        r = playR[(size_t) back] * w * (float) (amount * 1.6);

        if (++pos >= segLen)
        {
            std::swap (recL, playL);
            std::swap (recR, playR);
            pos = 0;
            segLen = nextLen;
        }
    }

private:
    double fs = 48000.0, amount = 0.0;
    gs::Reverb reverb;
    std::vector<float> recL, recR, playL, playR;
    int pos = 0, segLen = 24000, nextLen = 24000, fade = 240;
};
} // namespace vs
