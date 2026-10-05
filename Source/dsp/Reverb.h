#pragma once

#include "Biquad.h"
#include <algorithm>
#include <array>
#include <vector>

namespace gs
{
// Fractional delay line with linear interpolation.
class DelayLine
{
public:
    void allocate (int maxSamples)
    {
        buffer.assign ((size_t) maxSamples + 4, 0.0f);
        write = 0;
    }

    void clear() { std::fill (buffer.begin(), buffer.end(), 0.0f); }

    inline float read (double delaySamples) const noexcept
    {
        const int size = (int) buffer.size();
        double pos = (double) write - delaySamples;
        while (pos < 0.0) pos += size;
        const int i0 = (int) pos;
        const int i1 = (i0 + 1) % size;
        const float frac = (float) (pos - i0);
        return buffer[(size_t) i0] + frac * (buffer[(size_t) i1] - buffer[(size_t) i0]);
    }

    inline void push (float x) noexcept
    {
        buffer[(size_t) write] = x;
        if (++write >= (int) buffer.size()) write = 0;
    }

    int maxDelay() const noexcept { return (int) buffer.size() - 4; }

private:
    std::vector<float> buffer;
    int write = 0;
};

// Schroeder all-pass diffuser.
class AllPass
{
public:
    void prepare (double fs, double ms, float g)
    {
        line.allocate ((int) (fs * ms * 0.001) + 1);
        delay = fs * ms * 0.001;
        gain = g;
    }

    void clear() { line.clear(); }

    inline float process (float x) noexcept
    {
        const float d = line.read (delay);
        const float v = x - gain * d;
        line.push (v);
        return d + gain * v;
    }

private:
    DelayLine line;
    double delay = 1.0;
    float gain = 0.6f;
};

// 8-line feedback delay network with Householder mixing, per-line damping
// and slow delay modulation to avoid metallic ringing.
class Reverb
{
public:
    enum Type { room = 0, plate = 1, hall = 2 };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& l : lines) l.allocate ((int) (fs * 0.13));
        predelay.allocate ((int) (fs * 0.13));
        inHpf.setHighPass (fs, 350.0, 0.7071);
        type = -1;   // force a full reconfigure at the new sample rate
        configure (plate, 1.0);
        reset();
    }

    void reset()
    {
        for (auto& l : lines) l.clear();
        for (auto& d : damping) d.reset();
        for (auto& a : diffusers) a.clear();
        predelay.clear();
        inHpf.reset(); inLpf.reset();
        for (auto& p : phase) p = 0.0;
    }

    // decayScale multiplies the type's RT60.
    void configure (int newType, double decayScale)
    {
        struct Preset { double size, rt60, preMs, dampHz, inLpHz; float diffusion; };
        static constexpr Preset presets[] = {
            { 0.55, 0.8, 8.0,  7000.0, 9000.0,  0.60f },   // room
            { 0.90, 1.7, 18.0, 10000.0, 10000.0, 0.72f },  // plate
            { 1.80, 2.6, 26.0, 5500.0, 8000.0,  0.65f },   // hall
        };

        if (newType == type && std::abs (decayScale - scale) < 1.0e-3) return;
        const bool typeChanged = newType != type;
        type = newType;
        scale = decayScale;
        const auto& p = presets[type];

        static constexpr double baseMs[numLines] = { 11.3, 13.9, 16.7, 19.1, 23.3, 26.9, 31.7, 37.1 };
        const double rt60 = p.rt60 * scale;
        for (int i = 0; i < numLines; ++i)
        {
            length[i] = baseMs[i] * p.size * 0.001 * fs;
            feedback[i] = (float) std::pow (10.0, -3.0 * length[i] / (rt60 * fs));
            damping[i].setCutoff (fs, p.dampHz);
        }

        preSamples = p.preMs * 0.001 * fs;
        inLpf.setLowPass (fs, p.inLpHz, 0.7071);

        if (typeChanged)
        {
            static constexpr double apMs[4] = { 4.3, 6.7, 9.1, 11.3 };
            for (int i = 0; i < 4; ++i)
                diffusers[i].prepare (fs, apMs[i] * (0.5 + 0.5 * p.size), p.diffusion);
        }
    }

    // Overrides the type's pre-delay (vocals like a longer gap before the tail).
    void setPreDelayMs (double ms)
    {
        preSamples = std::clamp (ms * 0.001 * fs, 0.0, (double) predelay.maxDelay() - 2.0);
    }

    inline void process (float in, float& outL, float& outR) noexcept
    {
        float x = inLpf.process (inHpf.process (in));
        predelay.push (x);
        x = predelay.read (preSamples);
        for (auto& a : diffusers) x = a.process (x);

        std::array<float, numLines> o;
        float sum = 0.0f;
        for (int i = 0; i < numLines; ++i)
        {
            phase[i] += rate[i] / fs;
            if (phase[i] >= 1.0) phase[i] -= 1.0;
            const double mod = modDepthMs * 0.001 * fs * std::sin (2.0 * pi * phase[i]);
            o[(size_t) i] = damping[i].process (lines[i].read (length[i] + mod)) * feedback[i];
            sum += o[(size_t) i];
        }

        const float h = sum * (2.0f / numLines);
        float l = 0.0f, r = 0.0f;
        for (int i = 0; i < numLines; ++i)
        {
            lines[i].push (o[(size_t) i] - h + x * inSign[i]);
            if (i % 2 == 0) l += o[(size_t) i] * outSign[i];
            else            r += o[(size_t) i] * outSign[i];
        }

        outL = l * 0.35f;
        outR = r * 0.35f;
    }

