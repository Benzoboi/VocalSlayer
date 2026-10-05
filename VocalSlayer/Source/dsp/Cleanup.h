#pragma once

#include "VocalFx.h"
#include "PitchCorrector.h"
#include <array>
#include <atomic>
#include <vector>

namespace vs
{
// Mouth-click remover. A 2 ms look-ahead lets it turn down the high band
// just before a click (a very short high-frequency spike) and release right after.
class DeClicker
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        lookahead = (int) std::round (0.002 * fs);
        delay.allocate (lookahead + 4);
        detect.setHighPass (fs, 3000.0, 0.7071);
        split.setLowPass (fs, 3000.0, 0.7071);
        fastAtt = timeCoef (0.0001, fs); fastRel = timeCoef (0.001, fs);
        slowCoef = timeCoef (0.010, fs);
        peakDecay = timeCoef (0.050, fs);
        peakLag = std::clamp ((int) std::round (0.001 * fs), 1, (int) lagRing.size() - 1);
        lagRing.fill (0.0);
        lagPos = 0;
        gainAtt = timeCoef (0.0002, fs); gainRel = timeCoef (0.003, fs);
        holdSamples = lookahead + (int) (0.0015 * fs);
        fast = slow = recentPeak = 0.0; gain = 1.0; hold = 0;
    }

    int getLatency() const noexcept { return lookahead; }
    void setAmount (double a, double sensitivity = 0.5) { amount = std::clamp (a, 0.0, 1.0); sens = std::clamp (sensitivity, 0.0, 1.0); }

    inline float process (float x, bool bypass) noexcept
    {
        if (bypass) return x;
        const double h = std::abs ((double) detect.process (x));
        fast = (h > fast ? fastAtt : fastRel) * (fast - h) + h;
        slow = slowCoef * slow + (1.0 - slowCoef) * h;
        const double ratio = 8.0 - 6.0 * sens;   // how far a spike must jump above the high-band average
        // A click is an isolated spike: it must also stand 6 dB above the recent peaks. The glottal
        // pulses of a bright voice repeat at the same height every period, so they never qualify.
        if (amount > 0.0 && fast > 0.003 && fast > slow * ratio && fast > 2.0 * recentPeak) hold = holdSamples;
        // The reference only sees the envelope from 1 ms ago, so a click's own rise never raises it.
        lagRing[(size_t) lagPos] = fast;
        lagPos = (lagPos + 1) % (int) lagRing.size();
        recentPeak = std::max (lagRing[(size_t) ((lagPos - 1 - peakLag + 2 * (int) lagRing.size()) % (int) lagRing.size())], recentPeak * peakDecay);

        const double target = hold > 0 ? dbToGain (-30.0 * amount) : 1.0;
        if (hold > 0) --hold;
        gain = (target < gain ? gainAtt : gainRel) * (gain - target) + target;

        delay.push (x);
        const float d = delay.read (1.0 + lookahead);
        const float low = split.process (d);
        return low + (float) gain * (d - low);
    }

private:
    double fs = 48000.0, amount = 0.0, sens = 0.5;
    int lookahead = 96, holdSamples = 0, hold = 0;
    gs::DelayLine delay;
    Biquad detect, split;
    double fastAtt = 0, fastRel = 0, slowCoef = 0, gainAtt = 0, gainRel = 0, fast = 0, slow = 0, gain = 1;
    double peakDecay = 0, recentPeak = 0;
    std::array<double, 256> lagRing {};
    int lagPos = 0, peakLag = 48;
};

