#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"
#include "Presets.h"

namespace ParamID
{
    inline constexpr const char* source     = "source";
    inline constexpr const char* style      = "style";
    inline constexpr const char* body       = "body";
    inline constexpr const char* warmth     = "warmth";
    inline constexpr const char* sparkle    = "sparkle";
    inline constexpr const char* punch      = "punch";
    inline constexpr const char* clean      = "clean";
    inline constexpr const char* space      = "space";
    inline constexpr const char* reverbType = "reverbType";
    inline constexpr const char* echo       = "echo";
    inline constexpr const char* echoDiv    = "echoDiv";
    inline constexpr const char* hum        = "hum";
    inline constexpr const char* noise      = "noise";
    inline constexpr const char* tame       = "tame";
    inline constexpr const char* input      = "input";
    inline constexpr const char* output     = "output";
    inline constexpr const char* bypass     = "bypass";
    inline constexpr const char* eqLow      = "eqLow";
    inline constexpr const char* eqMid      = "eqMid";
    inline constexpr const char* eqHigh     = "eqHigh";
    inline constexpr const char* lrnLow     = "lrnLow";
    inline constexpr const char* lrnLowMid  = "lrnLowMid";
    inline constexpr const char* lrnMid     = "lrnMid";
    inline constexpr const char* lrnHigh    = "lrnHigh";
    inline constexpr const char* useIr      = "useIr";
    inline constexpr const char* blend      = "blend";
    inline constexpr const char* align      = "align";
    inline constexpr const char* invertMic  = "invertMic";
}

class GuitarSlayerProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    GuitarSlayerProcessor();
    ~GuitarSlayerProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    // Host program list = factory presets.
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    gs::Engine engine;

    // --- Message-thread API used by the editor ---
    void startLearn();
    void cancelLearn();
    bool isLearning() const { return engine.isLearning(); }
    float getLearnProgress() const { return engine.getLearnProgress(); }
    std::array<gs::Resonance, 3> getResonances() const;

    void loadIr (const juce::File&);
    void clearIr();
    void createIr (const juce::File& diFile, const juce::File& micFile);
    bool isBuildingIr() const { return irJob != nullptr; }
    juce::String getIrName() const;

    struct PresetEntry { juce::String name; bool factory; int index; juce::File file; };
    std::vector<PresetEntry> getPresetList() const;
    void applyPreset (const PresetEntry&);
    bool saveUserPreset (const juce::String& name, juce::String& error);
    juce::String getPresetName() const { return apvts.state.getProperty ("presetName", "Default").toString(); }

    void selectAB (int slot);
    int getABSlot() const { return abSlot; }

    // Status line: text plus a counter so the editor can tell when it changed.
    juce::String getStatus() const { return status; }
    int getStatusVersion() const { return statusVersion; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void setStatus (const juce::String&);
    void setParam (const char* id, float plainValue);
    void setResonances (const std::array<gs::Resonance, 3>&);
    void readResonancesFromState();

    struct IrJob : juce::Thread
    {
        IrJob (juce::File d, juce::File m, juce::File o) : Thread ("GuitarSlayer IR"), di (d), mic (m), out (o) {}
        void run() override { result = gs::buildBodyIr (di, mic, out); done.store (true); }
        juce::File di, mic, out;
        gs::IrBuildResult result;
        std::atomic<bool> done { false };
    };

    std::unique_ptr<IrJob> irJob;
    double currentRate = 48000.0;
    int currentProgram = 0;
    int abSlot = 0;
    std::array<juce::ValueTree, 2> abState;
    juce::String status;
    int statusVersion = 0;

    // Resonances are written on the message thread and read on the audio thread.
    std::array<std::atomic<float>, 9> resonanceData;

    // Cached parameter pointers for the audio thread.
    struct
    {
        std::atomic<float> *source, *style, *body, *warmth, *sparkle, *punch, *clean, *space, *reverbType,
                           *echo, *echoDiv, *hum, *noise, *tame, *input, *output, *bypass, *eqLow, *eqMid,
                           *eqHigh, *lrnLow, *lrnLowMid, *lrnMid, *lrnHigh, *useIr, *blend, *align, *invertMic;
    } p;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarSlayerProcessor)
};
