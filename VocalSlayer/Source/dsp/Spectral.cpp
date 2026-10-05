#include "Spectral.h"
#include <algorithm>
#include <cmath>

namespace vs
{
void SpectralCleaner::prepare (double sampleRate)
{
    fs = sampleRate;
    size = fs > 60000.0 ? 4096 : 2048;
    hop = size / 4;
    bins = size / 2 + 1;
    int order = 0;
    while ((1 << order) < size) ++order;
    fft.prepare (order);

    window.resize ((size_t) size);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / size));

    const int ring = size * 4;
    ringMask = ring - 1;
    inRing.assign ((size_t) ring, 0.0f);
    outRing.assign ((size_t) ring, 0.0f);
    written = 0;
    sinceFrame = 0;

    spectrum.assign ((size_t) size, {});
    for (auto* v : { &power, &smoothedPower, &noise, &gain, &prevGain, &smoothCut, &levelDb, &temp, &cutTemp })
        v->assign ((size_t) bins, 0.0f);
    std::fill (prevGain.begin(), prevGain.end(), 1.0f);
    prefix.assign ((size_t) bins + 1, 0.0f);

    const double hopSec = hop / fs;
    reverbDelayFrames = std::max (1, (int) std::round (0.05 / hopSec));
    history.assign ((size_t) reverbDelayFrames, std::vector<float> ((size_t) bins, 0.0f));
    historyPos = 0;
    noiseRise = (float) std::pow (10.0, 0.3 * hopSec);   // the floor may rise 3 dB/s

    envLo.resize ((size_t) bins);
    envHi.resize ((size_t) bins);
    sensitivity.assign ((size_t) bins, 0.0f);
    frameCount = 0;
    lastRoomDecay = lastLow = lastHigh = lastRelease = lastAttack = lastSharp = -1.0;
    if ((int) profile.size() != bins) { profile.clear(); profileReady.store (false); }
    learning.store (false);
    set (st);
}

void SpectralCleaner::set (const Settings& s)
{
    st = s;
    const double hopSec = hop / fs;
    if (s.roomDecay != lastRoomDecay)
    {
        lastRoomDecay = s.roomDecay;
        reverbDecay = (float) std::exp (-13.8155 * reverbDelayFrames * hopSec / std::max (0.1, s.roomDecay));
    }
    if (s.smoothReleaseMs != lastRelease)
    {
        lastRelease = s.smoothReleaseMs;
        cutRelease = (float) std::exp (-hopSec / std::max (0.005, s.smoothReleaseMs * 0.001));
    }
    if (s.smoothAttackMs != lastAttack)
    {
        lastAttack = s.smoothAttackMs;
        cutAttack = (float) std::exp (-hopSec / std::max (0.0005, s.smoothAttackMs * 0.001));
    }
    if (s.smoothSharp != lastSharp)
    {
        // Sharper = the envelope is taken over a wider span, so only narrow peaks stand out.
        lastSharp = s.smoothSharp;
        const double halfOct = 1.0 / 12.0 + s.smoothSharp / 4.0;
        for (int k = 0; k < bins; ++k)
        {
            envLo[(size_t) k] = std::clamp (std::min (k - 2, (int) std::floor (k * std::pow (2.0, -halfOct))), 0, bins - 1);
            envHi[(size_t) k] = std::clamp (std::max (k + 2, (int) std::ceil (k * std::pow (2.0, halfOct))), 0, bins - 1);
        }
    }
    if (s.smoothLow != lastLow || s.smoothHigh != lastHigh)
    {
        lastLow = s.smoothLow;
        lastHigh = s.smoothHigh;
        // Full sensitivity inside the range, half an octave taper at the edges.
        for (int k = 0; k < bins; ++k)
        {
            const double f = k * fs / size;
            double w = 1.0;
            if (f < s.smoothLow)  w = std::clamp (1.0 - std::log2 (s.smoothLow / std::max (f, 1.0)) * 2.0, 0.0, 1.0);
            if (f > s.smoothHigh) w = std::clamp (1.0 - std::log2 (f / s.smoothHigh) * 2.0, 0.0, 1.0);
            sensitivity[(size_t) k] = (float) w;
        }
    }
}

float SpectralCleaner::process (float x) noexcept
{
    inRing[(size_t) (written & ringMask)] = x;
    ++written;
    if (++sinceFrame >= hop && written >= size)
    {
        sinceFrame = 0;
        processFrame();
    }

    const int64_t t = written - 1 - size;   // exactly `size` samples of latency
    if (t < 0) return 0.0f;
    const size_t idx = (size_t) (t & ringMask);
    const float y = outRing[idx];
    outRing[idx] = 0.0f;
    return y;
}