// Breath control. Chunks of the pitch engine's input are classified once the
// pitch analysis for that moment is known (unvoiced, clearly quieter than the
// singing, not sibilant = breath). Because the pitch engine delays the audio,
// the decision is ready before the audio comes out, so the gain can open again
// just before the next note starts.
class BreathControl
{
public:
    static constexpr int chunk = 32;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        stats.assign (8192, {});
        decisions.assign (8192, 0);
        decidedUpTo = 0;
        singDb = -30.0;
        closeCoef = timeCoef (0.008, fs);
        openCoef = timeCoef (0.003, fs);
        gain = 1.0;
        lookaheadChunks = std::max (1, (int) std::round (0.010 * fs / chunk));
        minRunChunks = std::max (1, (int) std::round (0.025 * fs / chunk));
        runStart = -1;
        misses = 0;
        levelPow = 0.0;
        hfSmooth = 0.0;
    }

    // amount 0..1 = up to 30 dB reduction; sensitivity 0..1 = how loud a breath may be.
    void setAmount (double a, double sensitivity = 0.5) { amount = std::clamp (a, 0.0, 1.0); sens = std::clamp (sensitivity, 0.0, 1.0); }

    // Level and high-frequency share of one chunk, at pitch-engine input time.
    void addChunk (int64_t chunkIndex, float levelDb, float hfShare) noexcept
    {
        // Smooth over about 10 ms: single 32-sample chunks of noise fluctuate a lot.
        levelPow = 0.8 * levelPow + 0.2 * std::pow (10.0, levelDb / 10.0);
        hfSmooth = 0.8 * hfSmooth + 0.2 * hfShare;
        auto& s = stats[(size_t) (chunkIndex & 8191)];
        s.level = (float) (10.0 * std::log10 (levelPow + 1.0e-20));
        s.hf = (float) hfSmooth;
    }

    // Pitch frames tell voiced/unvoiced up to their centre time.
    void addFrame (const PitchFrame& f) noexcept
    {
        if (f.voiced && f.clarity >= 0.8f && f.rmsDb > -60.0f) singDb = 0.98 * singDb + 0.02 * f.rmsDb;
        const int64_t until = f.centre / chunk;
        for (int64_t c = std::max (decidedUpTo, until - 64); c <= until; ++c)
        {
            const auto& s = stats[(size_t) (c & 8191)];
            // Unsure pitch (low clarity) counts as unvoiced: breath noise can look slightly periodic.
            const bool unvoiced = ! f.voiced || f.clarity < 0.8f;
            const double upper = singDb - (1.0 + (1.0 - sens) * 4.0), lower = singDb - (35.0 + sens * 20.0);
            const bool candidate = unvoiced && s.level > lower && s.level < upper && s.hf < 0.4f;
            decisions[(size_t) (c & 8191)] = 0;
            if (candidate)
                misses = 0;
            else if (runStart >= 0 && ++misses <= 4)
                ;   // a few odd chunks do not end a breath
            else
            {
                runStart = -1;
                continue;
            }

            // A breath lasts; short unvoiced consonants (f, h, k) do not. Only a run
            // of at least 25 ms counts, and then the whole run is marked.
            if (runStart < 0) runStart = c;
            const int64_t length = c - runStart + 1;
            if (length == minRunChunks)
                for (int64_t k = runStart; k <= c; ++k) decisions[(size_t) (k & 8191)] = 1;
            else if (length > minRunChunks)
                decisions[(size_t) (c & 8191)] = 1;
        }
        decidedUpTo = until + 1;
    }

    // Gain for the sample leaving the pitch engine at (input) time t.
    inline float gainAt (int64_t t) noexcept
    {
        if (amount <= 0.0) { gain = 1.0; return 1.0f; }
        const int64_t c0 = t / chunk;
        bool breath = c0 < decidedUpTo;
        for (int64_t c = c0; c <= c0 + lookaheadChunks && breath; ++c)
            breath = c < decidedUpTo && decisions[(size_t) (c & 8191)] != 0;   // open early for the next note
        const double target = breath ? dbToGain (-30.0 * amount) : 1.0;
        gain = (target < gain ? closeCoef : openCoef) * (gain - target) + target;
        return (float) gain;
    }

    bool isReducing() const noexcept { return gain < 0.7; }

