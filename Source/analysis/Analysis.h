#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <cstdint>
#include <vector>

namespace gs
{
// 1/6-octave analysis grid shared by Learn and the resonance finder.
constexpr int learnBands = 48;
inline double learnBandFreq (int b) { return 63.0 * std::pow (2.0, b / 6.0); }

// Filled on the audio thread while Learn runs, read on the message thread afterwards.
struct LearnCapture
{
    std::array<double, learnBands> bandPow {};
    double fullPow = 0.0;       // tap power (after input gain and low cut)
    double preGainPow = 0.0;    // same, with the input gain divided out
    int64_t activeSamples = 0;
    std::vector<float> capA, capB;   // raw input channels, for DI + Mic alignment
    int capWrite = 0;
    bool capWrapped = false;
};

struct Resonance
{
    float freq = 0.0f;          // Hz, 0 = unused
    float thresholdDb = 0.0f;   // band-to-full power where the band stops being excessive
    float excessDb = 0.0f;
};

struct LearnResult
{
    bool valid = false;
    float inputDb = 0.0f;
    std::array<float, 4> eq {};              // low shelf, low-mid, mid, high shelf (dB)
    std::array<Resonance, 3> resonances {};
    bool hasAlignment = false;
    float alignMs = 0.0f;
    bool invertMic = false;
    juce::String summary;
};

// source: 0 DI, 1 Mic, 2 DI + Mic.
LearnResult analyseLearn (const LearnCapture&, int source, double sampleRate);

struct IrBuildResult
{
    bool ok = false;
    juce::String message;
    juce::File file;
};

// Derives a pickup-to-mic correction IR from two recordings of the same take.
IrBuildResult buildBodyIr (const juce::File& diFile, const juce::File& micFile, const juce::File& outFile);

// Loads an IR file as mono, trimmed to 1 s and scaled to 0 dB in the 200 Hz - 4 kHz band.
bool loadIrFile (const juce::File&, juce::AudioBuffer<float>& ir, double& sampleRate, juce::String& error);
} // namespace gs
