#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include <array>

class GuitarSlayerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    GuitarSlayerLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float startAngle, float endAngle, juce::Slider&) override;
};

class GuitarSlayerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GuitarSlayerEditor (GuitarSlayerProcessor&);
    ~GuitarSlayerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void setAdvancedVisible (bool);

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<APVTS::SliderAttachment> attachment;
    };

    struct Choice
    {
        juce::ComboBox box;
        std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
    };

    void timerCallback() override;
    void setupKnob (Knob&, const char* paramId, const juce::String& name, const juce::String& tip, bool large);
    void setupChoice (Choice&, const char* paramId, const juce::String& tip);
    void setupButton (juce::Button&, const juce::String& tip);
    void layoutKnob (Knob&, juce::Rectangle<int> area);
    void refreshPresets();
    void showSaveDialog();
    void chooseIrFiles();
    void chooseIrToLoad();

    GuitarSlayerProcessor& proc;
    GuitarSlayerLookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 500 };

    // Header.
    Choice source, style;
    juce::TextButton learn { "LEARN" }, bypass { "BYPASS" };
    std::unique_ptr<APVTS::ButtonAttachment> bypassAttachment;

    // Presets and A/B.
    juce::ComboBox presetBox;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" }, savePreset { "SAVE" };
    juce::TextButton slotA { "A" }, slotB { "B" }, advanced { "ADVANCED" };
    std::vector<GuitarSlayerProcessor::PresetEntry> presetEntries;
    juce::String shownPresetName;

    // Main controls.
    std::array<Knob, 7> macros;   // Body, Warmth, Sparkle, Punch, Clean, Space, Echo
    Choice reverbType, echoDiv;
    Knob input, output, noise, tame;
    Choice hum;
    juce::Label humLabel;

    // Advanced panel.
    Knob eqLow, eqMid, eqHigh, lrnLow, lrnLowMid, lrnMid, lrnHigh, blend, align;
    juce::ToggleButton useIr { "Use body IR" }, invertMic { "Invert mic polarity" };
    std::unique_ptr<APVTS::ButtonAttachment> useIrAttachment, invertAttachment;
    juce::TextButton createIr { "CREATE IR..." }, loadIr { "LOAD IR..." }, removeIr { "REMOVE" };
    juce::Label irName, resonanceText;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File pendingDiFile;
    bool advancedVisible = false;

    juce::Label statusLabel;
    int shownStatusVersion = -1;

    float inDb = -100.0f, outDb = -100.0f, grDb = 0.0f;
    juce::Rectangle<int> meterArea;

    static constexpr int simpleHeight = 520, advancedHeight = 740;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarSlayerEditor)
};
