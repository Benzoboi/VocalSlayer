#pragma once

#include <juce_core/juce_core.h>
#include "analysis/Analysis.h"
#include <array>
#include <cstdint>
#include <vector>

namespace vs
{
struct VoiceProfile
{
    bool valid = false;
    float inputDb = 0.0f;
    float medianF0 = 0.0f, lowF0 = 0.0f, highF0 = 0.0f;
    float hpfHz = 90.0f, mudHz = 250.0f, deessHz = 6500.0f;
    float gateDb = -80.0f;          // -80 = gate off
    float deplosive = 40.0f, ride = 40.0f;   // suggested amounts (%)
    float denoise = 0.0f;                    // suggested from the signal-to-noise ratio (%)
    std::array<float, 4> matchEq {};
    std::array<gs::Resonance, 3> resonances {};
    int key = -1;                   // 0 = C ... 11 = B, -1 = not detected
    float levelDb = -20.0f, peakDb = -8.0f;   // typical and loud singing level after the input gain
    std::array<float, gs::learnBands> spectrumDb {};   // long-term spectrum (for reference matching)
    bool minor = false;
    juce::String voiceType, summary;
};

// Long-term 1/6-octave spectrum of an audio file (a reference song or a cappella).
bool analyseReference (const juce::File&, std::array<float, gs::learnBands>& spectrumDb, juce::String& error);

// Tone-match EQ (4 regions, dB) that moves the voice spectrum towards the reference.
// fullMix: the reference is a full song, so only the tonal tilt is trusted (half weight).
std::array<float, 4> matchToReference (const std::array<float, gs::learnBands>& voice, const std::array<float, gs::learnBands>& reference,
                                       double sampleRate, bool fullMix);

juce::String noteName (int midiNote);
} // namespace vs
