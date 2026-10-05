#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include <utility>
#include <vector>

namespace vs
{
using ParamValues = std::vector<std::pair<juce::String, double>>;

// A preset sets the *sound* of a style. Everything that belongs to the singer, the recording or the song
// (input level, the repair modules, Analyze results, key, scale, tracking, bypass) is never touched by a
// preset.
bool isStyleParam (int index);
// The singer's modules (repair, ride, sit): the AI sets them up from the voice analysis; a preset keeps them.
bool isSingerModule (MType);

// Where a module usually goes in a vocal chain (+ ADD MODULE, the BASIC knobs, presets): a second EQ after
// the compressors, a de-esser after the compressors, the limiter last ...
int smartInsertIndex (const Chain&, MType);
// The values a module starts with when it is added by hand, so it does something useful right away.
ParamValues moduleStartValues (ModuleRef);

struct FactoryPreset
{
    juce::String name, category;
    ParamValues values;   // plain values; unlisted style params go to their defaults
    Chain chain;
};
const std::vector<FactoryPreset>& factoryPresets();
juce::StringArray presetCategories();
juce::File userPresetFolder();

// The chain a preset brings, plus the singer's and the locked modules of the current chain.
Chain mergePresetChain (const Chain& presetChain, const Chain& current, const std::vector<int>& lockedIds);
// Applies style values: every style param not listed returns to its default, except in locked modules.
void applyPresetValues (juce::AudioProcessorValueTreeState&, const ParamValues&, const std::vector<int>& lockedIds);

struct UserPreset { ParamValues values; Chain chain; };
bool saveUserPreset (juce::AudioProcessorValueTreeState&, const juce::String& name, juce::String& error);
bool readUserPreset (const juce::File&, UserPreset& out);   // 3.x presets: the chain is rebuilt from the values
juce::Array<juce::File> listUserPresets();

// Chain templates (the CHAIN menu): the modules in order, plus settings for them.
struct ChainTemplate
{
    juce::String name, description;
    Chain chain;
    ParamValues values;
};
const std::vector<ChainTemplate>& factoryChains();
juce::File userChainFolder();
juce::Array<juce::File> listUserChains();
bool saveUserChain (juce::AudioProcessorValueTreeState&, const juce::String& name, juce::String& error);
bool readUserChain (const juce::File&, ChainTemplate& out);

// VocalSlayer 3.x projects and presets: renamed ids are mapped, and the chain is rebuilt from the old fixed
// signal path (only modules that were doing something). Returns false when the values already have a chain.
bool migrateLegacyValues (ParamValues& values, Chain& chain);
} // namespace vs
