#pragma once

#include "GrainShifter.h"
#include "dsp/Biquad.h"
#include <algorithm>
#include <array>
#include <vector>

namespace vs
{
using gs::Biquad;

// Pro delay: four styles (Digital, Tape, Analog, Lo-Fi), four modes (Mono,
// Stereo, Ping-Pong, Reverse), filters, drive, wow & flutter, diffusion,
// modulation, pitch-shifted repeats, freeze and width.
class ProDelay
{
public:
    enum Style { digital = 0, tape, analog, lofi };
    enum Mode { mono = 0, stereo, pingPong, reverse, rhythm };

    struct Settings
    {
        int style = tape, mode = pingPong;
        double timeL = 0.25, timeR = 0.375;   // seconds
        double feedback = 0.35, lowCut = 300.0, highCut = 6000.0;
        double drive = 0.1, wow = 0.15, diffusion = 0.0, mod = 0.1, pitchSemis = 0.0, width = 1.0;
        bool freeze = false;
        int pattern = 0;            // rhythm mode pattern
        double beatSeconds = 0.5;   // for rhythm mode
    };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& c : ch)
        {
            c.line.allocate ((int) (fs * 4.2));
            c.shifter.prepare (fs, 50.0);
            c.revBuf.assign ((size_t) (fs * 2.1), 0.0f);
            c.revOut.assign ((size_t) (fs * 2.1), 0.0f);
            for (auto& ap : c.diffusers) ap = {};
            c.current = -1.0;
        }
        static constexpr double apMs[2] = { 7.3, 11.9 };
        for (auto& c : ch)
            for (size_t i = 0; i < 2; ++i) c.diffusers[i].prepare (fs, apMs[i], 0.6f);
        phase = 0.0;
        drift = 0.0;
        st.style = -1;
        lcFreq = hcFreq = -1.0;
    }

    void set (const Settings& s)
    {
        const bool voicingChanged = s.style != st.style || s.lowCut != lcFreq || s.highCut != hcFreq;
        st = s;
        if (voicingChanged)
        {
            lcFreq = s.lowCut;
            hcFreq = s.highCut;
            double lc = s.lowCut, hc = std::min (s.highCut, 0.45 * fs);
            if (s.style == analog) hc *= 0.6;
            if (s.style == lofi) { lc = std::max (lc, 400.0); hc = std::min (hc, 3000.0); }
            for (auto& c : ch)
            {
                c.hp.setHighPass (fs, lc, 0.7071);
                c.lp.setLowPass (fs, hc, 0.7071);
                c.lp2.setLowPass (fs, s.style == tape || s.style == analog ? hc : std::min (0.45 * fs, 20000.0), 0.7071);
            }
        }
        for (auto& c : ch)
        {
            c.target = std::clamp ((&c == &ch[0] ? s.timeL : s.timeR) * fs, 16.0, (double) c.line.maxDelay() - 4.0);
            if (c.current < 0.0) c.current = c.target;
            c.shifter.setRatio (std::pow (2.0, s.pitchSemis / 12.0));
        }
    }

    inline void process (float in, float& outL, float& outR) noexcept
    {
        // Wow (slow) and flutter (fast) for tape; gentle chorus-like modulation for all.
        phase += 1.0 / fs;
        drift += (0.2 * (std::sin (2.0 * gs::pi * 0.13 * phase) + std::sin (2.0 * gs::pi * 0.071 * phase)) - drift) * 0.0005;
        const double wowAmt = st.style == digital ? 0.0 : st.wow;
        const double wobble = wowAmt * (2.5 * std::sin (2.0 * gs::pi * 0.55 * phase) + 0.25 * std::sin (2.0 * gs::pi * 6.1 * phase) + 2.0 * drift)
                            + st.mod * 1.5 * std::sin (2.0 * gs::pi * 0.9 * phase);
        const double modSamples = wobble * 0.001 * fs;

        const float x = st.freeze ? 0.0f : in;
        const float fb = st.freeze ? 1.0f : (float) std::min (st.feedback, 1.0);

        std::array<float, 2> tapOut {};
        for (size_t i = 0; i < 2; ++i)
        {
            auto& c = ch[i];
            c.current += (c.target - c.current) * 0.0005;   // glide on time changes
            const double m = i == 0 ? modSamples : -modSamples;
            tapOut[i] = c.line.read (1.0 + std::max (8.0, c.current + m));
        }

        // Feedback processing per channel.
        auto voice = [&] (Channel& c, float v)
        {
            if (st.freeze) return v;
            v = c.lp2.process (c.lp.process (c.hp.process (v)));
            if (st.drive > 0.001)   // unity gain for small signals, so feedback stays stable
            {
                const double k = 1.0 + 4.0 * st.drive;
                v = (float) (std::tanh (v * k) / k);
            }
            if (st.style == lofi) v = std::round (v * 128.0f) / 128.0f;
            if (st.diffusion > 0.001)
            {
                float d = v;
                for (auto& ap : c.diffusers) d = ap.process (d);
                v = v + (float) st.diffusion * (d - v);
            }
            return c.shifter.process (v);
        };

        const float l = tapOut[0], r = tapOut[1];
        if (st.mode == rhythm)
        {
            // Multi-tap pattern read from one line; the whole pattern repeats via feedback.
            const auto& p = patterns[(size_t) std::clamp (st.pattern, 0, 4)];
            const double maxD = (double) ch[0].line.maxDelay() - 4.0;
            float sl = 0.0f, sr = 0.0f;
            for (const auto& tap : p.taps)
            {
                if (tap.gain <= 0.0f) continue;
                const float v = ch[0].line.read (1.0 + std::min (maxD, tap.beats * st.beatSeconds * fs + modSamples)) * tap.gain;
                sl += v * (float) std::sqrt (0.5 * (1.0 - tap.pan));
                sr += v * (float) std::sqrt (0.5 * (1.0 + tap.pan));
            }
            const float loop = ch[0].line.read (1.0 + std::min (maxD, p.length * st.beatSeconds * fs));
            ch[0].line.push (x + voice (ch[0], loop) * fb * 0.8f);
            ch[1].line.push (0.0f);
            outL = sl;
            outR = sr;
        }
        else switch (st.mode)
        {
            case mono:
            {
                const float y = voice (ch[0], l);
                ch[0].line.push (x + y * fb);
                ch[1].line.push (x + y * fb);
                outL = outR = l;
                break;
            }
            case stereo:
                ch[0].line.push (x + voice (ch[0], l) * fb);
                ch[1].line.push (x + voice (ch[1], r) * fb);
                outL = l; outR = r;
                break;
            case reverse:
            {
                // Record each repeat and play it backwards (swelling repeats).
                ch[0].line.push (x + voice (ch[0], l) * fb);
                ch[1].line.push (x + voice (ch[1], r) * fb);
                outL = reversed (ch[0], l);
                outR = reversed (ch[1], r);
                break;
            }
            default:   // ping-pong: input feeds the left, repeats bounce across
                ch[0].line.push (x + voice (ch[0], r) * fb);
                ch[1].line.push (voice (ch[1], l) * fb);
                outL = l; outR = r;
                break;
        }

        // Width.
        const float mid = 0.5f * (outL + outR), side = 0.5f * (outL - outR) * (float) st.width;
        outL = mid + side;
        outR = mid - side;
    }