private:
    struct Stat { float level = -120.0f, hf = 0.0f; };
    double fs = 48000.0, amount = 0.0, sens = 0.5, singDb = -30.0, closeCoef = 0.0, openCoef = 0.0, gain = 1.0;
    std::vector<Stat> stats;
    std::vector<uint8_t> decisions;
    int64_t decidedUpTo = 0, runStart = -1;
    int lookaheadChunks = 15, minRunChunks = 38, misses = 0;
    double levelPow = 0.0, hfSmooth = 0.0;
};

// SIT: makes the vocal sit on the beat (needs the beat on the sidechain input).
//  - Unmask: in the bands where the beat is dense relative to its own average
//    and the voice has content, the voice is lifted a little.
//  - Follow: when the beat gets louder (e.g. the chorus), the voice follows.
class Unmasker
{
public:
    static constexpr int numBands = 5;

    void prepare (double sampleRate, int maxDelay)
    {
        fs = sampleRate;
        delay.allocate (maxDelay + 8);
        static constexpr double centres[numBands] = { 300.0, 700.0, 1500.0, 3000.0, 6000.0 };
        for (int b = 0; b < numBands; ++b)
        {
            freq[(size_t) b] = std::min (centres[b], 0.4 * fs);
            vocalBand[(size_t) b].setBandPass (fs, freq[(size_t) b], 1.2);
            beatBand[(size_t) b].setBandPass (fs, freq[(size_t) b], 1.2);
            boost[(size_t) b].setIdentity();
        }
        envCoef = timeCoef (0.03, fs);
        slowCoef = timeCoef (0.4, fs);
        longCoef = timeCoef (6.0, fs);
        vEnv.fill (0.0); bEnv.fill (0.0); boostDb.fill (0.0);
        vFull = bFull = bSlow = bLong = 0.0;
        rideDb = 0.0;
    }

    void setParams (double amountIn, int delaySamples, double focusLow = 700.0, double focusHigh = 6000.0,
                    double maxBoostDb = 4.0, double speedMs = 150.0)
    {
        amount = amountIn;
        delaySamps = delaySamples;
        maxBoost = maxBoostDb;
        // Bands inside the focus range get the full lift, the others a quarter.
        for (int b = 0; b < numBands; ++b)
            weight[(size_t) b] = freq[(size_t) b] >= focusLow * 0.8 && freq[(size_t) b] <= focusHigh * 1.2 ? 1.0 : 0.25;
        boostCoef = 1.0 - std::exp (-(32.0 / fs) / std::max (0.01, speedMs * 0.001));
    }

    // Once per chunk.
    void update() noexcept
    {
        const double vFullDb = toDb (vFull), bFullDb = toDb (bFull);
        beatPresent.store (toDb (bSlow) > -55.0);   // slow envelope: no flicker between hits
        for (int b = 0; b < numBands; ++b)
        {
            double target = 0.0;
            if (amount > 0.0 && bFullDb > -55.0 && vFullDb > -55.0)
            {
                const double beatRel = toDb (bEnv[(size_t) b]) - bFullDb;
                const double vocalRel = toDb (vEnv[(size_t) b]) - vFullDb;
                if (vocalRel > -30.0)
                    target = std::clamp ((beatRel - vocalRel + 3.0) / 10.0, 0.0, 1.0) * amount * maxBoost * weight[(size_t) b];
            }
            boostDb[(size_t) b] += (target - boostDb[(size_t) b]) * boostCoef;
            boost[(size_t) b].setPeak (fs, freq[(size_t) b], 1.2, boostDb[(size_t) b]);
        }

        // Follow the beat's energy changes (short vs long term), gently.
        double target = 0.0;
        if (amount > 0.0 && bFullDb > -55.0)
            target = std::clamp ((toDb (bSlow) - toDb (bLong)) * 0.5, -3.0, 3.0) * amount;
        rideDb += (target - rideDb) * 0.02;
    }

