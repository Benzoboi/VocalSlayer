#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

// VocalSlayer AI, step 1: deep analysis of a recorded take.
// Everything here works on the raw take (before the input gain) and runs on a background thread.
namespace vs::ai
{
// 1/24-octave analysis bands from 40 Hz to 20.5 kHz. Band values are band power in dB,
// so pink noise is flat. Empty bands hold `emptyDb`.
struct Bands
{
    static constexpr int perOctave = 24;
    static constexpr double lowest = 40.0;
    static constexpr int count = 216;
    static double freq (int i) { return lowest * std::pow (2.0, (double) i / perOctave); }
    static double position (double f) { return perOctave * std::log2 (f / lowest); }   // fractional band index
};
constexpr float emptyDb = -200.0f;
using Spectrum = std::array<float, Bands::count>;

// Value of a spectrum at any frequency (linear interpolation between bands).
float spectrumAt (const Spectrum&, double freq);
// Power-average smoothing over +-halfWidthOct.
Spectrum smoothSpectrum (const Spectrum&, double halfWidthOct);
// Mean level (power average, dB) between two frequencies.
float bandLevel (const Spectrum&, double fromHz, double toHz);

struct Recording
{
    std::vector<float> voice, beat;   // raw input (before the input gain); beat may be empty
    double sampleRate = 48000.0;
};

enum class FrameClass : uint8_t { silence, noise, voiced, sibilant, plosive, breath, unvoiced };

// Fixed-frequency resonance of the mic, the room or the recording chain.
struct Resonance
{
    float freq = 0.0f, excessDb = 0.0f, q = 6.0f;
    bool levelDependent = false;   // stronger when singing loud -> dynamic cut
    float confidence = 0.0f;
};

struct Features
{
    bool valid = false;
    juce::String problem;   // why the take cannot be used (when !valid)

    double fs = 48000.0;
    int hop = 480;                          // 10 ms frames
    std::vector<FrameClass> classes;        // one per frame, frame i is centred at sample i * hop
    std::vector<float> frameDb, f0, clarity;

    // Durations (seconds).
    float voicedSec = 0, activeSec = 0, silenceSec = 0, sibilantSec = 0, breathSec = 0;

    // Levels (raw dBFS).
    float floorDb = -100, voicedDb = -100, voicedPowerDb = -100, softDb = -100, loudDb = -100, peakDb = -100, snrDb = 0;
    int clippedSamples = 0;
    float dcOffset = 0;

    // Long-term spectra.
    Spectrum voiced {}, voicedLoud {}, voicedSoft {}, sibilant {}, unvoiced {}, noise {};
    std::array<Spectrum, 3> byPitch {};     // voiced frames split by pitch (low / mid / high notes)
    std::array<float, 3> pitchGroupMidi {};
    int pitchGroups = 0;

    // Pitch.
    float lowF0 = 0, medianF0 = 0, highF0 = 0, rangeSemis = 0;
    float tuningCents = 0, tuningStrength = 0, refHz = 440;   // offset of the singer's pitch grid from A4 = 440
    int key = -1;
    bool minor = false;
    float keyConfidence = 0;
    float intonationCents = 0;   // median distance of held notes from the nearest semitone (after the tuning offset)
    float stability = 0;         // share of voiced frames in held notes (singing ~0.6+, rap/speech < 0.35)
    float vibratoRate = 0, vibratoDepth = 0, vibratoShare = 0;
    bool speechLike = false;

    // Dynamics.
    float spreadDb = 0;          // p90 - p10 of 100 ms levels while singing
    float phraseSdDb = 0;        // spread of 1 s levels
    float crestDb = 0;           // peak to RMS while singing
    float attackMs = 0;          // median rise time of note onsets
    float syllablesPerSec = 0;

    // Sibilance, plosives, breaths, clicks.
    float sibFreq = 0, sibBandwidthOct = 0, sibRatioDb = -100;   // K-weighted S level relative to vowels
    float plosivesPerMin = 0, plosiveDb = -100;
    float breathRelDb = -100;
    float clicksPerMin = 0;

    // Recording problems.
    float humHz = 0;                        // 50 or 60 when mains hum was found
    std::array<float, 4> humProminence {};  // dB above the neighbourhood, harmonics 1-4
    float rumbleDb = 0;                     // noise below 60 Hz relative to the noise at 200-1000 Hz
    float roomDecaySec = 0;                 // estimated reverb time of the room (0 = dry / unknown)
    float bassExcessDb = 0;                 // low end relative to the low mids (proximity effect)
    float harshDynDb = 0;                   // how much more 2-5 kHz grows than the low mids when singing loud
    float harshFreq = 3200;
    std::vector<Resonance> resonances;

    float confidence = 0;                   // 0..1, how much the take can be trusted
    juce::StringArray debug;                // internal numbers for development and support
};

// Analyses a take. `cancel` may be null; when it becomes true the analysis returns early (invalid).
Features analyse (const Recording&, const std::atomic<bool>* cancel = nullptr);

// Long-term voiced spectrum of any (processed) version of the take, using the frame classes of `f`.
// `latency`: how many samples `x` lags behind the raw take. `wanted`: frame class to include.
Spectrum measureSpectrum (const Features& f, const std::vector<float>& x, int latency, FrameClass wanted = FrameClass::voiced);

// K-weighted S-to-vowel level (dB) of any version of the take.
float measureSibilance (const Features& f, const std::vector<float>& x, int latency);

// Mean level (dB) of the vowels (voiced frames at least 30 ms away from any other sound) of any version of the take; with highPassHz > 0
// only their content above that frequency.
float measureVowels (const Features& f, const std::vector<float>& x, int latency, double highPassHz = 0.0);

// Level statistics of any version of the take while singing (voiced + sibilant + unvoiced frames).
struct LevelStats { float spreadDb = 0, meanDb = -100, peakDb = -100; };
LevelStats measureLevels (const Features& f, const std::vector<float>& x, int latency);

// Neutral pitch name, for reports ("A3").
juce::String noteName (float midi);
} // namespace vs::ai