private:
    struct Channel
    {
        gs::DelayLine line;
        Biquad hp, lp, lp2;
        std::array<gs::AllPass, 2> diffusers;
        GrainShifter shifter;
        std::vector<float> revBuf, revOut;
        int revPos = 0, revLen = 1;
        double target = 1.0, current = -1.0;
    };

    // Segment reverser with short fades.
    float reversed (Channel& c, float v) noexcept
    {
        const int len = std::clamp ((int) c.current, 64, (int) c.revBuf.size() - 1);
        c.revBuf[(size_t) c.revPos] = v;
        const int back = c.revLen - 1 - c.revPos;
        const float fade = (float) std::min (1.0, std::min ((double) c.revPos, (double) back) / (0.004 * fs));
        const float out = back >= 0 ? c.revOut[(size_t) back] * fade : 0.0f;
        if (++c.revPos >= c.revLen)
        {
            std::swap (c.revBuf, c.revOut);
            c.revPos = 0;
            c.revLen = len;
        }
        return out;
    }

    struct Tap { double beats; float gain; double pan; };
    struct Pattern { double length; std::array<Tap, 6> taps; };
    static constexpr std::array<Pattern, 5> patterns { {
        { 2.0, { { { 0.75, 1.0f, -0.6 }, { 1.0, 0.7f, 0.6 }, { 1.75, 0.5f, -0.4 }, { 2.0, 0.35f, 0.4 }, { 0, 0, 0 }, { 0, 0, 0 } } } },            // gallop
        { 2.0, { { { 1.0 / 3.0, 1.0f, -0.7 }, { 2.0 / 3.0, 0.75f, 0.7 }, { 1.0, 0.55f, -0.4 }, { 4.0 / 3.0, 0.4f, 0.4 }, { 5.0 / 3.0, 0.3f, 0.0 }, { 0, 0, 0 } } } },   // triplet bounce
        { 4.0, { { { 0.75, 1.0f, -0.5 }, { 1.5, 0.7f, 0.5 }, { 2.5, 0.5f, -0.3 }, { 3.25, 0.35f, 0.3 }, { 0, 0, 0 }, { 0, 0, 0 } } } },           // syncopated
        { 1.0, { { { 0.125, 0.9f, -0.8 }, { 0.25, 0.8f, 0.8 }, { 0.375, 0.7f, -0.6 }, { 0.5, 0.6f, 0.6 }, { 0.625, 0.5f, -0.4 }, { 0.75, 0.4f, 0.4 } } } },   // stutter taps
        { 4.0, { { { 0.5, 1.0f, 0.0 }, { 1.0, 0.8f, -0.5 }, { 1.5, 0.64f, 0.5 }, { 2.0, 0.5f, -0.8 }, { 2.5, 0.4f, 0.8 }, { 3.0, 0.32f, 0.0 } } } },  // cascade
    } };

    double fs = 48000.0, phase = 0.0, drift = 0.0, lcFreq = -1.0, hcFreq = -1.0;
    Settings st;
    std::array<Channel, 2> ch;
};
} // namespace vs