    inline float process (float vocal, float beatIn) noexcept
    {
        delay.push (beatIn);
        const double beat = delay.read (1.0 + delaySamps);

        for (int b = 0; b < numBands; ++b)
        {
            const double vb = vocalBand[(size_t) b].process (vocal), bb = beatBand[(size_t) b].process ((float) beat);
            vEnv[(size_t) b] = envCoef * vEnv[(size_t) b] + (1.0 - envCoef) * vb * vb;
            bEnv[(size_t) b] = envCoef * bEnv[(size_t) b] + (1.0 - envCoef) * bb * bb;
        }
        vFull = envCoef * vFull + (1.0 - envCoef) * (double) vocal * vocal;
        bFull = envCoef * bFull + (1.0 - envCoef) * beat * beat;
        bSlow = slowCoef * bSlow + (1.0 - slowCoef) * beat * beat;
        bLong = longCoef * bLong + (1.0 - longCoef) * beat * beat;

        if (amount <= 0.0) return vocal;
        float y = vocal;
        for (auto& f : boost) y = f.process (y);
        return (float) (y * dbToGain (rideDb));
    }

    std::atomic<bool> beatPresent { false };

private:
    static double toDb (double p) { return 10.0 * std::log10 (p + 1.0e-14); }

    double fs = 48000.0, amount = 0.0, envCoef = 0.0, slowCoef = 0.0, longCoef = 0.0;
    int delaySamps = 0;
    gs::DelayLine delay;
    std::array<double, numBands> freq {}, vEnv {}, bEnv {}, boostDb {};
    std::array<double, numBands> weight { 0.5, 0.7, 1.0, 1.0, 0.8 };
    double maxBoost = 4.0, boostCoef = 0.05;
    std::array<Biquad, numBands> vocalBand, beatBand, boost;
    double vFull = 0.0, bFull = 0.0, bSlow = 0.0, bLong = 0.0, rideDb = 0.0;
};

// EBU R128 / ITU-R BS.1770 loudness: momentary (400 ms), short-term (3 s) and
// gated integrated loudness.
class LoudnessMeter
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (int ch = 0; ch < 2; ++ch)
        {
            shelf[ch].setHighShelf (fs, 1681.97, 4.0);
            hpf[ch].setHighPass (fs, 38.13, 0.5003);
        }
        blockSize = (int) std::round (0.1 * fs);
        reset();
    }

    void reset()
    {
        for (int ch = 0; ch < 2; ++ch) { shelf[ch].reset(); hpf[ch].reset(); }
        blocks.fill (0.0);
        blockPos = blockCount = 0;
        acc = 0.0;
        accCount = 0;
        histEnergy.fill (0.0);
        histCount.fill (0);
        stHist.fill (0);
        stEnergy.fill (0.0);
        tpHistL.fill (0.0f); tpHistR.fill (0.0f);
        momentary.store (-70.0f); shortTerm.store (-70.0f); integrated.store (-70.0f);
        range.store (0.0f); truePeakDb.store (-100.0f);
    }

    inline void process (float l, float r) noexcept
    {
        if (resetRequested.exchange (false)) reset();
        trackTruePeak (l, tpHistL);
        trackTruePeak (r, tpHistR);
        const double kl = hpf[0].process (shelf[0].process (l));
        const double kr = hpf[1].process (shelf[1].process (r));
        acc += kl * kl + kr * kr;
        if (++accCount >= blockSize) finishBlock();
    }

    std::atomic<float> momentary { -70.0f }, shortTerm { -70.0f }, integrated { -70.0f };
    std::atomic<float> range { 0.0f };            // loudness range (LRA), LU
    std::atomic<float> truePeakDb { -100.0f };    // highest true peak since reset, dBTP
    std::atomic<bool> resetRequested { false };

