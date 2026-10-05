#pragma once

#include <juce_dsp/juce_dsp.h>
#include "dsp/Biquad.h"
#include "dsp/Dynamics.h"
#include "dsp/Reverb.h"
#include "analysis/Analysis.h"
#include <atomic>

namespace gs
{
enum class Source { di = 0, mic = 1, diAndMic = 2 };

// Plain parameter snapshot, filled by the processor once per block.
struct Settings
{
    Source source = Source::di;
    bool pick = false;
    float body = 0.5f, warmth = 0.5f, sparkle = 0.5f, punch = 0.5f, clean = 0.5f;   // 0..1
    float space = 0.25f, echo = 0.0f, noise = 0.0f, tame = 0.0f;                    // 0..1
    int reverbType = 1;     // Room, Plate, Hall
    int echoDivision = 2;   // 1/4, 1/8, 1/8 dotted
    int hum = 0;            // off, 50 Hz, 60 Hz
    float inputDb = 0.0f, outputDb = 0.0f;
    float eqLow = 0.0f, eqMid = 0.0f, eqHigh = 0.0f;
    std::array<float, 4> learnedEq {};
    std::array<Resonance, 3> resonances {};
    bool useIr = false;
    float blend = 0.5f;     // DI + Mic: 0 = DI only, 1 = mic only
    float alignMs = 0.0f;   // > 0 delays the DI, < 0 delays the mic
    bool invertMic = false;
    bool bypass = false;
    double bpm = 120.0;
};

class Engine
{
public:
    static constexpr int chunkSize = 32;

    void prepare (double sampleRate, int maxBlockSize);

    // inB may be null for a mono input. Output is always stereo.
    void process (const float* inA, const float* inB, int numSamples, float* outL, float* outR, const Settings&);

    // Metering, reset on read.
    float takeInputPeak() { return inPeak.exchange (0.0f); }
    float takeOutputPeak() { return outPeak.exchange (0.0f); }
    float takeGainReduction() { return grMax.exchange (0.0f); }

    // Learn. start/cancel/take are called on the message thread.
    static constexpr double learnSeconds = 10.0;
    void startLearn() { learnState.store (learnRequested); }
    void cancelLearn() { learnState.store (learnIdle); }
    bool isLearning() const { const int s = learnState.load(); return s == learnRequested || s == learnRunning; }
    bool learnFinished() const { return learnState.load() == learnDone; }
    float getLearnProgress() const { return learnProgress.load(); }
    const LearnCapture& getLearnCapture() const { return capture; }
    void acknowledgeLearn() { learnState.store (learnIdle); }

    // Body IR. Call on the message thread; JUCE swaps it in without glitches.
    void loadBodyIr (juce::AudioBuffer<float>&& ir, double irSampleRate);
    void clearBodyIr();
    bool hasBodyIr() const { return irLoaded.load(); }

private:
    struct FrontEnd
    {
        Biquad hpf2, hpf1;
        std::array<Biquad, 6> hum;
        std::array<Biquad, 4> learned;
        inline float process (float x) noexcept
        {
            x = hpf1.process (hpf2.process (x));
            for (auto& h : hum) x = h.process (x);
            return x;
        }
        inline float processLearned (float x) noexcept
        {
            for (auto& f : learned) x = f.process (x);
            return x;
        }
        void reset()
        {
            hpf2.reset(); hpf1.reset();
            for (auto& h : hum) h.reset();
            for (auto& f : learned) f.reset();
        }
    };

    void updateChunk (const Settings&);
    void accumulateLearn (const float* tap, const float* rawA, const float* rawB, int n, float inGainLinear);

    double fs = 48000.0;
    Source currentSource = Source::di;

    // Per-chunk working buffers.
    std::array<float, chunkSize> diBuf {}, micBuf {}, irOut {}, wetL {}, wetR {}, rawA {}, rawB {}, tap {};

    // Coefficients that only change on user action are rebuilt on change.
    int lastHum = -1;
    std::array<float, 4> lastLearned {};

    // Smoothed macro values.
    float body = 0.5f, warmth = 0.5f, sparkle = 0.5f, punch = 0.5f, clean = 0.5f, space = 0.25f, echoAmt = 0.0f, blend = 0.5f;
    float macroCoef = 0.1f;
    juce::SmoothedValue<float> inGain, outGain, bypassMix, matchGain, irMix;

    // DI and mic front ends.
    FrontEnd frontDi, frontMic;
    DynamicEq piezo;
    Biquad brittle, bodyLow, bodyTop, notch1, notch2, notch3;
    juce::dsp::Convolution convolution;
    std::atomic<bool> irLoaded { false };

    // DI + Mic alignment.
    DelayLine alignDi, alignMic;
    double alignSamples = 0.0;

    // Shared chain.
    Expander expander;
    std::array<DynamicEq, 3> tamers;
    DynamicEq mud;
    Biquad boxy, bodyCommon;
    TransientShaper transient;
    Compressor comp;
    Biquad warmShelf, presence, air;
    DynamicEq harsh;
    Saturator saturator;
    Biquad userLow, userMid, userHigh;
    Echo echo;
    Reverb reverb;
    Limiter limiter;

    // Level-matched bypass.
    double dryPow = 0.0, wetPow = 0.0, matchCoef = 0.0;

    // Learn state machine.
    enum { learnIdle, learnRequested, learnRunning, learnDone };
    std::atomic<int> learnState { learnIdle };
    std::atomic<float> learnProgress { 0.0f };
    LearnCapture capture;
    std::array<Biquad, learnBands> learnFilters;

    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, grMax { 0.0f };
};
} // namespace gs
