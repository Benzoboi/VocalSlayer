#pragma once

#include "ai/StyleTargets.h"
#include "Params.h"
#include "VoiceAnalysis.h"
#include <atomic>

// VocalSlayer AI, step 3: decide, try on the real chain, measure, refine.
namespace vs::ai
{
struct ReportLine
{
    enum Kind { info = 0, fix, warning };
    juce::String found, action;
    Kind kind = info;
};

struct Scores { float tone = 0, sibilance = 0, dynamics = 0, recording = 0; };

struct Request
{
    Values current {};                       // the plugin's settings right now (style from the preset)
    std::vector<int> locked;                 // ids of the modules the AI must not change
    juce::String presetName = "Default", presetCategory = "Utility";
    double bpm = 120.0;
    std::vector<float> noisePrint;           // existing learned noise print (empty = none)
    bool diagnostics = false;                // fill Result::debug (development and support)
    float intensity = 1.0f;                  // how far the style goes (0..2): tonal character and compression
    bool orderManual = false;                // the user built the chain by hand: the AI keeps it (order and modules)
    // A reference song or a cappella as the tonal target (from MATCH REFERENCE). A full mix only gives
    // its broad tonal balance; a vocal stem is matched in detail.
    bool hasReference = false, referenceIsMix = true;
    std::array<float, gs::learnBands> reference {};
};

struct Result
{
    bool valid = false;
    juce::String problem;
    std::vector<std::pair<int, float>> values;   // parameter index -> plain value (only unlocked parameters)
    std::vector<float> noisePrint;               // learned from the pauses of the take (empty = keep the current one)
    VoiceProfile profile;                        // summary for the UI and the per-module AUTO buttons
    std::vector<ReportLine> report;
    Scores scores;
    float confidence = 0;
    juce::String styleName;
    StyleSuggestion suggestion;
    bool sibilanceLimited = false;               // the de-esser stopped at the limit that keeps the vowels bright
    float sibilanceBeforeDb = -100;              // S level of the finished chain without the de-esser
    float tonalErrorBeforeDb = 0, tonalErrorDb = 0, sibilanceDb = 0, sibilanceTargetDb = 0, comp1Gr = 0, comp2Gr = 0;
    double seconds = 0;
    std::vector<std::pair<juce::String, double>> timings;   // seconds per stage (diagnostics)
    juce::StringArray debug;                                 // detailed numbers when Request::diagnostics is set
};

// The whole AI fit for one take and one style. Runs on a background thread (it allocates and renders).
Result optimise (const Recording&, const Features&, const Request&, const std::atomic<bool>* cancel = nullptr);
} // namespace vs::ai