private:
    static constexpr int histBins = 800;   // 0.1 LU bins from -70 to +10 LUFS

    static double lufs (double meanSquare) { return -0.691 + 10.0 * std::log10 (meanSquare + 1.0e-20); }

    void finishBlock() noexcept
    {
        blocks[(size_t) blockPos] = acc / accCount;
        blockPos = (blockPos + 1) % 30;
        blockCount = std::min (blockCount + 1, 30);
        acc = 0.0;
        accCount = 0;

        auto meanOf = [this] (int n)
        {
            double s = 0.0;
            for (int i = 1; i <= n; ++i) s += blocks[(size_t) ((blockPos - i + 30) % 30)];
            return s / n;
        };
        if (blockCount >= 4)
        {
            const double m = meanOf (4);
            momentary.store ((float) std::max (-70.0, lufs (m)));

            // Integrated: 400 ms windows every 100 ms, absolute gate -70, relative gate -10 LU.
            const double l = lufs (m);
            if (l > -70.0)
            {
                const int bin = std::clamp ((int) ((l + 70.0) * 10.0), 0, histBins - 1);
                histEnergy[(size_t) bin] += m;
                ++histCount[(size_t) bin];
            }
            double e = 0.0;
            int64_t c = 0;
            for (int i = 0; i < histBins; ++i) { e += histEnergy[(size_t) i]; c += histCount[(size_t) i]; }
            if (c > 0)
            {
                const double gate = lufs (e / (double) c) - 10.0;
                const int from = std::clamp ((int) ((gate + 70.0) * 10.0), 0, histBins - 1);
                double e2 = 0.0;
                int64_t c2 = 0;
                for (int i = from; i < histBins; ++i) { e2 += histEnergy[(size_t) i]; c2 += histCount[(size_t) i]; }
                if (c2 > 0) integrated.store ((float) lufs (e2 / (double) c2));
            }
        }
        if (blockCount >= 30)
        {
            const double st = meanOf (30);
            shortTerm.store ((float) std::max (-70.0, lufs (st)));

            // Loudness range (EBU Tech 3342): short-term values above -70 LUFS and
            // within 20 LU of their mean, spread from the 10th to the 95th percentile.
            const double l = lufs (st);
            if (l > -70.0)
            {
                const int bin = std::clamp ((int) ((l + 70.0) * 10.0), 0, histBins - 1);
                ++stHist[(size_t) bin];
                stEnergy[(size_t) bin] += st;
            }
            double e = 0.0;
            int64_t n = 0;
            for (int i = 0; i < histBins; ++i) { e += stEnergy[(size_t) i]; n += stHist[(size_t) i]; }
            if (n > 10)
            {
                const double gate = lufs (e / (double) n) - 20.0;
                const int from = std::clamp ((int) ((gate + 70.0) * 10.0), 0, histBins - 1);
                int64_t total = 0;
                for (int i = from; i < histBins; ++i) total += stHist[(size_t) i];
                int64_t cum = 0;
                int lo = from, hi = from;
                for (int i = from; i < histBins; ++i)
                {
                    cum += stHist[(size_t) i];
                    if (cum < (int64_t) (0.10 * (double) total)) lo = i + 1;
                    if (cum < (int64_t) (0.95 * (double) total)) hi = i + 1;
                }
                range.store ((float) std::max (0, hi - lo) * 0.1f);
            }
        }
    }

    // 4x cubic interpolation between samples to catch inter-sample peaks.
    void trackTruePeak (float x, std::array<float, 4>& h) noexcept
    {
        h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = x;
        float peak = std::abs (h[2]);
        for (int k = 1; k < 4; ++k)
        {
            const float t = k / 4.0f, y0 = h[0], y1 = h[1], y2 = h[2], y3 = h[3];
            peak = std::max (peak, std::abs (y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)))));
        }
        const float db = 20.0f * std::log10 (peak + 1.0e-9f);
        if (db > truePeakDb.load (std::memory_order_relaxed)) truePeakDb.store (db, std::memory_order_relaxed);
    }

    std::array<int64_t, histBins> stHist {};
    std::array<double, histBins> stEnergy {};
    std::array<float, 4> tpHistL {}, tpHistR {};
    double fs = 48000.0;
    Biquad shelf[2], hpf[2];
    int blockSize = 4800, blockPos = 0, blockCount = 0, accCount = 0;
    double acc = 0.0;
    std::array<double, 30> blocks {};
    std::array<double, histBins> histEnergy {};
    std::array<int64_t, histBins> histCount {};
};
} // namespace vs
