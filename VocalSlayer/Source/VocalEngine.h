#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Params.h"
#include "dsp/ChainProcessor.h"
#include <atomic>

namespace vs
{
// The whole plugin: input, voice analysis, the module chain, output, level-matched bypass, meters and the
// Analyze recording.
class VocalEngine
{
public:
    static constexpr int chunkSize = ChainProcessor::chunkSize;

    void prepare (double sampleRate);
    double getSampleRate() const { return fs; }

    // Latency of the chain in the given state (message thread; tracking mode is always zero).
    int latencyFor (const Values&) const;
    // Latency the audio thread runs with right now.
    int getLatency() const { return runningLatency.load(); }

    // side* may be null (no beat connected).
    void process (const float* inA, const float* inB, const float* sideA, const float* sideB, int numSamples,
                  float* outL, float* outR, const Values&, const Context&);

    // Meters (reset on read).
    float takeInputPeak() { return inPeak.exchange (0.0f); }
    float takeOutputPeak() { return outPeak.exchange (0.0f); }
    float takeCompression() { return grMax.exchange (0.0f); }
    float takeDeEss() { return deessMax.exchange (0.0f); }
    float takeLimiter() { return limMax.exchange (0.0f); }
    // Gain reduction (dynamics) or activity of each module, by module id (for the chain cards).
    float getModuleGr (int moduleId) const { return moduleId > 0 && moduleId <= maxModuleId ? moduleGr[(size_t) moduleId].load() : 0.0f; }
    float getCleanupReduction() const { return chain.getCleanupReduction(); }
    bool isBreathReducing() const { return breathActive.load(); }
    bool isGateOpen() const { return gateOpen.load(); }
    bool isBeatPresent() const { return beatPresent.load(); }
    LoudnessMeter& getLoudness() { return loudness; }
    float getEqAppliedGain (int band, int instance = 0) const { return eqGains[(size_t) (instance * numEqBands + band)].load(); }
    // Follows the pitch in Follow mode.
    float getEqFrequency (int band, int instance = 0) const { return eqFreqs[(size_t) (instance * numEqBands + band)].load(); }
    // Which EQ (0-7) feeds the spectrum display (scopeIn / scopeOut); set by the editor.
    void setScopeEqInstance (int instance) { scopeEqInstance.store (juce::jlimit (0, numEqInstances - 1, instance)); }
    float getCorrelation() const { return correlation.load(); }

    // Spectrum display (EQ input and output).
    ScopeFifo scopeIn, scopeOut;
    ScopeFifo scopeL, scopeR;   // final stereo output (goniometer)

    // Tuner display (the Tune module, or the voice analysis when there is none).
    float getDetectedMidi() const { return tuneShown.load() ? tunePitch().displayMidi.load() : analyzer.displayMidi.load(); }
    float getTargetMidi() const { return tuneShown.load() ? tunePitch().displayTarget.load() : analyzer.displayTarget.load(); }
    bool isVoiced() const { return tuneShown.load() ? tunePitch().displayVoiced.load() : analyzer.displayVoiced.load(); }

    // Learn Noise and the noise print (the Denoise module).
    SpectralCleaner& getSpectral() { return chain.getSpectral(); }
    void setNoiseProfile (const std::vector<float>& p) { chain.setNoiseProfile (p); }

    // Analyze: records the raw input (before the input gain) and, if connected, the beat, while giving
    // live feedback on the take. Message thread: start / cancel / take the recording when finished.
    static constexpr double analyzeSeconds = 15.0;      // seconds of singing needed
    static constexpr double analyzeMaxSeconds = 45.0;   // recording length limit (pauses included)
    void startAnalyze();
    void cancelAnalyze() { state.store (idle); }
    bool isAnalyzing() const { const int s = state.load(); return s == requested || s == running; }
    bool analyzeFinished() const { return state.load() == done; }
    float getAnalyzeProgress() const { return progress.load(); }
    // Valid after analyzeFinished(), until the next startAnalyze().
    std::vector<float> takeRecording (std::vector<float>* beat);
    void acknowledgeAnalyze() { state.store (idle); }