void SpectralCleaner::processFrame() noexcept
{
    const int64_t start = written - size;
    for (int i = 0; i < size; ++i)
        spectrum[(size_t) i] = inRing[(size_t) ((start + i) & ringMask)] * window[(size_t) i];
    fft.perform (spectrum.data(), false);

    ++frameCount;
    for (int k = 0; k < bins; ++k)
    {
        const float p = std::norm (spectrum[(size_t) k]);
        power[(size_t) k] = p;
        gain[(size_t) k] = 1.0f;

        // Minimum statistics: follows the quietest level at once, rises slowly.
        auto& sp = smoothedPower[(size_t) k];
        sp = 0.85f * sp + 0.15f * p;
        auto& n = noise[(size_t) k];
        if (frameCount <= 2 || sp < n) n = sp;
        else                            n *= noiseRise;
    }

    // Learn Noise.
    if (learning.load())
    {
        for (int k = 0; k < bins; ++k) learnSum[(size_t) k] += power[(size_t) k];
        if (++learnFrames >= learnTarget)
        {
            for (auto& v : learnSum) v /= (float) std::max (1, learnFrames);
            profile.swap (learnSum);
            profileReady.store (true);
            learning.store (false);
        }
    }

    // Denoise.
    if (st.denoise > 0.0)
    {
        const bool useProfile = st.learned && profileReady.load() && (int) profile.size() == bins;
        const float sens = (float) std::pow (10.0, st.denoiseSensDb / 10.0);
        const float alpha = (float) (1.5 + 1.5 * st.denoise) * sens;
        const float floorGain = (float) std::pow (10.0, -(30.0 * st.denoise) / 20.0);
        for (int k = 0; k < bins; ++k)
        {
            // The tracked minimum sits below the average noise power; 2.5x (4 dB) compensates.
            const float noiseEstimate = useProfile ? profile[(size_t) k] : 2.5f * noise[(size_t) k];
            const float gPow = 1.0f - alpha * noiseEstimate / (power[(size_t) k] + 1.0e-20f);
            float g = std::max (floorGain, std::sqrt (std::max (0.0f, gPow)));
            auto& prev = prevGain[(size_t) k];
            g = g > prev ? g : 0.65f * prev + 0.35f * g;   // open fast, close slowly: no warbling
            prev = g;
            temp[(size_t) k] = g;
        }
        for (int k = 0; k < bins; ++k)
        {
            const float l = temp[(size_t) std::max (0, k - 1)], c = temp[(size_t) k], r = temp[(size_t) std::min (bins - 1, k + 1)];
            gain[(size_t) k] *= 0.25f * l + 0.5f * c + 0.25f * r;
        }
    }
    else
        std::fill (prevGain.begin(), prevGain.end(), 1.0f);

    // De-Room: late reverb predicted from the frame 50 ms ago.
    auto& old = history[(size_t) historyPos];
    if (st.deroom > 0.0)
    {
        const float beta = (float) (1.5 * st.deroom);
        const float floorGain = (float) std::pow (10.0, -(15.0 * st.deroom) / 20.0);
        for (int k = 0; k < bins; ++k)
        {
            const float gPow = 1.0f - beta * reverbDecay * old[(size_t) k] / (power[(size_t) k] + 1.0e-20f);
            gain[(size_t) k] *= std::max (floorGain, std::sqrt (std::max (0.0f, gPow)));
        }
    }
    std::copy (power.begin(), power.end(), old.begin());
    historyPos = (historyPos + 1) % reverbDelayFrames;

    // Smooth: resonances standing far above the local envelope.
    if (st.smooth > 0.0)
    {
        prefix[0] = 0.0f;
        for (int k = 0; k < bins; ++k)
        {
            levelDb[(size_t) k] = 10.0f * std::log10 (power[(size_t) k] * gain[(size_t) k] * gain[(size_t) k] + 1.0e-20f);
            prefix[(size_t) k + 1] = prefix[(size_t) k] + levelDb[(size_t) k];
        }
        const float threshold = (float) (16.0 - 12.0 * st.smoothSens);
        const float maxCut = (float) (12.0 * st.smooth * (st.smoothHard ? 1.5 : 1.0));
        const float slope = st.smoothHard ? 1.2f : 0.6f;
        const int blur = (int) std::lround ((1.0 - st.smoothSharp) * 4.0);
        for (int k = 0; k < bins; ++k)
        {
            const int lo = envLo[(size_t) k], hi = envHi[(size_t) k];
            const float env = (prefix[(size_t) hi + 1] - prefix[(size_t) lo] - levelDb[(size_t) k]) / (float) (hi - lo);
            float cut = 0.0f;
            if (levelDb[(size_t) k] > -100.0f)
                cut = std::clamp ((levelDb[(size_t) k] - env - threshold) * slope, 0.0f, maxCut) * sensitivity[(size_t) k];
            cutTemp[(size_t) k] = cut;
        }
        // Low sharpness spreads each cut over neighbouring bins (broad, gentle); high keeps it narrow.
        for (int k = 0; k < bins; ++k)
        {
            float cut = cutTemp[(size_t) k];
            for (int d = 1; d <= blur; ++d)
            {
                const float w = 1.0f - (float) d / (float) (blur + 1);
                cut = std::max (cut, w * std::max (cutTemp[(size_t) std::max (0, k - d)], cutTemp[(size_t) std::min (bins - 1, k + d)]));
            }
            auto& sc = smoothCut[(size_t) k];
            sc = cut > sc ? cutAttack * sc + (1.0f - cutAttack) * cut : cutRelease * sc + (1.0f - cutRelease) * cut;
            gain[(size_t) k] *= std::pow (10.0f, -sc / 20.0f);
        }
    }
    else
        std::fill (smoothCut.begin(), smoothCut.end(), 0.0f);

    double totalIn = 0.0, totalOut = 0.0;
    for (int k = 0; k < bins; ++k)
    {
        totalIn += power[(size_t) k];
        totalOut += power[(size_t) k] * gain[(size_t) k] * gain[(size_t) k];
        spectrum[(size_t) k] *= gain[(size_t) k];
    }
    for (int k = 1; k < size / 2; ++k)
        spectrum[(size_t) (size - k)] = std::conj (spectrum[(size_t) k]);
    fft.perform (spectrum.data(), true);

    // sqrt-Hann in and out = Hann, which sums to 2 at 75 % overlap.
    for (int i = 0; i < size; ++i)
        outRing[(size_t) ((start + i) & ringMask)] += spectrum[(size_t) i].real() * window[(size_t) i] * 0.5f;

    reductionDb.store (totalIn > 1.0e-12 ? (float) (-10.0 * std::log10 (totalOut / totalIn + 1.0e-20)) : 0.0f);
}
} // namespace vs
