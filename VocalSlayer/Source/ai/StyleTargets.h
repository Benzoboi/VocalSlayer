#pragma once

#include "ai/VoiceFeatures.h"

// VocalSlayer AI, step 2: what a finished vocal of each style should measure like.
namespace vs::ai
{
struct StyleTarget
{
    juce::String id, name;

    // Tonal shape: dB on top of the neutral vocal curve, as smooth bumps centred on
    // body 180 Hz, warmth 350 Hz, box 700 Hz, mid 1.4 kHz, presence 3.2 kHz, brilliance 7 kHz, air 13 kHz.
    float body = 0, warmth = 0, box = 0, mid = 0, presence = 0, brilliance = 0, air = 0;
    float tonalStrength = 0.85f;   // how completely the EQ follows the target (0..1)

    // Dynamics: compressor 1 catches peaks (reduction on loud syllables, 95th percentile),
    // compressor 2 levels the phrase (average reduction while singing).
    float c1GrDb = 4, c2GrDb = 2.5f;
    int c1Style = 1, c2Style = 2;   // Clean, FET, Opto, Vari-Mu
    float c1Ratio = 4, c2Ratio = 3, c1Knee = 3, c2Knee = 6;
    float c1AttackMs = 6, c1ReleaseMs = 70, c2AttackMs = 15, c2ReleaseMs = 180;
    float rideScale = 1.0f;

    // Sibilance: K-weighted S level relative to the vowels, and the most the de-esser may take.
    float sibTargetDb = -6.0f, deessMaxDb = 10.0f;

    // Breaths: where they should sit relative to the voice (dB). Denoise strength scale.
    float breathTargetDb = -28.0f, denoiseScale = 1.0f;

    // Pitch: natural styles adapt the correction to the singer; hard-tune styles keep their sound.
    bool naturalTune = true;
};

// The neutral target curve (dB, pink = flat) for a voice whose lowest notes are around lowF0 (0 = unknown).
float neutralCurveDb (double freq, float lowF0);
float targetCurveDb (const StyleTarget&, double freq, float lowF0);

const std::vector<StyleTarget>& allTargets();
// The target for a preset (by name first, then by category).
const StyleTarget& targetFor (const juce::String& presetName, const juce::String& category);

// AUTO STYLE: a preset suggestion from the take alone (no beat needed).
struct StyleSuggestion { juce::String presetName, reason; };
StyleSuggestion suggestStyle (const Features&);
} // namespace vs::ai
