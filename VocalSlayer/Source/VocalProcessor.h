#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include "VocalEngine.h"
#include "VocalPresets.h"
#include "ai/Optimizer.h"

class VocalSlayerProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    VocalSlayerProcessor();
    ~VocalSlayerProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return (int) vs::factoryPresets().size(); }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    vs::VocalEngine engine;

    // --- Message-thread API used by the editor ---
    float getValue (int param) const { return raw[(size_t) param]->load(); }
    void setValue (int param, float plainValue);
    juce::RangedAudioParameter* getParam (int param) const;

    // Analyze and AI.
    void startAnalyze();
    void cancelAnalyze();
    bool isAnalyzing() const { return engine.isAnalyzing(); }
    float getAnalyzeProgress() const { return engine.getAnalyzeProgress(); }
    bool hasProfile() const { return profile.valid; }
    juce::String getProfileSummary() const { return apvts.state.getProperty ("profile", "").toString(); }
    void autoModule (vs::ModuleRef);           // re-derive one module from the voice profile and tempo
    bool hasAuto (vs::ModuleRef) const;
    // Style + intensity (how far the style goes), effects (delay / reverb / modulation amount)
    // and width (doubles, stereo) -> full chain fitted to the voice.
    void runAssistant (int presetIndex, float intensity, float effects = 50.0f, float width = 50.0f);
    void copyHarmonyStyleToCustom();   // turns the chosen harmony style into editable voices

    // AI fit (runs on a background thread). A take is kept, so a new style is fitted without singing again.
    bool hasAiTake() const { return aiTake != nullptr; }
    bool isAiWorking() const { return aiJob != nullptr; }
    void refitAi (float intensity = 1.0f);   // fit the current style to the kept take
    const vs::VocalEngine::LiveStatus& getLiveStatus() const { return engine.getLiveStatus(); }
    // --- The chain ---
    // Built by hand (the AI keeps its modules and order) or left to the AI (it adds the repair modules the
    // take needs and tries the orders engineers use for its de-esser and EQ).
    bool isChainManual() const { return apvts.state.getProperty ("chainManual", false); }
    void letAiChooseOrder();
    vs::Values currentValues() const;
    vs::Chain getChain() const { return vs::chainOf (currentValues()); }
    void setChain (const vs::Chain&, bool byHand, const juce::String& what = "Chain");
    // Adds a module of a type (the lowest free instance) at `index` (-1: where it usually goes), with its
    // start settings. Returns the module (invalid when the type is full or the chain is full).
    vs::ModuleRef addModule (vs::MType, int index = -1);
    void removeModule (vs::ModuleRef);
    void moveModule (vs::ModuleRef, int index);
    vs::ModuleRef duplicateModule (vs::ModuleRef);
    // BASIC knobs: the module behind a knob is added (where it usually goes) the first time it is used.
    void ensureModule (vs::MType);
    bool canAdd (vs::MType) const;
    // Name on the chain card: the user's name, or "EQ 2" (numbered in chain order).
    juce::String getModuleName (vs::ModuleRef) const;
    juce::String getCustomName (vs::ModuleRef m) const { return apvts.state.getProperty ("name" + juce::String (m.id())).toString(); }
    void renameModule (vs::ModuleRef, const juce::String&);

    // Chain templates (factory and saved by the user).
    struct ChainEntry { juce::String name, description; bool factory = true; int index = 0; juce::File file; };
    std::vector<ChainEntry> getChainList() const;
    void applyChain (const ChainEntry&);
    bool saveChain (const juce::String& name, juce::String& error);
    juce::String getChainName() const;
    // The last AI report (lines, scores), for the editor. Empty tree when there is none.
    juce::ValueTree getAiReport() const { return apvts.state.getChildWithName ("AiReport"); }

    // First-run tour: shown once per computer.
    static bool isOnboarded();
    static void setOnboarded();
    bool matchReference (const juce::File&, juce::String& message);
    juce::String getReferenceName() const { return apvts.state.getProperty ("referenceName", "").toString(); }
    void matchLoudness();                        // output gain so the integrated loudness hits the target
    void startLearnNoise();
    bool isLearningNoise() { return engine.getSpectral().isLearning(); }
    bool hasNoisePrint() { return engine.getSpectral().hasProfile(); }

    // Presets, favourites, locks, A/B.
    struct PresetEntry { juce::String name, category; bool factory; int index; juce::File file; };
    std::vector<PresetEntry> getPresetList() const;
    void applyPreset (const PresetEntry&);
    bool saveUserPreset (const juce::String& name, juce::String& error);
    juce::String getPresetName() const { return apvts.state.getProperty ("presetName", "Default").toString(); }
    bool isFavourite (const juce::String& name) const { return favourites.contains (name); }
    void toggleFavourite (const juce::String& name);
    bool isLocked (vs::ModuleRef) const;
    void setLocked (vs::ModuleRef, bool);
    void selectAB (int slot);
    void copyAToB();
    int getABSlot() const { return abSlot; }

    // UI mode (Simple / Pro) and size, stored with the project.
    bool isProMode() const { return apvts.state.getProperty ("proMode", false); }
    void setProMode (bool pro) { apvts.state.setProperty ("proMode", pro, nullptr); }
    float getUiScale() const { return (float) apvts.state.getProperty ("uiScale", 1.0f); }
    void setUiScale (float s) { apvts.state.setProperty ("uiScale", s, nullptr); }

    juce::String getStatus() const { return status; }
    int getStatusVersion() const { return statusVersion; }
    double getBpm() const { return lastBpm.load(); }

private:
    class AiJob;
    void timerCallback() override;
    void startAiJob (float intensity, const juce::String& why);
    void applyAiResult (const vs::ai::Result&);
    void restoreAiTake();
    static void migrateLegacyState (juce::XmlElement&);
    void setStatus (const juce::String&);
    void storeProfile (const vs::VoiceProfile&);
    void readProfileFromState();
    void updateLatency();
    std::vector<int> lockedIds() const;
    void resetModule (vs::ModuleRef);   // defaults, then the start settings
    void loadFavourites();
    void saveFavourites() const;

    double currentRate = 48000.0;
    int currentProgram = 0, abSlot = 0;
    std::array<juce::ValueTree, 2> abState;
    juce::String status;
    int statusVersion = 0;
    bool learnNoiseRunning = false;
    int reportedLatency = -1;
    std::atomic<double> lastBpm { 120.0 };

    vs::VoiceProfile profile;
    std::shared_ptr<const vs::ai::Recording> aiTake;
    std::shared_ptr<const vs::ai::Features> aiFeatures;
    std::unique_ptr<AiJob> aiJob;
    juce::String aiTakeEncoded;          // the take as FLAC (base64), saved with the project
    bool suppressRefit = false;
    std::array<std::atomic<float>, 9> resonanceData;
    juce::StringArray favourites;

    std::vector<std::atomic<float>*> raw;   // indexed by vs::Param
    vs::Values values {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalSlayerProcessor)
};