    // Live quality of the take while Analyze runs (raw input levels, before the input gain).
    struct LiveStatus
    {
        std::atomic<float> singingSeconds { 0.0f }, silenceSeconds { 0.0f }, sibilantSeconds { 0.0f };
        std::atomic<float> levelDb { -100.0f };    // typical singing level (10 ms windows)
        std::atomic<float> peakDb { -100.0f };
        std::atomic<int> clipped { 0 };            // clipped samples
        std::atomic<float> lowMidi { 0.0f }, highMidi { 0.0f };   // sung range (0 = not yet)
        std::atomic<bool> beat { false };
    };
    const LiveStatus& getLiveStatus() const { return live; }

    // Offline use only (AI optimizer): every sample that enters chain module `index` is appended to
    // `dest`; with `stopThere` the rest of the chain is skipped (the output is silent). Not realtime safe.
    void setSectionTap (std::vector<float>* dest, bool stopThere, int index = 0) { chain.setTap (dest, stopThere, index); tapIndex = index; }
    int getSectionTapLatency() const { return chain.getLatencyBefore (tapIndex); }

private:
    void accumulate (const float* raw, const float* rawBeat, bool hasBeat, int n, int frames);
    const PitchCorrector& tunePitch() const { return chain.getTuneCorrector(); }

    double fs = 48000.0;
    float macroCoef = 0.1f;
    Macros macros;
    juce::SmoothedValue<float> inGain, outGain, bypassMix, matchGain, dryWet;
    std::array<float, chunkSize> wetL {}, wetR {}, dryRef {};

    PitchCorrector analyzer;   // voice analysis only (no pitch change): breath, EQ Follow, tuner, Analyze
    ChainProcessor chain;
    gs::DelayLine dryDelay;
    int64_t inputTime = 0;
    bool useTuneAnalysis = false;
    int analysisOffset = 0;
    int tapIndex = 0;
    LoudnessMeter loudness;
    double dryPow = 0.0, wetPow = 0.0, matchCoef = 0.0;
    double corrLR = 0.0, corrLL = 0.0, corrRR = 0.0, corrCoef = 0.0, beatEnv = 0.0, beatCoef = 0.0;

    // Analyze.
    enum { idle, requested, running, done };
    std::atomic<int> state { idle };
    std::atomic<float> progress { 0.0f };
    std::vector<float> recVoice, recBeat;   // allocated by startAnalyze (message thread), filled by the audio thread
    size_t recLength = 0;
    bool recHasBeat = false;
    LiveStatus live;
    Biquad liveHp;                          // 4 kHz high pass for the sibilance check
    double winPow = 0.0, winHf = 0.0, liveFloorDb = -100.0;
    int winFill = 0, winCount = 0, clipCount = 0;
    int64_t singingWindows = 0, silenceWindows = 0, sibilantWindows = 0;
    double levelEma = -100.0;               // typical singing level (dB), smoothed over about 2 s
    std::array<int, 128> noteCounts {};
    float peakRaw = 0.0f;
    std::array<float, chunkSize> rawIn {}, rawBeat {};
    std::array<PitchFrame, 64> frameBuffer {};

    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, grMax { 0.0f }, deessMax { 0.0f }, limMax { 0.0f };
    std::array<std::atomic<float>, (size_t) maxModuleId + 1> moduleGr {};
    std::array<std::atomic<float>, numEqInstances * numEqBands> eqGains {}, eqFreqs {};
    std::atomic<int> scopeEqInstance { 0 }, runningLatency { 0 };
    std::atomic<float> correlation { 1.0f };
    std::atomic<bool> breathActive { false }, gateOpen { false }, beatPresent { false }, tuneShown { false };
};
} // namespace vs
