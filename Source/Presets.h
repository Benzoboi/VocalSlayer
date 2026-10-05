#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <utility>
#include <vector>

namespace gs
{
// Parameters a preset stores. Recording-specific settings (source, input
// level, Learn results, cleanup, IR, DI + Mic alignment) are left alone, so
// switching presets never undoes the calibration for a recording.
const juce::StringArray& presetParameterIds();

struct FactoryPreset
{
    juce::String name;
    std::vector<std::pair<juce::String, double>> values;   // plain (not normalised) values
};

const std::vector<FactoryPreset>& factoryPresets();

juce::File userPresetFolder();
juce::File userIrFolder();

void applyValues (juce::AudioProcessorValueTreeState&, const std::vector<std::pair<juce::String, double>>& values);
bool saveUserPreset (juce::AudioProcessorValueTreeState&, const juce::String& name, juce::String& error);
bool loadUserPreset (juce::AudioProcessorValueTreeState&, const juce::File&);
juce::Array<juce::File> listUserPresets();
} // namespace gs
