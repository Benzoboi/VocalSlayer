#pragma once

#include "VocalChainUi.h"

class VocalSlayerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VocalSlayerEditor (VocalSlayerProcessor&);
    ~VocalSlayerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    // Also used by the snapshot tool.
    void setProMode (bool);
    void showSimplePage (int);
    void showModule (vs::ModuleRef);
    void showSpecialPage (int special);            // vsui::ChainView::input / output
    void showModuleBrowser (bool, int insertIndex = -1);
    void showAssistant (bool);
    void showPresetBrowser (bool);
    void showTour (int page, bool remember = true);   // -1 hides it (and remembers that the tour was seen)
    void showAiReport (bool);

    static constexpr int baseWidth = 1100, baseHeight = 790;

private:

    struct BigKnob
    {
        std::unique_ptr<vsui::ParamKnob> knob;
        std::unique_ptr<vsui::ParamChoice> choice;
        bool macro = false;   // 50 % = neutral (words: Less / Balanced / More)
    };

    struct ModulePage;

    void timerCallback() override;
    void buildSimple();
    void buildPro();
    std::unique_ptr<ModulePage> buildModulePage (vs::ModuleRef);
    std::unique_ptr<ModulePage> buildSpecialPage (int special);
    std::unique_ptr<ModulePage> buildEmptyPage();
    void showPage (std::unique_ptr<ModulePage>);
    void updateModuleHeader();
    void buildEqBandPanel (int band);
    void layoutSimple();
    void updateEffectiveRings();
    void updateWords();
    void updateHelp();
    void applyTheme();
    void paintRoot (juce::Graphics&);
    void showSaveDialog();
    void chooseReference();

    VocalSlayerProcessor& proc;
    vsui::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 1800 };

    // Everything is laid out at base size inside root, which is scaled to the window.
    struct Root : juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    } root;

    // Header.
    juce::TextButton basicButton { "BASIC" }, proButton { "PRO" }, analyze { "ANALYZE VOICE" }, assistant { "AI ASSISTANT" },
                     tracking { "TRACKING" }, bypass { "BYPASS" }, undo { "UNDO" }, redo { "REDO" }, help { "?" };
    std::unique_ptr<vsui::APVTS::ButtonAttachment> trackingAttachment, bypassAttachment;

    // Presets.
    juce::TextButton presetButton, prevPreset { "<" }, nextPreset { ">" }, favourite { "FAV" }, savePreset { "SAVE" },
                     slotA { "A" }, slotB { "B" }, copyAB { "A>B" };
    juce::Label modeInfo;

    // Pitch strip.
    std::unique_ptr<vsui::ParamChoice> keyChoice, scaleChoice;

    // Basic mode: guided steps and three pages of big knobs.
    std::array<juce::TextButton, 3> steps;
    std::array<juce::TextButton, 3> simpleTabs;
    int simplePage = 0;
    std::vector<std::vector<BigKnob>> simpleRows[3];
    std::unique_ptr<vsui::ParamToggle> robotToggle;
    juce::Label sitInfo;

    // Pro mode: the chain on the left, the page of the chosen module on the right.
    std::unique_ptr<vsui::ChainView> chainView;
    std::unique_ptr<vsui::ModuleBrowser> moduleBrowser;
    vs::ModuleRef shownModule;
    int shownSpecial = 0;
    juce::Label moduleTitle, moduleDescription;
    juce::ComboBox roleBox;
    std::unique_ptr<vsui::APVTS::ComboBoxAttachment> roleAttachment;
    juce::TextButton powerButton { "ON" }, autoButton { "AUTO" }, lockButton { "LOCK" }, resetButton { "RESET" }, listenButton { "LISTEN" },
                     removeButton { "REMOVE" };
    std::unique_ptr<vsui::APVTS::ButtonAttachment> powerAttachment;
    juce::Viewport viewport;
    std::unique_ptr<ModulePage> modulePage;
    ModulePage* modulePagePending = nullptr;
    vsui::ParamPanel* currentPanel = nullptr;
    std::unique_ptr<vsui::EqGraph> eqGraph;
    std::unique_ptr<vsui::PitchGraph> pitchGraph;
    std::unique_ptr<vsui::Goniometer> goniometer;
    std::unique_ptr<vsui::GrHistory> grHistory;
    std::unique_ptr<vsui::ParamPanel> eqBandPanel;
    std::array<juce::TextButton, 8> bandButtons;
    juce::TextButton soloButton { "SOLO" }, learnNoise { "LEARN NOISE" }, referenceButton { "MATCH REFERENCE..." },
                     editHarmony { "EDIT STYLE AS CUSTOM" }, emptyAdd { "+ ADD YOUR FIRST MODULE" };
    std::vector<std::unique_ptr<juce::TextButton>> templateButtons;
    juce::Label resonanceInfo, loudnessInfo, imagerInfo, emptyInfo, emptyTitle, templateCaption;
    std::vector<std::unique_ptr<vsui::ParamToggle>> noteToggles;
    int eqInstance = 0;                      // the EQ on the current page (0-7)
    juce::Slider mixSlider;                  // MIX of the module on the current page
    std::unique_ptr<vsui::APVTS::SliderAttachment> mixAttachment;
    void showUnitMenu (vs::ModuleRef);
    void showChainMenu();
    void showSaveChainDialog();
    void showRenameDialog (vs::ModuleRef);
    void addChainItems (juce::PopupMenu&, const std::vector<VocalSlayerProcessor::ChainEntry>&);

    // Help bar and bottom bar.
    juce::Label helpLabel;
    juce::String shownHelp;
    juce::Slider inputSlider, outputSlider, lufsTarget;
    std::unique_ptr<vsui::APVTS::SliderAttachment> inputAttachment, outputAttachment, lufsAttachment;
    juce::TextButton matchLoudness { "MATCH" }, lufsReset { "RESET" };
    int shownStatusVersion = -1;
    juce::String statusText;
    int statusHold = 0;

    // Overlays.
    Root assistantPanel;
    juce::ComboBox assistantStyle;
    juce::Slider assistantIntensity, assistantEffects, assistantWidth;
    juce::Label assistantTitle, assistantInfo, intensityLabel, effectsLabel, widthLabel;
    juce::TextButton assistantApply { "BUILD MY CHAIN" }, assistantReference { "MATCH A REFERENCE SONG..." }, assistantClose { "CLOSE" };
    bool assistantUsed = false;

    std::unique_ptr<vsui::PresetBrowser> presetBrowser;

    // AI: live checklist while the take is recorded, and the report of the fit.
    void paintListenPanel (juce::Graphics&);

    void paintReportPanel (juce::Graphics&);
    Root listenPanel;
    juce::TextButton listenCancel { "CANCEL" };
    Root reportPanel;
    struct ReportLines : juce::Component
    {
        juce::ValueTree report;
        static constexpr int lineHeight = 44;
        void paint (juce::Graphics&) override;
    } reportLines;
    juce::Viewport reportView;
    juce::TextButton reportButton { "AI REPORT" }, reportClose { "CLOSE" }, reportRefit { "FIT AGAIN" }, reportTry;
    int shownReportVersion = -1;
    bool reportWanted = false;   // open the report when the fit of a new take arrives

    Root tourPanel;
    juce::Label tourTitle, tourText;
    juce::TextButton tourNext { "NEXT" }, tourSkip { "SKIP" };
    int tourPage = -1;

    std::unique_ptr<juce::FileChooser> chooser;
    bool proMode = false;

    // Meter state.
    float inDb = -100.0f, outDb = -100.0f, grDb = 0.0f, deessDb = 0.0f, limDb = 0.0f;
    float shownMidi = 0.0f, shownTarget = 0.0f;
    bool shownVoiced = false;
    float shownCorrelation = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalSlayerEditor)
};