private:
    static constexpr int numLines = 8;
    static constexpr double modDepthMs = 0.25;
    static constexpr float inSign[numLines]  = { 1, -1, 1, -1, 1, 1, -1, -1 };
    static constexpr float outSign[numLines] = { 1, 1, -1, 1, 1, -1, -1, -1 };
    static constexpr double rate[numLines] = { 0.61, 0.73, 0.87, 0.53, 0.67, 0.79, 0.93, 0.57 };

    double fs = 48000.0, scale = -1.0, preSamples = 0.0;
    int type = -1;
    std::array<DelayLine, numLines> lines;
    std::array<OnePoleLowPass, numLines> damping;
    std::array<double, numLines> length {}, phase {};
    std::array<float, numLines> feedback {};
    std::array<AllPass, 4> diffusers;
    DelayLine predelay;
    Biquad inHpf, inLpf;
};

// Tempo-synced ping-pong echo. Band-limited so repeats sit behind the guitar.
class Echo
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        left.allocate ((int) (fs * 3.0));
        right.allocate ((int) (fs * 3.0));
        inHpf.setHighPass (fs, 400.0, 0.7071);
        inLpf.setLowPass (fs, 4500.0, 0.7071);
        fbLpf.setCutoff (fs, 3500.0);
        reset();
    }

    void reset()
    {
        left.clear(); right.clear();
        inHpf.reset(); inLpf.reset(); fbLpf.reset();
        current = -1.0;
    }

    void setParams (double seconds, double feedbackIn)
    {
        target = std::clamp (seconds * fs, 1.0, (double) left.maxDelay() - 2.0);
        if (current < 0.0) current = target;
        feedback = (float) feedbackIn;
    }

    inline void process (float in, float& outL, float& outR) noexcept
    {
        current += (target - current) * 0.0005;   // glide on tempo changes instead of clicking
        const float l = left.read (current);
        const float r = right.read (current);
        const float x = inLpf.process (inHpf.process (in));
        left.push (x + fbLpf.process (r) * feedback);
        right.push (l * feedback);
        outL = l;
        outR = r;
    }

private:
    double fs = 48000.0, target = 1.0, current = -1.0;
    float feedback = 0.3f;
    DelayLine left, right;
    Biquad inHpf, inLpf;
    OnePoleLowPass fbLpf;
};
} // namespace gs
