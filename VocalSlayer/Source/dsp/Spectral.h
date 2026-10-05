#pragma once

#include "PitchCorrector.h"
#include <atomic>
#include <complex>
#include <vector>

namespace vs
{
// One STFT (75 % overlap, sqrt-Hann windows) that runs three spectral cleaners:
//  - Denoise: the noise floor is tracked continuously (minimum statistics) or
//    taken from a learned noise print, and removed with a smoothed Wiener-style
//    gain. Amount = maximum reduction (up to 30 dB), sensitivity shifts the
//    noise estimate.
//  - De-Room: predicts the late reverb from earlier frames (exponential decay
//    with the given room decay time) and subtracts it.
//  - Smooth: resonance suppressor. Peaks standing far above the local spectral
//    envelope inside the chosen frequency range are turned down while they last.
// With all amounts at zero the gains are exactly 1 and the input is reconstructed.
class SpectralCleaner
{
public:
    struct Settings
    {
        double denoise = 0.0, denoiseSensDb = 0.0;
        bool learned = false;
        double deroom = 0.0, roomDecay = 0.6;
        double smooth = 0.0, smoothSens = 0.5, smoothLow = 200.0, smoothHigh = 14000.0, smoothReleaseMs = 80.0;
        double smoothAttackMs = 5.0, smoothSharp = 0.5;   // sharpness 0 = broad, gentle cuts; 1 = only narrow peaks
        bool smoothHard = false;
    };

    void prepare (double sampleRate);
    int getLatency() const noexcept { return size; }
    void set (const Settings&);
    float process (float x) noexcept;

    // Learn Noise: average the next `seconds` of input as the noise print.
    void startLearning (double seconds) noexcept { learnSum.assign ((size_t) bins, 0.0f); learnFrames = 0; learnTarget = (int) (seconds * fs / hop); learning.store (true); }
    bool isLearning() const noexcept { return learning.load(); }
    bool hasProfile() const noexcept { return profileReady.load(); }
    std::vector<float> getProfile() const { return profile; }   // message thread, when not learning
    void setProfile (const std::vector<float>& p) { if ((int) p.size() == bins) { profile = p; profileReady.store (true); } }

    std::atomic<float> reductionDb { 0.0f };

private:
    void processFrame() noexcept;

    double fs = 48000.0;
    int size = 2048, hop = 512, bins = 1025;
    RealtimeFft fft;
    std::vector<float> window, inRing, outRing;
    int ringMask = 0;
    int64_t written = 0;
    int sinceFrame = 0;

    std::vector<std::complex<float>> spectrum;
    std::vector<float> power, smoothedPower, noise, gain, prevGain, smoothCut, levelDb, prefix, temp;
    std::vector<std::vector<float>> history;
    int historyPos = 0;
    std::vector<int> envLo, envHi;
    std::vector<float> sensitivity;
    int frameCount = 0;

    Settings st;
    double lastRoomDecay = -1.0, lastLow = -1.0, lastHigh = -1.0, lastRelease = -1.0, lastAttack = -1.0, lastSharp = -1.0;
    float cutAttack = 0.5f;
    std::vector<float> cutTemp;
    float noiseRise = 1.0f, cutRelease = 0.9f, reverbDecay = 0.0f;
    int reverbDelayFrames = 5;

    std::vector<float> profile, learnSum;
    int learnFrames = 0, learnTarget = 0;
    std::atomic<bool> learning { false }, profileReady { false };
};
} // namespace vs
