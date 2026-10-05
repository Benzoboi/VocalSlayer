#include "VocalEditor.h"

using namespace vsui;
using namespace vs;

namespace
{
const juce::Rectangle<int> tunerPanel  { 16, 86, 1068, 50 };
const juce::Rectangle<int> stepsRow    { 16, 142, 1068, 30 };
const juce::Rectangle<int> simplePageR { 16, 208, 1068, 446 };
const juce::Rectangle<int> chainArea   { 16, 142, 264, 512 };
const juce::Rectangle<int> proPage     { 288, 142, 796, 512 };
const juce::Rectangle<int> helpBar     { 16, 658, 1068, 26 };
const juce::Rectangle<int> bottomBar   { 16, 690, 1068, 94 };
const juce::Rectangle<int> tourCard    { 240, 190, 620, 330 };

juce::String noteText (float midi)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int n = (int) std::lround (midi);
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1);
}

juce::String tickMark() { return juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x93")); }

// The module behind a BASIC knob (added to the chain the first time the knob is used).
MType basicTarget (int param)
{
    switch (param)
    {
        case pMClean:    return MType::cleanEq;
        case pMDeess:    return MType::deesser;
        case pMCompress: return MType::comp;
        case pMBody: case pMPresence: case pMAir: return MType::eq;
        default:         return paramTable()[(size_t) param].type;
    }
}
}

// A Pro module page: optional widgets on top, the EQ band panel, then the controls.
struct VocalSlayerEditor::ModulePage : juce::Component
{
    std::unique_ptr<ParamPanel> panel;
    ParamPanel* bandPanel = nullptr;
    bool bandPanelSlot = false;
    int top = 0;

    void relayout (int width)
    {
        int y = top;
        if (bandPanel != nullptr)
        {
            bandPanel->setBounds (0, y, width, bandPanel->getRequiredHeight (width));
            y += bandPanel->getHeight();
        }
        panel->setBounds (0, y, width, panel->getRequiredHeight (width));
        setSize (width, y + panel->getHeight() + 8);
    }
};

VocalSlayerEditor::VocalSlayerEditor (VocalSlayerProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    proMode = proc.isProMode();
    theme() = makeTheme (! proMode);
    lnf.applyTheme();
    setLookAndFeel (&lnf);
    addAndMakeVisible (root);
    root.setBounds (0, 0, baseWidth, baseHeight);
    root.painter = [this] (juce::Graphics& g) { paintRoot (g); };

    auto add = [this] (juce::Component& c, const juce::String& tip = {})
    {
        if (auto* s = dynamic_cast<juce::SettableTooltipClient*> (&c); s != nullptr && tip.isNotEmpty()) s->setTooltip (tip);
        root.addAndMakeVisible (c);
    };

    // --- Header ---
    add (basicButton, "BASIC: a few big knobs with plain names. The AI takes care of the details.");
    add (proButton, "PRO: every module with every parameter, for full control.");
    for (auto* b : { &basicButton, &proButton }) { b->setRadioGroupId (2001); b->setClickingTogglesState (true); }
    basicButton.onClick = [this] { setProMode (false); };
    proButton.onClick = [this] { setProMode (true); };
    add (analyze, "Step 1: sing for about 15 seconds. The AI learns your voice (range, key, sibilance, noise, "
                  "plosives, resonances) and sets up cleanup, tune, EQ, de-esser and dynamics for it. Click again to cancel.");
    analyze.onClick = [this]
    {
        if (proc.isAnalyzing()) { proc.cancelAnalyze(); reportWanted = false; }
        else { proc.startAnalyze(); reportWanted = true; }
    };
    add (assistant, "Step 2: pick a style, how strong it should be, how much effect and how wide. The AI builds the whole chain.");
    assistant.onClick = [this] { showAssistant (! assistantPanel.isVisible()); };
    add (tracking, "Tracking mode for recording: zero latency. Tune, pitch effects, spectral cleanup and de-click pause.");
    tracking.setClickingTogglesState (true);
    trackingAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, paramId (pTracking), tracking);
    add (bypass, "Compare with the raw vocal at the same loudness.");
    bypass.setClickingTogglesState (true);
    bypassAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, paramId (pBypass), bypass);
    add (undo, "Undo the last change.");
    add (redo, "Redo.");
    add (help, "Show the quick tour again.");
    undo.onClick = [this] { proc.undoManager.undo(); };
    redo.onClick = [this] { proc.undoManager.redo(); };
    help.onClick = [this] { showTour (0); };

    // --- Presets ---
    add (presetButton, "Browse and search presets by style. Presets never change your voice analysis, cleanup, key or locked modules.");
    presetButton.onClick = [this] { showPresetBrowser (true); };
    auto step = [this] (int delta)
    {
        const auto list = proc.getPresetList();
        if (list.empty()) return;
        int index = 0;
        for (size_t i = 0; i < list.size(); ++i) if (list[i].name == proc.getPresetName()) index = (int) i;
        index = (index + delta + (int) list.size()) % (int) list.size();
        proc.applyPreset (list[(size_t) index]);
    };
    add (prevPreset, "Previous preset.");
    add (nextPreset, "Next preset.");
    prevPreset.onClick = [step] { step (-1); };
    nextPreset.onClick = [step] { step (1); };
    add (favourite, "Mark this preset as a favourite.");
    favourite.onClick = [this] { proc.toggleFavourite (proc.getPresetName()); };
    add (savePreset, "Save the current sound as your own preset.");
    savePreset.onClick = [this] { showSaveDialog(); };
    add (slotA, "A/B: two independent settings to compare.");
    add (slotB, "A/B: two independent settings to compare.");
    add (copyAB, "Copy the current slot into the other one.");
    slotA.onClick = [this] { proc.selectAB (0); };
    slotB.onClick = [this] { proc.selectAB (1); };
    copyAB.onClick = [this] { proc.copyAToB(); };
    modeInfo.setFont (juce::FontOptions (12.0f));
    modeInfo.setJustificationType (juce::Justification::centredRight);
    add (modeInfo);

    // --- Pitch strip ---
    keyChoice = std::make_unique<ParamChoice> (proc.apvts, pKey, "", "Key of the song. Analyze finds it. Tune and the harmony voices use it.");
    scaleChoice = std::make_unique<ParamChoice> (proc.apvts, pScale, "", "Which notes Tune and harmonies use. Custom: pick notes in the Tune module.");
    add (*keyChoice);
    add (*scaleChoice);

    // --- Help and bottom bar ---
    helpLabel.setFont (juce::FontOptions (13.0f));
    helpLabel.setJustificationType (juce::Justification::centredLeft);
    add (helpLabel);
    auto setupBar = [this, &add] (juce::Slider& s, int param, std::unique_ptr<APVTS::SliderAttachment>& att, const juce::String& tip)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        add (s, tip);
        att = std::make_unique<APVTS::SliderAttachment> (proc.apvts, paramId (param), s);
    };
    setupBar (inputSlider, pInput, inputAttachment, "Input level into the plugin. Analyze sets it for you.");
    setupBar (outputSlider, pOutput, outputAttachment, "Output level of the plugin.");
    setupBar (lufsTarget, pLufsTarget, lufsAttachment, "Loudness target used by MATCH.");
    add (matchLoudness, "Set the output so the measured integrated loudness hits the target (play the song first).");
    add (lufsReset, "Restart the loudness measurement.");
    matchLoudness.onClick = [this] { proc.matchLoudness(); };
    lufsReset.onClick = [this] { proc.engine.getLoudness().resetRequested.store (true); };

    buildSimple();
    buildPro();

    // --- AI Assistant ---
    root.addChildComponent (assistantPanel);
    assistantPanel.setBounds (230, 150, 640, 420);
    assistantPanel.painter = [] (juce::Graphics& g)
    {
        g.setColour (theme().panel2);
        g.fillRoundedRectangle (juce::Rectangle<float> (0, 0, 640, 420), 12.0f);
        g.setColour (theme().accent2.withAlpha (0.8f));
        g.drawRoundedRectangle (juce::Rectangle<float> (1, 1, 638, 418), 12.0f, 2.0f);
    };
    for (auto* c : std::initializer_list<juce::Component*> { &assistantTitle, &assistantInfo, &assistantStyle, &assistantIntensity, &assistantEffects,
                                                              &assistantWidth, &intensityLabel, &effectsLabel, &widthLabel, &assistantApply,
                                                              &assistantReference, &assistantClose })
        assistantPanel.addAndMakeVisible (*c);
    assistantTitle.setText ("AI ASSISTANT", juce::dontSendNotification);
    assistantTitle.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    assistantInfo.setFont (juce::FontOptions (13.0f));
    assistantInfo.setJustificationType (juce::Justification::topLeft);
    assistantInfo.setText ("Tell the AI what you want and it builds the whole chain, fitted to your voice "
                           "(run ANALYZE VOICE first for the best result).\n\nOr match the vocal sound of a song you like.",
                           juce::dontSendNotification);
    {
        const auto& presets = factoryPresets();
        for (const auto& cat : presetCategories())
        {
            assistantStyle.addSectionHeading (cat);
            for (size_t i = 0; i < presets.size(); ++i)
                if (presets[i].category == cat) assistantStyle.addItem (presets[i].name, (int) i + 1);
        }
        assistantStyle.setSelectedId (2, juce::dontSendNotification);
        assistantStyle.setTooltip ("The style the AI builds.");
    }
    auto setupAssistSlider = [] (juce::Slider& s, juce::Label& l, const juce::String& name, const juce::String& tip)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setRange (0.0, 100.0, 1.0);
        s.setValue (50.0);
        s.setTextValueSuffix ("%");
        s.setTooltip (tip);
        l.setText (name, juce::dontSendNotification);
        l.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    };
    setupAssistSlider (assistantIntensity, intensityLabel, "INTENSITY", "How far the style goes: tone, compression, character.");
    setupAssistSlider (assistantEffects, effectsLabel, "EFFECTS", "How much delay, reverb and modulation.");
    setupAssistSlider (assistantWidth, widthLabel, "WIDTH", "How wide the vocal is: doubles, stereoize, harmony spread.");
    assistantApply.setTooltip ("Build the whole chain in this style, fitted to your voice.");
    assistantApply.onClick = [this]
    {
        proc.undoManager.beginNewTransaction ("AI Assistant");
        proc.runAssistant (assistantStyle.getSelectedId() - 1, (float) assistantIntensity.getValue(),
                           (float) assistantEffects.getValue(), (float) assistantWidth.getValue());
        assistantUsed = true;
        showAssistant (false);
    };
    assistantReference.setTooltip ("Match the tone of your voice to a song or a cappella you like.");
    assistantReference.onClick = [this] { chooseReference(); };
    assistantClose.onClick = [this] { showAssistant (false); };

    // --- Preset browser ---
    presetBrowser = std::make_unique<PresetBrowser> (proc);
    root.addChildComponent (*presetBrowser);
    presetBrowser->setBounds (250, 120, 600, 480);

    // --- AI: live checklist while analysing, report after the fit ---
    root.addChildComponent (listenPanel);
    listenPanel.setBounds (250, 170, 600, 330);
    listenPanel.painter = [this] (juce::Graphics& g) { paintListenPanel (g); };
    listenPanel.addAndMakeVisible (listenCancel);
    listenCancel.setBounds (480, 282, 100, 30);
    listenCancel.setTooltip ("Stop listening without changing anything.");
    listenCancel.onClick = [this] { proc.cancelAnalyze(); reportWanted = false; };

    root.addChildComponent (reportPanel);
    reportPanel.setBounds (190, 110, 720, 540);
    reportPanel.painter = [this] (juce::Graphics& g) { paintReportPanel (g); };
    reportPanel.addAndMakeVisible (reportView);
    reportView.setBounds (20, 196, 680, 6 * ReportLines::lineHeight);
    reportView.setViewedComponent (&reportLines, false);
    reportView.setScrollBarsShown (true, false);
    reportView.setScrollBarThickness (8);
    for (auto* b : { &reportRefit, &reportTry, &reportClose }) reportPanel.addAndMakeVisible (*b);
    reportRefit.setBounds (20, 490, 140, 32);
    reportTry.setBounds (170, 490, 300, 32);
    reportClose.setBounds (600, 490, 100, 32);
    reportRefit.setTooltip ("Fit the current style to your take again (no need to sing again).");
    reportRefit.onClick = [this] { proc.refitAi(); };
    reportTry.setTooltip ("Load the style the AI suggests for your voice. It is fitted to your take right away.");
    reportTry.onClick = [this]
    {
        const auto name = proc.getAiReport().getProperty ("suggestion").toString();
        for (const auto& e : proc.getPresetList())
            if (e.name == name) { proc.applyPreset (e); break; }
    };
    reportClose.onClick = [this] { showAiReport (false); };
    root.addChildComponent (reportButton);
    reportButton.setTooltip ("What the AI found in your take and what it set, with scores.");
    reportButton.onClick = [this] { showAiReport (! reportPanel.isVisible()); };
    shownReportVersion = (int) proc.getAiReport().getProperty ("version", -1);

    // --- Quick tour ---
    root.addChildComponent (tourPanel);
    tourPanel.setBounds (0, 0, baseWidth, baseHeight);   // full size: dims everything behind the card
    tourPanel.painter = [this] (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.55f));
        g.setOrigin (tourCard.getPosition());
        g.setColour (theme().panel2);
        g.fillRoundedRectangle (juce::Rectangle<float> (0, 0, 620, 330), 14.0f);
        g.setColour (theme().accent2);
        g.drawRoundedRectangle (juce::Rectangle<float> (1, 1, 618, 328), 14.0f, 2.0f);
        for (int i = 0; i < 3; ++i)
        {
            g.setColour (i == tourPage ? theme().accent2 : theme().track);
            g.fillEllipse (285.0f + (float) i * 20.0f, 292.0f, 10.0f, 10.0f);
        }
    };
    for (auto* c : std::initializer_list<juce::Component*> { &tourTitle, &tourText, &tourNext, &tourSkip }) tourPanel.addAndMakeVisible (*c);
    tourTitle.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    tourText.setFont (juce::FontOptions (15.0f));
    tourText.setJustificationType (juce::Justification::topLeft);
    tourNext.onClick = [this] { showTour (tourPage + 1); };
    tourSkip.onClick = [this] { showTour (-1); };

    setProMode (proMode);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / baseHeight);
    setResizeLimits (baseWidth * 3 / 5, baseHeight * 3 / 5, baseWidth * 2, baseHeight * 2);
    const float scale = juce::jlimit (0.6f, 2.0f, proc.getUiScale());
    setSize (juce::roundToInt (baseWidth * scale), juce::roundToInt (baseHeight * scale));
    addMouseListener (this, true);
    if (! VocalSlayerProcessor::isOnboarded()) showTour (0);
    timerCallback();   // fill labels, words and steps right away
    startTimerHz (30);
}

VocalSlayerEditor::~VocalSlayerEditor()
{
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void VocalSlayerEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.eventComponent == &moduleTitle && shownModule.valid()) showRenameDialog (shownModule);
}

void VocalSlayerEditor::mouseDown (const juce::MouseEvent&)
{
    proc.undoManager.beginNewTransaction();   // every click-drag becomes one undo step
}

// --- Basic mode --------------------------------------------------------------

void VocalSlayerEditor::buildSimple()
{
    const char* stepNames[] = { "1  ANALYZE YOUR VOICE", "2  PICK A STYLE", "3  FINE-TUNE WITH THE KNOBS" };
    const char* stepTips[] = { "Step 1: sing for about 15 seconds. The AI learns your voice and sets up the chain.",
                               "Step 2: open the AI Assistant (or pick a preset) to choose the sound you want.",
                               "Step 3: turn the big knobs below until it sounds right. Point at a knob to see what it does." };
    for (int i = 0; i < 3; ++i)
    {
        auto& s = steps[(size_t) i];
        s.setButtonText (stepNames[i]);
        s.setTooltip (stepTips[i]);
        root.addChildComponent (s);
    }
    steps[0].onClick = [this] { if (! proc.isAnalyzing()) { proc.startAnalyze(); reportWanted = true; } };
    steps[1].onClick = [this] { showAssistant (true); };
    steps[2].onClick = [this] { showSimplePage (0); };

    const char* tabNames[] = { "MIX", "CLEANUP", "CREATIVE" };
    const char* tabTips[] = { "The main sound: tuning, tone, compression and effects.",
                              "Repair the recording: noise, room, harsh peaks, breaths, clicks and pops.",
                              "Play: pitch, formant, harmonies, fan, modulation, stutter, filter and reverse." };
    for (int i = 0; i < 3; ++i)
    {
        auto& t = simpleTabs[(size_t) i];
        t.setButtonText (tabNames[i]);
        t.setTooltip (tabTips[i]);
        t.setRadioGroupId (1001);
        t.setClickingTogglesState (true);
        t.onClick = [this, i] { showSimplePage (i); };
        root.addChildComponent (t);
    }

    struct Def { int param; const char* label; const char* sub; const char* tip; int choice; bool macro; };
    auto row = [this] (int page, const std::vector<Def>& defs)
    {
        std::vector<BigKnob> r;
        for (const auto& d : defs)
        {
            BigKnob b;
            b.knob = std::make_unique<ParamKnob> (proc.apvts, d.param, d.label, d.tip, true, d.sub);
            if (const auto target = basicTarget (d.param); target != MType::none)
                b.knob->slider.onDragStart = [this, target] { proc.ensureModule (target); };   // the knob's module joins the chain
            b.macro = d.macro;
            root.addChildComponent (*b.knob);
            if (d.choice >= 0)
            {
                b.choice = std::make_unique<ParamChoice> (proc.apvts, d.choice, "", d.tip);
                root.addChildComponent (*b.choice);
            }
            r.push_back (std::move (b));
        }
        simpleRows[page].push_back (std::move (r));
    };

    row (0, { { pTune, "TUNE", "pitch correction", "Pitch correction. Low: natural. Middle: tight pop. High: hard, robotic trap tune.", -1, false },
              { pMClean, "CLEAN", "less mud & boxiness", "Cleans up muddy, boxy and nasal sound. The middle is what the AI set; turn for more or less.", -1, true },
              { pMDeess, "DE-ESS", "softer S sounds", "Softens harsh S and SH sounds. Middle = as set by the AI.", -1, true },
              { pMCompress, "COMPRESS", "even & upfront", "Makes the level even and brings the voice forward. Middle = as set by the AI.", -1, true },
              { pMBody, "BODY", "warmth", "Warmth and chest in the voice. Middle = as set by the AI.", -1, true },
              { pMPresence, "PRESENCE", "clear words", "Brings the voice forward so words are clear. Middle = as set by the AI.", -1, true },
              { pMAir, "AIR", "sparkle on top", "Expensive-sounding top end. Harsh S sounds are caught automatically. Middle = as set by the AI.", -1, true } });
    row (0, { { pGrit, "GRIT", "saturation", "Adds warmth, crunch or distortion. Pick the character below.", pGritMode, false },
              { pDouble, "DOUBLE", "double-tracked", "Adds copies of the voice left and right, like a double-tracked vocal.", -1, false },
              { pEcho, "ECHO", "delay", "Echo in time with the song. Pick the timing below. It steps back while you sing.", pDelayDivL, false },
              { pSpace, "SPACE", "reverb", "Reverb. Pick the room below. It steps back while you sing.", pRevAlgo, false },
              { pStereoize, "WIDE", "stereo width", "Spreads the voice across the stereo field. It stays safe in mono.", -1, false },
              { pExciter, "SHINE", "new harmonics", "Adds new high harmonics for shine without harshness.", -1, false } });
    row (1, { { pDenoise, "DENOISE", "remove noise", "Removes steady background noise (fans, hiss, hum) even while you sing.", -1, false },
              { pDeroom, "DE-ROOM", "less room echo", "Reduces the sound of the room for a drier, closer vocal.", -1, false },
              { pSmooth, "SMOOTH", "calm harsh peaks", "Calms harsh, piercing frequencies only when they poke out.", -1, false },
              { pBreath, "BREATH", "quieter breaths", "Turns breaths down (not out), so they stay natural.", -1, false },
              { pDeclick, "DE-CLICK", "mouth clicks", "Removes mouth clicks and lip smacks.", -1, false },
              { pDeplosive, "PLOSIVE", "P & B pops", "Catches the low pops of P and B sounds.", -1, false } });
    row (1, { { pSit, "SIT", "fit on the beat", "Makes the vocal sit on the beat: lifts it where the beat covers it. Needs the beat on the sidechain.", -1, false },
              { pGate, "GATE", "silence the gaps", "Silences room noise between phrases. Fully left = off.", -1, false },
              { pRide, "RIDE", "even level", "Rides the level like an engineer on the fader.", -1, false } });
    row (2, { { pPitch, "PITCH", "higher / lower", "Shifts the whole voice up or down, up to an octave.", -1, false },
              { pFormant, "FORMANT", "voice character", "Changes the character without changing the pitch: left deep and big, right small and bright.", -1, false },
              { pHarmony, "HARMONY", "extra voices", "Adds harmony voices in the key of the song. Pick the style below.", pHarmonyType, false },
              { pFan, "FAN", "fan effect", "The sound of singing into a spinning fan.", -1, false } });
    row (2, { { pMod, "MOD", "movement", "Chorus, flanger or phaser. Pick the type below.", pModType, false },
              { pStutter, "STUTTER", "beat repeat", "Repeats slices in time with the song. Pick the rate below.", pStutterRate, false },
              { pFilter, "FILTER", "dark / phone", "Left: dark and muffled. Right: telephone. Great to automate.", -1, false },
              { pReverse, "REVERSE", "reverse swell", "A reverse reverb that swells up behind the voice.", -1, false } });

    robotToggle = std::make_unique<ParamToggle> (proc.apvts, pRobot, "ROBOT", "The whole performance on one note (set the note in PRO > PITCH FX).");
    root.addChildComponent (*robotToggle);
    sitInfo.setFont (juce::FontOptions (13.0f));
    sitInfo.setJustificationType (juce::Justification::topLeft);
    root.addChildComponent (sitInfo);
}

void VocalSlayerEditor::layoutSimple()
{
    auto area = simplePageR.reduced (10, 6);
    for (int p = 0; p < 3; ++p)
    {
        auto rows = area.withTrimmedTop (16);
        for (size_t r = 0; r < simpleRows[p].size(); ++r)
        {
            auto rowArea = (r == 0 ? rows.removeFromTop (206) : rows).reduced (0, 2);
            if (r == 1) rowArea.removeFromTop (14);
            const int colW = rowArea.getWidth() / 7;
            for (auto& b : simpleRows[p][r])
            {
                auto col = rowArea.removeFromLeft (colW).reduced (4, 0);
                auto combo = col.removeFromBottom (28);
                b.knob->setBounds (col);
                if (b.choice != nullptr) b.choice->setBounds (combo.reduced (4, 1));
            }
            if (p == 2 && r == 0) robotToggle->setBounds (rowArea.removeFromLeft (colW).withSizeKeepingCentre (colW - 20, 36));
            if (p == 1 && r == 1) sitInfo.setBounds (rowArea.reduced (14, 30));
        }
    }
}

void VocalSlayerEditor::showSimplePage (int page)
{
    simplePage = juce::jlimit (0, 2, page);
    simpleTabs[(size_t) simplePage].setToggleState (true, juce::dontSendNotification);
    for (int p = 0; p < 3; ++p)
        for (auto& r : simpleRows[p])
            for (auto& b : r)
            {
                b.knob->setVisible (! proMode && p == simplePage);
                if (b.choice) b.choice->setVisible (! proMode && p == simplePage);
            }
    robotToggle->setVisible (! proMode && simplePage == 2);
    sitInfo.setVisible (! proMode && simplePage == 1);
    if (! proMode) updateWords();
    root.repaint();
}

// --- Pro mode ----------------------------------------------------------------

void VocalSlayerEditor::buildPro()
{
    chainView = std::make_unique<ChainView> (proc);
    root.addChildComponent (*chainView);
    chainView->onSelect = [this] (ModuleRef m) { showModule (m); };
    chainView->onSpecial = [this] (int special) { showSpecialPage (special); };
    chainView->onAdd = [this] (int index) { showModuleBrowser (true, index); };
    chainView->onContextMenu = [this] (ModuleRef m) { showUnitMenu (m); };
    chainView->onRename = [this] (ModuleRef m) { showRenameDialog (m); };
    chainView->onChainMenu = [this] { showChainMenu(); };

    moduleBrowser = std::make_unique<ModuleBrowser> (proc);
    root.addChildComponent (*moduleBrowser);
    moduleBrowser->onClose = [this] { showModuleBrowser (false); };
    moduleBrowser->onPick = [this] (MType t, int index)
    {
        const auto m = proc.addModule (t, index);
        showModuleBrowser (false);
        if (m.valid())
        {
            chainView->refresh();
            chainView->scrollTo (m);
            showModule (m);
        }
    };

    moduleTitle.setFont (juce::FontOptions (19.0f, juce::Font::bold));
    moduleTitle.setTooltip ("Double-click to rename this module.");
    moduleTitle.addMouseListener (this, false);
    moduleDescription.setFont (juce::FontOptions (12.0f));
    for (auto* c : std::initializer_list<juce::Component*> { &moduleTitle, &moduleDescription, &roleBox, &powerButton, &autoButton, &lockButton,
                                                             &resetButton, &listenButton, &removeButton, &mixSlider })
        root.addChildComponent (*c);
    roleBox.setTooltip ("What the AI does with this module. Manual: it is yours and the AI never changes it.");
    powerButton.setClickingTogglesState (true);
    powerButton.setTooltip ("Switch the module on or off (it stays in the chain).");
    autoButton.setTooltip ("AI: set this module up again from your voice analysis and the song tempo.");
    autoButton.onClick = [this]
    {
        proc.undoManager.beginNewTransaction ("Auto");
        proc.autoModule (shownModule);
    };
    lockButton.setTooltip ("Lock: presets, the AI Assistant and the AI leave this module exactly as it is.");
    lockButton.setClickingTogglesState (true);
    lockButton.onClick = [this] { proc.setLocked (shownModule, lockButton.getToggleState()); chainView->refresh(); };
    resetButton.setTooltip ("Reset every setting of this module to its start values.");
    resetButton.onClick = [this]
    {
        proc.undoManager.beginNewTransaction ("Reset module");
        const auto& table = paramTable();
        for (int i : paramsOf (shownModule))
            if (i != onParamOf (shownModule) && i != pKey && i != pScale && ! (i >= pNote0 && i <= pNote11) && ! (i >= pMatchLow && i <= pMatchHigh))
                proc.setValue (i, table[(size_t) i].def);
        for (const auto& [id, value] : moduleStartValues (shownModule))
            if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
        proc.setValue (mixParamOf (shownModule), 100.0f);
    };
    listenButton.setTooltip ("LISTEN: hear only what this module removes or adds.");
    listenButton.setClickingTogglesState (true);
    listenButton.onClick = [this] { proc.setValue (pListenModule, listenButton.getToggleState() ? (float) shownModule.id() : 0.0f); };
    removeButton.setTooltip ("Take this module out of the chain.");
    removeButton.onClick = [this]
    {
        const auto chain = proc.getChain();
        const int i = chain.indexOf (shownModule);
        proc.removeModule (shownModule);
        const auto now = proc.getChain();
        chainView->refresh();
        if (now.size == 0) showModule ({});
        else showModule (now[juce::jlimit (0, now.size - 1, i)]);
    };
    mixSlider.setSliderStyle (juce::Slider::LinearBar);
    mixSlider.setTooltip ("MIX: how much of this module you hear. Below 100 % it runs in parallel with the signal before it "
                          "(parallel compression, a touch of saturation ...).");

    root.addChildComponent (viewport);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (8);

    learnNoise.setTooltip ("Play 2 seconds of room noise without singing: Denoise then uses exactly that noise print.");
    learnNoise.onClick = [this] { proc.startLearnNoise(); };
    referenceButton.setTooltip ("Match your voice's tone to a reference song or a cappella (run ANALYZE VOICE first).");
    referenceButton.onClick = [this] { chooseReference(); };
    editHarmony.setTooltip ("Copy the chosen harmony style into the four voices below so you can edit every detail.");
    editHarmony.onClick = [this]
    {
        proc.undoManager.beginNewTransaction ("Edit harmony style");
        proc.copyHarmonyStyleToCustom();
    };
    soloButton.setTooltip ("Solo: hear only the frequencies of the selected band, to find the exact spot.");
    soloButton.setClickingTogglesState (true);
    soloButton.onClick = [this]
    {
        const int band = eqGraph != nullptr ? eqGraph->selected : 0;
        proc.setValue (pEqSolo, soloButton.getToggleState() ? (float) (eqInstance * numEqBands + band + 1) : 0.0f);
    };
    for (int b = 0; b < 8; ++b)
    {
        auto& bb = bandButtons[(size_t) b];
        bb.setButtonText (juce::String (b + 1));
        bb.setTooltip ("Edit band " + juce::String (b + 1) + ".");
        bb.setRadioGroupId (4001);
        bb.setClickingTogglesState (true);
        bb.onClick = [this, b] { if (eqGraph) eqGraph->selected = b; buildEqBandPanel (b); };
    }
    for (auto* l : { &resonanceInfo, &loudnessInfo, &imagerInfo, &emptyInfo })
    {
        l->setFont (juce::FontOptions (13.0f));
        l->setJustificationType (juce::Justification::centredLeft);
    }
    emptyTitle.setFont (juce::FontOptions (24.0f, juce::Font::bold));
    templateCaption.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    emptyAdd.setColour (juce::TextButton::buttonColourId, theme().accent);
    emptyAdd.setTooltip ("Pick a module from the list; it goes where it usually sits in a vocal chain.");
    emptyAdd.onClick = [this] { showModuleBrowser (true, -1); };
    const auto chains = proc.getChainList();
    for (size_t i = 0; i < chains.size(); ++i)
    {
        if (! chains[i].factory || chains[i].name == "Empty") continue;
        auto b = std::make_unique<juce::TextButton> (chains[i].name);
        b->setTooltip (chains[i].description);
        const auto entry = chains[i];
        b->onClick = [this, entry] { proc.applyChain (entry); chainView->refresh(); const auto c = proc.getChain(); if (c.size > 0) showModule (c[0]); };
        templateButtons.push_back (std::move (b));
    }
}

// A module's page: its graphs on top, then its controls in titled sections.
std::unique_ptr<VocalSlayerEditor::ModulePage> VocalSlayerEditor::buildModulePage (ModuleRef m)
{
    const int width = proPage.getWidth() - 16;
    auto page = std::make_unique<ModulePage>();
    auto panel = std::make_unique<ParamPanel> (proc.apvts);
    int top = 0;
    eqGraph.reset();
    pitchGraph.reset();
    goniometer.reset();
    grHistory.reset();
    eqBandPanel.reset();
    noteToggles.clear();
    auto f = [m] (int field) { return modParam (m, field); };

    switch (m.type)
    {
        case MType::cleanEq:
            panel->addSection ("Low cut", { { pHpf, "LOW CUT", "Removes rumble below the voice (the AI sets it from your lowest notes)." },
                                            { pHpfSlope, "SLOPE", "Steepness of the low cut." } });
            panel->addSection ("Clean tone (the AI finds these from your voice)",
                               { { pMudFreq, "MUD FREQ", "Where the voice gets muddy." }, { pMudAmt, "MUD CUT", "Dynamic: only while there is too much." },
                                 { pBoxyFreq, "BOXY FREQ", "" }, { pBoxyAmt, "BOXY CUT", "" }, { pNasalFreq, "NASAL FREQ", "" }, { pNasalAmt, "NASAL CUT", "" } });
            panel->addSection ("Tame (mic and room resonances found by Analyze)",
                               { { pTame, "AMOUNT", "How strongly the found resonances are tamed." }, { pTameDepth, "DEPTH", "Maximum cut." },
                                 { pTameQ, "Q", "Width of each cut: higher = narrower." } });
            panel->addCustom (resonanceInfo, 420, 30);
            break;

        case MType::declick:
            panel->addSection ("De-click", { { pDeclick, "AMOUNT", "Removes mouth clicks and lip smacks." }, { pDeclickSens, "SENSITIVITY", "" } });
            break;

        case MType::denoise:
            panel->addSection ("Noise", { { pDenoise, "DENOISE", "How much noise to remove (up to 30 dB)." },
                                          { pDenoiseSens, "SENSITIVITY", "Higher = more is treated as noise." },
                                          { pDenoiseMode, "MODE", "Adaptive follows the noise by itself; Learned uses the noise print." } });
            panel->addCustom (learnNoise, 130, 30);
            panel->addSection ("Room", { { pDeroom, "DE-ROOM", "Removes room reverb." }, { pDeroomTime, "ROOM DECAY", "How long your room rings." } });
            panel->addSection ("Resonance smoothing", { { pSmooth, "DEPTH", "How much harsh peaks are reduced while they poke out." },
                                                        { pSmoothSens, "SENSITIVITY", "How easily a peak counts as harsh." },
                                                        { pSmoothSharp, "SHARPNESS", "Low: broad, gentle cuts. High: only narrow peaks." },
                                                        { pSmoothMode, "MODE", "Soft: gentle and transparent. Hard: firm control." },
                                                        { pSmoothAttack, "ATTACK", "Longer keeps the start of each sound." },
                                                        { pSmoothSpeed, "RELEASE", "How fast the cuts let go." },
                                                        { pSmoothLow, "FROM", "Lowest frequency treated." }, { pSmoothHigh, "TO", "Highest frequency treated." } });
            break;

        case MType::gate:
            panel->addSection ("Gate", { { f (gThr), "THRESHOLD", "Below this the gate closes. Fully left = off." }, { f (gRange), "RANGE", "How far it turns down." },
                                         { f (gAttack), "ATTACK", "" }, { f (gHold), "HOLD", "" }, { f (gRelease), "RELEASE", "" } });
            break;

        case MType::plosive:
            panel->addSection ("De-plosive", { { f (plAmount), "AMOUNT", "Catches the low pops of P and B sounds." },
                                               { f (plFreq), "FREQ", "The pops live below this." } });
            break;

        case MType::breath:
            panel->addSection ("De-breath", { { pBreath, "AMOUNT", "Up to 30 dB quieter breaths (turned down, not out)." }, { pBreathSens, "SENSITIVITY", "" } });
            break;

        case MType::ride:
            panel->addSection ("Ride", { { pRide, "AMOUNT", "Automatic fader riding before the compressors." }, { pRideTarget, "TARGET", "" },
                                         { pRideSpeed, "SPEED", "" } });
            break;

        case MType::sit:
            panel->addSection ("Sit on the beat (sidechain)", { { pSit, "AMOUNT", "Lifts the voice where the beat covers it." },
                                                                { pSitLow, "FOCUS FROM", "Lowest frequency that is lifted." },
                                                                { pSitHigh, "FOCUS TO", "Highest frequency that is lifted." },
                                                                { pSitMaxBoost, "MAX BOOST", "The most it will lift." }, { pSitSpeed, "SPEED", "" } });
            break;

        case MType::tune:
            pitchGraph = std::make_unique<PitchGraph> (proc);
            page->addAndMakeVisible (*pitchGraph);
            pitchGraph->setBounds (6, 4, width - 12, 150);
            top = 160;
            panel->addSection ("Correction", { { pTune, "AMOUNT", "0 = off, 100 = hard tune." }, { pKey, "KEY", "" }, { pScale, "SCALE", "" },
                                               { pRetuneAuto, "AUTO SPEED", "Speed follows the amount." }, { pRetune, "RETUNE", "Manual retune speed (0 = instant)." },
                                               { pHumanize, "HUMANIZE", "Long notes are corrected more gently." },
                                               { pFlex, "FLEX", "Only notes sung close to the target are corrected; slides stay free." },
                                               { pVibrato, "VIBRATO", "Keep (100%), flatten (0%) or exaggerate (200%)." },
                                               { pTuneRef, "A4 REF", "Concert pitch of the song (usually 440 Hz)." } });
            panel->addSection ("Custom scale notes (Scale = Custom)", {});
            {
                static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                for (int n = 0; n < 12; ++n)
                {
                    auto t = std::make_unique<ParamToggle> (proc.apvts, pNote0 + n, names[n], "Allowed in the Custom scale.");
                    panel->addCustom (*t, 56, 30);
                    noteToggles.push_back (std::move (t));
                }
            }
            panel->addSection ("Pitch, formant & robot", { { pPitch, "PITCH", "Shifts the whole voice." }, { pFormant, "FORMANT", "Character without pitch change." },
                                                            { pRobot, "ROBOT", "The whole performance on one note." },
                                                            { pRobotNote, "ROBOT NOTE", "Key Root follows the key of the song." },
                                                            { pRobotOctave, "OCTAVE", "" } });
            panel->addSection ("Harmony (the voices turn the chain stereo from here on)",
                               { { pHarmony, "LEVEL", "" }, { pHarmonyType, "STYLE", "Custom = use the four voices below." },
                                 { pHarmonySpread, "SPREAD", "" }, { pHarmonyDetune, "DETUNE", "" } });
            panel->addCustom (editHarmony, 200, 30);
            for (int i = 0; i < 4; ++i)
            {
                const int b = pHv1On + i * 8;
                panel->addSection ("Voice " + juce::String (i + 1) + " (used when Style = Custom)",
                                   { { b, "ON", "" }, { b + 1, "INTERVAL", "Steps along the scale, or octaves." }, { b + 2, "LEVEL", "" },
                                     { b + 3, "PAN", "" }, { b + 4, "FORMANT", "" }, { b + 5, "DETUNE", "" }, { b + 6, "DELAY", "" },
                                     { b + 7, "CHARACTER", "Natural, Soft, Airy or Whisper." } });
            }
            break;

        case MType::eq:
        {
            eqInstance = m.inst;
            const auto values = proc.currentValues();
            const bool tone = toneEqOf (chainOf (values), values) == m;
            eqGraph = std::make_unique<EqGraph> (proc, eqInstance, tone);
            page->addAndMakeVisible (*eqGraph);
            eqGraph->setBounds (6, 4, width - 12, 230);
            eqGraph->onSelect = [this] (int b) { buildEqBandPanel (b); };
            for (int b = 0; b < 8; ++b)
            {
                page->addAndMakeVisible (bandButtons[(size_t) b]);
                bandButtons[(size_t) b].setBounds (6 + b * 42, 240, 38, 24);
            }
            page->addAndMakeVisible (soloButton);
            soloButton.setBounds (360, 240, 70, 24);
            top = 270;
            if (! tone) break;
            panel->addSection ("Tone (this is the tone EQ: the BASIC Body / Presence / Air knobs add to these)",
                               { { pToneBody, "BODY", "Low shelf at 200 Hz." }, { pTonePresence, "PRESENCE", "Bell at 4 kHz." }, { pToneAir, "AIR", "High shelf at 11 kHz." } });
            panel->addSection ("Tone match (AI: set by Analyze or a reference)",
                               { { pMatchLow, "LOW", "" }, { pMatchLowMid, "LOW-MID", "" }, { pMatchMid, "MID", "" }, { pMatchHigh, "HIGH", "" } });
            panel->addCustom (referenceButton, 170, 30);
            break;
        }

        case MType::comp:
            grHistory = std::make_unique<GrHistory>();
            page->addAndMakeVisible (*grHistory);
            grHistory->setBounds (6, 4, width - 12, 100);
            top = 110;
            panel->addSection ("Compressor", { { f (cStyle), "STYLE", "Clean: transparent. FET: fast and punchy. Opto: smooth. Vari-Mu: glue." },
                                               { f (cThr), "THRESHOLD", "" }, { f (cRatio), "RATIO", "" }, { f (cKnee), "KNEE", "" },
                                               { f (cAttack), "ATTACK", "" }, { f (cRelease), "RELEASE", "" }, { f (cMakeup), "MAKEUP", "" },
                                               { f (cAutoMakeup), "AUTO GAIN", "" }, { f (cScHpf), "SC HPF", "Lows don't trigger compression." } });
            panel->addSection ("AI target (with the AI Target role: the threshold that gives this reduction on your voice)",
                               { { f (cTarget), "TARGET GR", "Average gain reduction while singing." } });
            break;

        case MType::multiband:
            panel->addSection ("Multiband (3 bands)", { { f (mbOn), "BANDS ON", "" }, { f (mbLowX), "LOW X", "" }, { f (mbHighX), "HIGH X", "" },
                                                        { f (mbLThr), "LOW THR", "" }, { f (mbLRatio), "LOW RATIO", "" }, { f (mbLGain), "LOW GAIN", "" },
                                                        { f (mbMThr), "MID THR", "" }, { f (mbMRatio), "MID RATIO", "" }, { f (mbMGain), "MID GAIN", "" },
                                                        { f (mbHThr), "HIGH THR", "" }, { f (mbHRatio), "HIGH RATIO", "" }, { f (mbHGain), "HIGH GAIN", "" } });
            break;

        case MType::deesser:
            panel->addSection ("De-esser", { { f (dsFreq), "FREQUENCY", "Where the sibilance lives (Analyze finds it)." },
                                             { f (dsMode), "MODE", "Split: only the highs duck. Wide: the whole voice ducks." },
                                             { f (dsThr), "THRESHOLD", "" }, { f (dsRange), "RANGE", "Maximum reduction." },
                                             { f (dsAir), "AIR DE-ESS", "A second, higher band that tames the sizzle an air boost adds." } });
            break;

        case MType::saturation:
            panel->addSection ("Stage 1", { { f (sAmount), "AMOUNT", "Master amount (the BASIC Grit knob for the first one)." }, { f (sMode), "CHARACTER", "" },
                                            { f (sDrive), "DRIVE", "" }, { f (sBias), "BIAS", "Asymmetry: more even harmonics." },
                                            { f (sStageMix), "MIX", "" }, { f (sPunish), "PUNISH", "Extra hard drive." } });
            panel->addSection ("Stage 2", { { f (sModeB), "CHARACTER", "" }, { f (sDriveB), "DRIVE", "" }, { f (sMixB), "MIX", "" } });
            panel->addSection ("Shape", { { f (sTone), "TONE", "" }, { f (sDynamics), "DYNAMICS", "+: louder = dirtier. -: quieter = dirtier." },
                                          { f (sLowCut), "LOW CUT", "What goes into the distortion." }, { f (sHighCut), "HIGH CUT", "" },
                                          { f (sOutput), "OUTPUT", "" }, { f (sAutoGain), "AUTO GAIN", "" } });
            panel->addSection ("Multiband", { { f (sMultiband), "MULTIBAND", "" }, { f (sXLow), "LOW X", "" }, { f (sXHigh), "HIGH X", "" },
                                              { f (sBandLow), "LOW", "" }, { f (sBandMid), "MID", "" }, { f (sBandHigh), "HIGH", "" } });
            break;

        case MType::air:
            panel->addSection ("Exciter", { { f (aAmount), "AMOUNT", "New high harmonics (the BASIC Shine knob for the first one)." },
                                            { f (aFreq), "FREQ", "Harmonics are added above this." },
                                            { f (aMode), "CHARACTER", "Tube: warm. Tape: soft. Bright: crisp." },
                                            { f (aDrive), "HARMONICS", "How many new harmonics." } });
            break;

        case MType::modulation:
            panel->addSection ("Chorus / flanger / phaser", { { f (mAmount), "AMOUNT", "" }, { f (mType), "TYPE", "" }, { f (mVoices), "VOICES", "Chorus voices." },
                                                               { f (mRate), "RATE", "" }, { f (mSync), "SYNC", "" }, { f (mDiv), "SYNC RATE", "" },
                                                               { f (mDepth), "DEPTH", "" }, { f (mDelay), "DELAY", "Chorus delay time." },
                                                               { f (mFeedback), "FEEDBACK", "" }, { f (mWidth), "WIDTH", "" }, { f (mHighCut), "HIGH CUT", "" } });
            break;

        case MType::doubler:
            panel->addSection ("Double", { { f (dAmount), "AMOUNT", "" }, { f (dVoices), "VOICES", "" }, { f (dSpread), "SPREAD", "" },
                                           { f (dDelay), "DELAY", "" }, { f (dDetune), "DETUNE", "" }, { f (dTight), "TIGHTNESS", "How exactly the copies follow." } });
            panel->addSection ("Micro width", { { f (dMicroShift), "MICRO SHIFT", "" }, { f (dHaas), "HAAS", "Delays one side (check in mono)." } });
            break;

        case MType::fan:
            panel->addSection ("Fan", { { pFan, "AMOUNT", "" }, { pFanSpeed, "SPEED", "" }, { pFanSync, "SYNC", "" }, { pFanDiv, "RATE", "" },
                                        { pFanShape, "BLADES", "Soft tremolo to hard chop." }, { pFanWobble, "WOBBLE", "" },
                                        { pFanInertia, "SPIN", "How slowly the fan changes speed (automate SPEED for spin up/down)." },
                                        { pFanStereo, "STEREO", "" } });
            break;

        case MType::stutter:
            panel->addSection ("Stutter", { { pStutter, "AMOUNT", "" }, { pStutterRate, "RATE", "" }, { pStutterMode, "MODE", "Repeat, gate or reverse." },
                                            { pStutterVar, "VARIATION", "Random variation between slices." } });
            break;

        case MType::filter:
            panel->addSection ("Filter", { { f (fAmount), "FILTER", "Left: low-pass. Right: telephone band." }, { f (fType), "TYPE", "" }, { f (fRes), "RESONANCE", "" },
                                           { f (fLfo), "LFO DEPTH", "" }, { f (fLfoDiv), "LFO RATE", "" }, { f (fEnv), "AUTO-WAH", "Follows the loudness of the voice." } });
            break;

        case MType::imager:
            goniometer = std::make_unique<Goniometer> (proc);
            page->addAndMakeVisible (*goniometer);
            goniometer->setBounds (6, 4, 280, 220);
            page->addAndMakeVisible (imagerInfo);
            imagerInfo.setJustificationType (juce::Justification::topLeft);
            imagerInfo.setBounds (300, 10, width - 310, 210);
            imagerInfo.setText ("How to read the scope:\n"
                                "  - a vertical line = mono, a wide cloud = stereo\n"
                                "  - CORRELATION near +1 is mono-safe; below 0 parts cancel in mono\n\n"
                                "Tips:\n"
                                "  - STEREOIZE widens a mono vocal while the mono sum stays exactly the same\n"
                                "  - keep LOW narrow and MONO BASS around 150 Hz for a solid centre\n"
                                "  - widen HIGH for air and space around the voice",
                                juce::dontSendNotification);
            top = 230;
            panel->addSection ("Stereoize (mono-safe)", { { f (iStereoize), "STEREOIZE", "Makes the mono voice wide. The mono sum stays the same." },
                                                          { f (iMode), "MODE", "Natural: smooth. Wide: bigger. Haas: short delay." } });
            panel->addSection ("Width by band", { { f (iLowWidth), "LOW", "" }, { f (iMidWidth), "MID", "" }, { f (iHighWidth), "HIGH", "" },
                                                  { f (iXLow), "LOW X", "" }, { f (iXHigh), "HIGH X", "" },
                                                  { f (iMonoBass), "MONO BASS", "Below this the vocal stays mono." } });
            panel->addSection ("Placement", { { f (iPan), "PAN", "" }, { f (iWidth), "WIDTH", "Mid/side width of everything in front." } });
            break;

        case MType::delay:
            panel->addSection ("Time", { { f (dlLevel), "LEVEL", "" }, { f (dlStyle), "STYLE", "" }, { f (dlMode), "MODE", "" },
                                         { f (dlPattern), "PATTERN", "For the Rhythm mode." },
                                         { f (dlSync), "SYNC", "" }, { f (dlDivL), "TIME L", "" }, { f (dlDivR), "TIME R", "" }, { f (dlLink), "LINK", "" },
                                         { f (dlMsL), "L (MS)", "When sync is off." }, { f (dlMsR), "R (MS)", "" }, { f (dlSwing), "SWING", "" },
                                         { f (dlFeel), "FEEL", "Negative: rushing (earlier). Positive: dragging (later)." } });
            panel->addSection ("Sound", { { f (dlFeedback), "FEEDBACK", "" }, { f (dlHp), "LOW CUT", "" }, { f (dlLp), "HIGH CUT", "" },
                                          { f (dlDrive), "DRIVE", "" }, { f (dlWow), "WOW", "Tape wow & flutter." }, { f (dlDiffusion), "DIFFUSION", "" },
                                          { f (dlMod), "MOD", "" }, { f (dlPitch), "PITCH", "Each repeat shifts in pitch." } });
            panel->addSection ("Mix", { { f (dlFreeze), "FREEZE", "" }, { f (dlDuck), "DUCK", "The echoes step back while you sing." }, { f (dlWidth), "WIDTH", "" } });
            break;

        case MType::reverb:
            panel->addSection ("Space", { { f (rvLevel), "LEVEL", "" }, { f (rvAlgo), "TYPE", "" }, { f (rvPreDelay), "PRE-DELAY", "" }, { f (rvPreSync), "SYNC", "" },
                                          { f (rvDecay), "DECAY", "" }, { f (rvSize), "SIZE", "" }, { f (rvEarly), "EARLY", "" }, { f (rvDiffusion), "DIFFUSION", "" } });
            panel->addSection ("Tone", { { f (rvDamping), "DAMPING", "" }, { f (rvBass), "BASS MULT", "" }, { f (rvBassX), "BASS X", "" },
                                         { f (rvLowCut), "LOW CUT", "" }, { f (rvHighCut), "HIGH CUT", "" } });
            panel->addSection ("Motion & special", { { f (rvModRate), "MOD RATE", "" }, { f (rvModDepth), "MOD DEPTH", "" }, { f (rvWidth), "WIDTH", "" },
                                                     { f (rvShimmer), "SHIMMER", "" }, { f (rvGate), "GATE TIME", "" } });
            panel->addSection ("Mix", { { f (rvFreeze), "FREEZE", "" }, { f (rvDuck), "DUCK", "The reverb steps back while you sing." } });
            break;

        case MType::reverse:
            panel->addSection ("Reverse swell", { { pReverse, "AMOUNT", "" }, { pReverseLength, "LENGTH", "In beats." }, { pReverseDecay, "DECAY", "" } });
            break;

        case MType::limiter:
            grHistory = std::make_unique<GrHistory>();
            page->addAndMakeVisible (*grHistory);
            grHistory->setBounds (6, 4, width - 12, 120);
            top = 130;
            panel->addSection ("Limiter", { { pLimStyle, "STYLE", "Modern, Transparent, Punchy, Aggressive or Safe." },
                                            { pLimDrive, "DRIVE", "Pushes into the limiter for more density." }, { pLimCeiling, "CEILING", "" },
                                            { pLimRelease, "RELEASE", "" }, { pLimAutoRelease, "AUTO RELEASE", "" }, { pLimLookahead, "LOOKAHEAD", "" },
                                            { pLimLink, "STEREO LINK", "" }, { pLimTruePeak, "TRUE PEAK", "" } });
            break;

        default:
            break;
    }

    page->panel = std::move (panel);
    page->top = top;
    page->addAndMakeVisible (*page->panel);
    currentPanel = page->panel.get();
    if (eqGraph != nullptr)
    {
        page->bandPanelSlot = true;
        modulePagePending = page.get();
        buildEqBandPanel (eqGraph->selected);
        modulePagePending = nullptr;
    }
    page->relayout (width);
    return page;
}

// VOICE IN and OUT: the plugin's input and output.
std::unique_ptr<VocalSlayerEditor::ModulePage> VocalSlayerEditor::buildSpecialPage (int special)
{
    const int width = proPage.getWidth() - 16;
    auto page = std::make_unique<ModulePage>();
    auto panel = std::make_unique<ParamPanel> (proc.apvts);
    eqGraph.reset(); pitchGraph.reset(); goniometer.reset(); grHistory.reset(); eqBandPanel.reset(); noteToggles.clear();
    if (special == ChainView::input)
        panel->addSection ("Input", { { pInput, "INPUT", "Level into the chain. Analyze sets it for you." },
                                      { pTracking, "TRACKING", "Zero latency for recording: Tune, Denoise and De-Click pause." } });
    else
    {
        panel->addSection ("Output", { { pOutput, "OUTPUT", "Level after the chain." }, { pDryWet, "DRY/WET", "The chain against the untouched voice." },
                                       { pLufsTarget, "LUFS TARGET", "Loudness target used by MATCH." } });
        panel->addCustom (loudnessInfo, 460, 30);
    }
    page->panel = std::move (panel);
    page->addAndMakeVisible (*page->panel);
    currentPanel = page->panel.get();
    page->relayout (width);
    return page;
}

// No modules yet: add one, or start from a template.
std::unique_ptr<VocalSlayerEditor::ModulePage> VocalSlayerEditor::buildEmptyPage()
{
    const int width = proPage.getWidth() - 16;
    auto page = std::make_unique<ModulePage>();
    auto panel = std::make_unique<ParamPanel> (proc.apvts);
    eqGraph.reset(); pitchGraph.reset(); goniometer.reset(); grHistory.reset(); eqBandPanel.reset(); noteToggles.clear();
    emptyTitle.setText ("Build your vocal chain", juce::dontSendNotification);
    emptyInfo.setText ("The voice passes through untouched. Add modules in the order the voice should go through them,\n"
                       "exactly like plugins on a mixer track: as many EQs and compressors as you like.", juce::dontSendNotification);
    templateCaption.setText ("OR START FROM A TEMPLATE", juce::dontSendNotification);
    for (auto* l : { &emptyTitle, &emptyInfo, &templateCaption }) { l->setJustificationType (juce::Justification::centred); page->addAndMakeVisible (*l); }
    emptyTitle.setBounds (0, 40, width, 32);
    emptyInfo.setBounds (40, 78, width - 80, 40);
    page->addAndMakeVisible (emptyAdd);
    emptyAdd.setBounds (width / 2 - 130, 136, 260, 40);
    templateCaption.setBounds (0, 212, width, 18);
    const int n = (int) templateButtons.size(), bw = 140, gapW = 10, x0 = (width - (n * bw + (n - 1) * gapW)) / 2;
    for (int i = 0; i < n; ++i)
    {
        page->addAndMakeVisible (*templateButtons[(size_t) i]);
        templateButtons[(size_t) i]->setBounds (x0 + i * (bw + gapW), 238, bw, 34);
    }
    page->top = 300;
    page->panel = std::move (panel);
    page->addAndMakeVisible (*page->panel);
    currentPanel = page->panel.get();
    page->relayout (width);
    return page;
}

void VocalSlayerEditor::buildEqBandPanel (int band)
{
    auto* page = modulePagePending != nullptr ? modulePagePending : modulePage.get();
    if (page == nullptr || ! page->bandPanelSlot) return;
    band = juce::jlimit (0, numEqBands - 1, band);
    if (eqGraph != nullptr) eqGraph->selected = band;
    if (eqBandPanel != nullptr) page->removeChildComponent (eqBandPanel.get());
    eqBandPanel = std::make_unique<ParamPanel> (proc.apvts);
    const juce::String n (band + 1);
    auto ep = [this, band] (int field) { return eqParamOf (eqInstance, band, field); };
    eqBandPanel->addSection ("EQ " + juce::String (eqInstance + 1) + "  Band " + n + "  (drag the dot, mouse wheel = Q, double-click = on/off, right-click = type)",
                             { { ep (eqOn), "ON", "" }, { ep (eqType), "TYPE", "" },
                               { ep (eqFreq), "FREQ", "" }, { ep (eqGain), "GAIN", "" },
                               { ep (eqQ), "Q", "" }, { ep (eqSlope), "SLOPE", "For low / high cut." },
                               { ep (eqDyn), "DYNAMIC", "The band only acts when it gets loud." },
                               { ep (eqThr), "THRESHOLD", "" }, { ep (eqRange), "DYN RANGE", "" },
                               { ep (eqFollow), "FOLLOW", "The band follows the note being sung (FREQ = lowest point)." },
                               { ep (eqHarmonic), "HARMONIC", "Which harmonic of the sung note to follow." } });
    page->bandPanel = eqBandPanel.get();
    page->addAndMakeVisible (*eqBandPanel);
    bandButtons[(size_t) band].setToggleState (true, juce::dontSendNotification);
    const int solo = juce::roundToInt (proc.getValue (pEqSolo)), selectedSolo = eqInstance * numEqBands + band + 1;
    if (solo > 0 && solo != selectedSolo) proc.setValue (pEqSolo, (float) selectedSolo);   // solo follows the selected band
    if (modulePagePending == nullptr)
    {
        page->relayout (page->getWidth());
        if (eqGraph) eqGraph->repaint();
    }
}

// --- Mode, pages, overlays ------------------------------------------------------

void VocalSlayerEditor::applyTheme()
{
    theme() = makeTheme (! proMode);
    lnf.applyTheme();
    for (int p = 0; p < 3; ++p)
        for (auto& r : simpleRows[p])
            for (auto& b : r) b.knob->refreshColours();
    powerButton.setColour (juce::TextButton::buttonOnColourId, theme().good);
    listenButton.setColour (juce::TextButton::buttonOnColourId, theme().warn);
    emptyInfo.setColour (juce::Label::textColourId, theme().dim);
    templateCaption.setColour (juce::Label::textColourId, theme().dim);
    emptyTitle.setColour (juce::Label::textColourId, theme().text);
    emptyAdd.setColour (juce::TextButton::buttonColourId, theme().accent);
    assistantApply.setColour (juce::TextButton::buttonColourId, theme().accent);
    autoButton.setColour (juce::TextButton::buttonColourId, theme().accent2.withAlpha (0.7f));
    for (auto* l : { &moduleDescription, &modeInfo, &sitInfo, &assistantInfo }) l->setColour (juce::Label::textColourId, theme().dim);
    for (auto* l : { &helpLabel, &moduleTitle, &assistantTitle, &intensityLabel, &effectsLabel, &widthLabel, &resonanceInfo, &loudnessInfo, &imagerInfo })
        l->setColour (juce::Label::textColourId, theme().text);
    for (auto* s : { &assistantIntensity, &assistantEffects, &assistantWidth, &inputSlider, &outputSlider, &lufsTarget, &mixSlider })
    {
        s->setColour (juce::Slider::backgroundColourId, theme().track);
        s->setColour (juce::Slider::trackColourId, theme().accent.withAlpha (0.55f));
        s->setColour (juce::Slider::textBoxTextColourId, theme().text);
        s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }
    sendLookAndFeelChange();
    root.repaint();
}

void VocalSlayerEditor::setProMode (bool pro)
{
    proMode = pro;
    proc.setProMode (pro);
    applyTheme();
    (pro ? proButton : basicButton).setToggleState (true, juce::dontSendNotification);
    modeInfo.setText (pro ? "PRO: build and shape the chain" : "BASIC: turn the big knobs, the AI handles the details", juce::dontSendNotification);
    for (auto& s : steps) s.setVisible (! pro);
    for (auto& t : simpleTabs) t.setVisible (! pro);
    showSimplePage (simplePage);
    chainView->setVisible (pro);
    viewport.setVisible (pro);
    moduleTitle.setVisible (pro);
    moduleDescription.setVisible (pro);
    if (! pro)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &roleBox, &powerButton, &autoButton, &lockButton, &resetButton, &listenButton,
                                                                 &removeButton, &mixSlider })
            c->setVisible (false);
        showModuleBrowser (false);
        viewport.setViewedComponent (nullptr, false);
        eqBandPanel.reset();
        modulePage.reset();
        eqGraph.reset(); pitchGraph.reset(); goniometer.reset(); grHistory.reset();
        noteToggles.clear();
        currentPanel = nullptr;
    }
    else
    {
        chainView->refresh();
        const auto chain = proc.getChain();
        if (shownSpecial != 0) showSpecialPage (shownSpecial);
        else showModule (chain.contains (shownModule) ? shownModule : chain.size > 0 ? chain[0] : ModuleRef {});
    }
    root.repaint();
}

void VocalSlayerEditor::showPage (std::unique_ptr<ModulePage> page)
{
    viewport.setViewedComponent (nullptr, false);
    currentPanel = nullptr;
    eqBandPanel.reset();
    modulePage.reset();
    modulePage = std::move (page);
    viewport.setViewedComponent (modulePage.get(), false);
    viewport.setViewPosition (0, 0);
    updateModuleHeader();
    updateEffectiveRings();
    root.repaint (proPage);
}

void VocalSlayerEditor::showModule (ModuleRef m)
{
    chainView->refresh();
    const auto chain = proc.getChain();
    if (! chain.contains (m)) m = {};
    shownModule = m;
    shownSpecial = 0;
    chainView->selected = m;
    chainView->selectedSpecial = 0;
    chainView->repaint();
    if (! m.valid())
    {
        if (chain.size > 0) { showModule (chain[0]); return; }
        mixAttachment.reset();
        roleAttachment.reset();
        powerAttachment.reset();
        showPage (buildEmptyPage());
        return;
    }
    // The header controls of this module.
    mixAttachment.reset();
    roleAttachment.reset();
    powerAttachment.reset();
    mixAttachment = std::make_unique<APVTS::SliderAttachment> (proc.apvts, paramId (mixParamOf (m)), mixSlider);
    powerAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, paramId (onParamOf (m)), powerButton);
    roleBox.clear (juce::dontSendNotification);
    if (const int role = roleParamOf (m); role >= 0)
    {
        roleBox.addItemList (paramTable()[(size_t) role].choices, 1);
        roleAttachment = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, paramId (role), roleBox);
    }
    showPage (buildModulePage (m));
    if (m.type == MType::eq) proc.engine.setScopeEqInstance (m.inst);
}

void VocalSlayerEditor::showSpecialPage (int special)
{
    shownSpecial = special;
    shownModule = {};
    chainView->selected = {};
    chainView->selectedSpecial = special;
    chainView->repaint();
    mixAttachment.reset();
    roleAttachment.reset();
    powerAttachment.reset();
    showPage (buildSpecialPage (special));
}

void VocalSlayerEditor::updateModuleHeader()
{
    const bool module = proMode && shownModule.valid() && shownSpecial == 0;
    if (module)
    {
        moduleTitle.setText (proc.getModuleName (shownModule), juce::dontSendNotification);
        juce::String description (typeInfo (shownModule.type).description);
        if (shownModule.type == MType::eq)
        {
            const auto values = proc.currentValues();
            if (toneEqOf (chainOf (values), values) == shownModule) description << "  This is the tone EQ (Body / Presence / Air, tone match).";
        }
        moduleDescription.setText (description, juce::dontSendNotification);
    }
    else if (proMode && shownSpecial != 0)
    {
        moduleTitle.setText (shownSpecial == ChainView::input ? "VOICE IN" : "OUT", juce::dontSendNotification);
        moduleDescription.setText (shownSpecial == ChainView::input ? "The voice coming into the chain. ANALYZE VOICE sets the level for you."
                                                                    : "After the chain: output level, dry/wet and the loudness target (MATCH at the bottom).",
                                   juce::dontSendNotification);
    }
    else if (proMode)
    {
        moduleTitle.setText ("EMPTY CHAIN", juce::dontSendNotification);
        moduleDescription.setText ("Add modules with + in the chain on the left, or start from a template.", juce::dontSendNotification);
    }
    const bool hasRole = module && roleParamOf (shownModule) >= 0;
    roleBox.setVisible (hasRole);
    powerButton.setVisible (module);
    autoButton.setVisible (module && proc.hasAuto (shownModule));
    lockButton.setVisible (module);
    resetButton.setVisible (module);
    listenButton.setVisible (module);
    removeButton.setVisible (module);
    mixSlider.setVisible (module);
    if (module) lockButton.setToggleState (proc.isLocked (shownModule), juce::dontSendNotification);

    // Header row: title, AI role, then the buttons.
    int x = proPage.getX() + 14;
    const int y = proPage.getY() + 8;
    const int titleW = juce::jlimit (120, 230, juce::roundToInt (juce::GlyphArrangement::getStringWidth (moduleTitle.getFont(), moduleTitle.getText())) + 16);
    moduleTitle.setBounds (x, proPage.getY() + 6, titleW, 26);
    x += titleW + 6;
    if (hasRole) { roleBox.setBounds (x, y, 120, 24); x += 126; }
    for (auto* b : { &powerButton, &autoButton, &lockButton, &resetButton, &listenButton, &removeButton })
    {
        if (! b->isVisible()) continue;
        const int w = b == &powerButton ? 40 : b == &removeButton ? 70 : 58;
        b->setBounds (x, y, w, 24);
        x += w + 4;
    }
    mixSlider.setBounds (proPage.getRight() - 150, proPage.getY() + 34, 136, 18);
    moduleDescription.setBounds (proPage.getX() + 14, proPage.getY() + 34, proPage.getWidth() - (module ? 210 : 28), 18);
    root.repaint (proPage.withHeight (60));
}

void VocalSlayerEditor::showModuleBrowser (bool show, int insertIndex)
{
    if (show)
    {
        moduleBrowser->setBounds (0, 0, baseWidth, baseHeight);   // dims everything behind it
        moduleBrowser->open (insertIndex);
    }
    else moduleBrowser->setVisible (false);
}
void VocalSlayerEditor::showAssistant (bool show)
{
    assistantPanel.setVisible (show);
    assistant.setToggleState (show, juce::dontSendNotification);
    if (show) { presetBrowser->setVisible (false); assistantPanel.toFront (false); }
    root.repaint();
}

void VocalSlayerEditor::showPresetBrowser (bool show)
{
    if (show)
    {
        showAssistant (false);
        presetBrowser->open();
        presetBrowser->toFront (false);
    }
    else presetBrowser->setVisible (false);
}

void VocalSlayerEditor::showTour (int page, bool remember)
{
    static const char* titles[] = { "Welcome to VocalSlayer AI", "Three steps to a great vocal", "Help is always here" };
    static const char* texts[] = {
        "One plugin for the whole vocal chain.\n\nBASIC mode: a few big knobs with plain names. The AI does the rest.\n"
        "PRO mode: every module with every parameter.\n\nSwitch any time with BASIC / PRO at the top.",
        "1.  ANALYZE VOICE - sing for about 15 seconds. The AI learns your voice.\n\n"
        "2.  AI ASSISTANT - pick a style, intensity, effects and width.\n\n"
        "3.  Fine-tune with the big knobs. BYPASS compares with the raw vocal at the same loudness.",
        "Point at any control: the bar at the bottom explains what it does.\n\n"
        "In PRO mode you build the chain like on a mixer track: + adds a module (as many EQs and compressors as you like), "
        "drag a card to move it, right-click for more. AUTO sets a module up for your voice, LISTEN plays what it does.\n\n"
        "The ? button shows this tour again." };
    if (page < 0 || page > 2)
    {
        tourPage = -1;
        tourPanel.setVisible (false);
        if (remember) VocalSlayerProcessor::setOnboarded();
        return;
    }
    tourPage = page;
    tourTitle.setText (titles[page], juce::dontSendNotification);
    tourText.setText (texts[page], juce::dontSendNotification);
    tourNext.setButtonText (page == 2 ? "GOT IT" : "NEXT");
    tourSkip.setVisible (page < 2);
    tourNext.setColour (juce::TextButton::buttonColourId, theme().accent2);
    tourTitle.setColour (juce::Label::textColourId, theme().text);
    tourText.setColour (juce::Label::textColourId, theme().text);
    tourPanel.setVisible (true);
    tourPanel.toFront (false);
    tourPanel.repaint();
}

void VocalSlayerEditor::showSaveDialog()
{
    auto* window = new juce::AlertWindow ("Save preset", "Name of the new preset:", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", proc.getPresetName());
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<VocalSlayerEditor> safe (this);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, window] (int result)
    {
        if (safe == nullptr || result != 1) return;
        juce::String error;
        if (! safe->proc.saveUserPreset (window->getTextEditorContents ("name"), error))
        {
            safe->statusText = error;
            safe->statusHold = 150;
        }
    }), true);
}

void VocalSlayerEditor::chooseReference()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a reference song or a cappella", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
    juce::Component::SafePointer<VocalSlayerEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr) return;
        const auto file = fc.getResult();
        if (! file.existsAsFile()) return;
        juce::String message;
        safe->proc.undoManager.beginNewTransaction ("Match reference");
        safe->proc.matchReference (file, message);
        safe->statusText = message;
        safe->statusHold = 150;
        safe->showAssistant (false);
    });
}

// --- Drawing and layout ---------------------------------------------------------

void VocalSlayerEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme().background);
}

void VocalSlayerEditor::paintRoot (juce::Graphics& g)
{
    theme() = makeTheme (! proMode);   // several instances may be open in different modes
    g.fillAll (theme().background);

    // Title and AI badge.
    g.setColour (theme().text);
    g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
    g.drawText ("VOCALSLAYER", 20, 8, 190, 30, juce::Justification::centredLeft);
    const juce::Rectangle<float> badge (196.0f, 13.0f, 34.0f, 21.0f);
    g.setGradientFill (juce::ColourGradient (theme().accent, badge.getX(), badge.getY(), theme().accent2, badge.getRight(), badge.getBottom(), false));
    g.fillRoundedRectangle (badge, 6.0f);
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("AI", badge, juce::Justification::centred);
    g.setColour (theme().dim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (proMode ? "PRO MODE  -  full control" : "BASIC MODE  -  the AI does the details", 22, 36, 240, 12, juce::Justification::centredLeft);

    const float corner = proMode ? 6.0f : 14.0f;
    auto panel = [&] (juce::Rectangle<int> r, juce::Colour c) { g.setColour (c); g.fillRoundedRectangle (r.toFloat(), corner); };
    panel (tunerPanel, theme().panel);

    // Pitch strip.
    {
        auto area = tunerPanel.reduced (14, 4);
        auto noteBox = area.removeFromLeft (110);
        g.setColour (theme().dim);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("PITCH", noteBox.removeFromTop (12), juce::Justification::centredLeft);
        g.setColour (shownVoiced ? theme().text : theme().dim.withAlpha (0.5f));
        g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
        g.drawText (shownMidi > 0.0f ? noteText (shownMidi) : juce::String ("--"), noteBox, juce::Justification::centredLeft);
        auto meter = area.removeFromLeft (360).reduced (8, 14);
        g.setColour (theme().track);
        g.fillRoundedRectangle (meter.toFloat(), 4.0f);
        g.setColour (theme().dim.withAlpha (0.6f));
        g.fillRect (meter.getCentreX() - 1, meter.getY() - 4, 2, meter.getHeight() + 8);
        if (shownVoiced && shownMidi > 0.0f)
        {
            const float cents = juce::jlimit (-50.0f, 50.0f, (shownMidi - shownTarget) * 100.0f);
            const float x = (float) meter.getCentreX() + cents / 50.0f * (float) meter.getWidth() * 0.5f;
            g.setColour (std::abs (cents) < 10.0f ? theme().good : theme().accent);
            g.fillRoundedRectangle (x - 4.0f, (float) meter.getY() - 3.0f, 8.0f, (float) meter.getHeight() + 6.0f, 3.0f);
        }
        g.setColour (theme().dim);
        g.setFont (juce::FontOptions (12.0f));
        const bool tuneOn = proc.getValue (pTune) > 0.0f && proc.getValue (pOnTune) > 0.5f;
        g.drawText (! tuneOn ? juce::String ("Tune off")
                             : shownVoiced ? juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + noteText (shownTarget) : juce::String ("Listening..."),
                    area.removeFromLeft (140), juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (12.0f));
        if (! proc.getAiReport().isValid())
            g.drawText (proc.isAiWorking() ? juce::String ("AI is fitting...") : juce::String ("Voice not analysed yet"),
                        area.removeFromLeft (150), juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("KEY", 790, 103, 40, 16, juce::Justification::centredRight);
        g.drawText ("SCALE", 900, 103, 44, 16, juce::Justification::centredRight);
    }

    if (proMode)
    {
        panel (proPage, theme().panel);
        if (mixSlider.isVisible())
        {
            g.setColour (theme().dim);
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText ("MIX", mixSlider.getX() - 34, mixSlider.getY(), 30, mixSlider.getHeight(), juce::Justification::centredRight);
        }
        g.setColour (theme().track.withAlpha (0.6f));
        g.drawHorizontalLine (proPage.getY() + 57, (float) proPage.getX() + 10.0f, (float) proPage.getRight() - 10.0f);
    }
    else
    {
        panel (simplePageR, theme().panel);
        g.setColour (theme().dim.withAlpha (0.85f));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        const char* captions[3][2] = { { "YOUR VOICE  (middle = as set by the AI)", "CHARACTER & SPACE" },
                                       { "REPAIR THE RECORDING", "PLACE IN THE MIX" }, { "PITCH & VOICES", "PLAY" } };
        g.drawText (captions[simplePage][0], simplePageR.getX() + 14, simplePageR.getY() + 6, 500, 14, juce::Justification::centredLeft);
        g.drawText (captions[simplePage][1], simplePageR.getX() + 14, simplePageR.getY() + 230, 500, 14, juce::Justification::centredLeft);
        g.setColour (theme().track.withAlpha (0.5f));
        g.drawHorizontalLine (simplePageR.getY() + 226, (float) simplePageR.getX() + 14.0f, (float) simplePageR.getRight() - 14.0f);
    }

    // Help bar.
    panel (helpBar, theme().panel2);
    g.setColour (theme().accent2);
    g.fillEllipse ((float) helpBar.getX() + 8.0f, (float) helpBar.getCentreY() - 7.0f, 14.0f, 14.0f);
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("i", helpBar.getX() + 8, helpBar.getCentreY() - 7, 14, 14, juce::Justification::centred);

    // Bottom bar: levels, meters, loudness.
    panel (bottomBar, theme().panel);
    g.setColour (theme().dim);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("INPUT", 28, 699, 60, 18, juce::Justification::centredLeft);
    g.drawText ("OUTPUT", 28, 724, 60, 18, juce::Justification::centredLeft);
    g.drawText ("TARGET", 900, 699, 58, 18, juce::Justification::centredLeft);
    auto meter = [&] (int x, int y, const juce::String& name, float fraction, juce::Colour c, bool fromRight)
    {
        juce::Rectangle<int> row (x, y, 190, 14);
        g.setColour (theme().dim);
        g.drawText (name, row.removeFromLeft (50), juce::Justification::centredLeft);
        g.setColour (theme().track);
        g.fillRoundedRectangle (row.toFloat(), 3.0f);
        const int w = (int) ((float) row.getWidth() * juce::jlimit (0.0f, 1.0f, fraction));
        auto bar = fromRight ? row.removeFromRight (w) : row.removeFromLeft (w);
        g.setColour (c);
        g.fillRoundedRectangle (bar.toFloat(), 3.0f);
    };
    auto level = [] (float db) { return (db + 60.0f) / 60.0f; };
    meter (286, 701, "IN", level (inDb), inDb > -3.0f ? juce::Colours::orangered : theme().good, false);
    meter (286, 725, "OUT", level (outDb), outDb > -1.5f ? juce::Colours::orangered : theme().good, false);
    meter (490, 701, "COMP", grDb / 15.0f, theme().accent2, true);
    meter (490, 725, "DE-ESS", deessDb / 12.0f, theme().accent, true);
    meter (694, 701, "LIMIT", limDb / 6.0f, theme().warn, true);
    // Correlation: centre = 0, right = +1 (mono-safe), left = out of phase.
    {
        juce::Rectangle<int> row (694, 725, 190, 14);
        g.setColour (theme().dim);
        g.drawText ("PHASE", row.removeFromLeft (50), juce::Justification::centredLeft);
        g.setColour (theme().track);
        g.fillRoundedRectangle (row.toFloat(), 3.0f);
        const float corr = juce::jlimit (-1.0f, 1.0f, shownCorrelation);
        const float x = (float) row.getX() + (corr + 1.0f) * 0.5f * (float) row.getWidth();
        g.setColour (theme().dim.withAlpha (0.5f));
        g.fillRect (row.getCentreX(), row.getY(), 1, row.getHeight());
        g.setColour (corr < 0.0f ? juce::Colours::orangered : theme().good);
        g.fillRoundedRectangle (x - 3.0f, (float) row.getY(), 6.0f, (float) row.getHeight(), 2.0f);
    }
    auto& lm = proc.engine.getLoudness();
    auto fmt = [] (float v) { return v <= -69.9f ? juce::String ("--") : juce::String (v, 1); };
    g.setColour (theme().text);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("LUFS   S " + fmt (lm.shortTerm.load()) + "    I " + fmt (lm.integrated.load()) + "    LRA " + juce::String (lm.range.load(), 1)
                    + " LU    TP " + fmt (lm.truePeakDb.load()) + " dBTP    CORR " + juce::String (shownCorrelation, 2),
                30, 754, 700, 20, juce::Justification::centredLeft);
}

void VocalSlayerEditor::resized()
{
    const float scale = (float) getWidth() / (float) baseWidth;
    root.setTransform (juce::AffineTransform::scale (scale));
    proc.setUiScale (scale);

    // Header.
    auto header = juce::Rectangle<int> (0, 10, baseWidth - 16, 30);
    help.setBounds (header.removeFromRight (30));
    header.removeFromRight (6);
    redo.setBounds (header.removeFromRight (54));
    header.removeFromRight (4);
    undo.setBounds (header.removeFromRight (54));
    header.removeFromRight (12);
    bypass.setBounds (header.removeFromRight (80));
    header.removeFromRight (6);
    tracking.setBounds (header.removeFromRight (90));
    header.removeFromRight (6);
    assistant.setBounds (header.removeFromRight (120));
    header.removeFromRight (6);
    analyze.setBounds (header.removeFromRight (136));
    basicButton.setBounds (262, 8, 84, 34);
    proButton.setBounds (348, 8, 84, 34);

    // Presets.
    auto row = juce::Rectangle<int> (20, 52, baseWidth - 40, 28);
    presetButton.setBounds (row.removeFromLeft (290));
    row.removeFromLeft (4);
    prevPreset.setBounds (row.removeFromLeft (28));
    row.removeFromLeft (2);
    nextPreset.setBounds (row.removeFromLeft (28));
    row.removeFromLeft (6);
    favourite.setBounds (row.removeFromLeft (46));
    row.removeFromLeft (4);
    savePreset.setBounds (row.removeFromLeft (60));
    row.removeFromLeft (16);
    slotA.setBounds (row.removeFromLeft (32));
    row.removeFromLeft (2);
    slotB.setBounds (row.removeFromLeft (32));
    row.removeFromLeft (4);
    copyAB.setBounds (row.removeFromLeft (46));
    modeInfo.setBounds (row.withTrimmedLeft (10));

    keyChoice->setBounds (834, 96, 60, 30);
    scaleChoice->setBounds (948, 96, 126, 30);

    // Basic.
    const int stepW = (stepsRow.getWidth() - 16) / 3;
    for (int i = 0; i < 3; ++i) steps[(size_t) i].setBounds (stepsRow.getX() + i * (stepW + 8), stepsRow.getY(), stepW, stepsRow.getHeight());
    for (int i = 0; i < 3; ++i) simpleTabs[(size_t) i].setBounds (16 + i * 144, 178, 140, 26);
    layoutSimple();

    // Pro.
    chainView->setBounds (chainArea);
    updateModuleHeader();
    viewport.setBounds (proPage.getX() + 4, proPage.getY() + 62, proPage.getWidth() - 8, proPage.getHeight() - 68);

    // Help and bottom.
    helpLabel.setBounds (helpBar.withTrimmedLeft (28).reduced (4, 2));
    inputSlider.setBounds (88, 699, 180, 18);
    outputSlider.setBounds (88, 724, 180, 18);
    lufsTarget.setBounds (960, 699, 116, 18);
    matchLoudness.setBounds (900, 724, 110, 20);
    lufsReset.setBounds (1014, 724, 62, 20);

    // Assistant.
    auto a = assistantPanel.getLocalBounds().reduced (22);
    assistantTitle.setBounds (a.removeFromTop (30));
    assistantInfo.setBounds (a.removeFromTop (80));
    assistantStyle.setBounds (a.removeFromTop (30));
    a.removeFromTop (14);
    for (auto pair : { std::make_pair (&intensityLabel, &assistantIntensity), std::make_pair (&effectsLabel, &assistantEffects),
                       std::make_pair (&widthLabel, &assistantWidth) })
    {
        auto r = a.removeFromTop (28);
        pair.first->setBounds (r.removeFromLeft (100));
        pair.second->setBounds (r);
        a.removeFromTop (10);
    }
    a.removeFromTop (8);
    auto buttons = a.removeFromTop (36);
    assistantApply.setBounds (buttons.removeFromLeft (180));
    buttons.removeFromLeft (10);
    assistantReference.setBounds (buttons.removeFromLeft (240));
    assistantClose.setBounds (buttons.removeFromRight (80));

    // Tour.
    const auto card = tourCard.getPosition();
    tourTitle.setBounds (juce::Rectangle<int> (30, 24, 560, 32) + card);
    tourText.setBounds (juce::Rectangle<int> (30, 70, 560, 200) + card);
    tourNext.setBounds (juce::Rectangle<int> (480, 280, 110, 32) + card);
    tourSkip.setBounds (juce::Rectangle<int> (30, 280, 90, 32) + card);
    reportButton.setBounds (640, 98, 128, 26);
}

// --- Live updates -----------------------------------------------------------

// Pro knobs show where the BASIC macros move them (a second, orange arc).
void VocalSlayerEditor::updateEffectiveRings()
{
    if (currentPanel == nullptr) return;
    auto macro = [this] (int p) { return (proc.getValue (p) - 50.0f) / 50.0f; };
    for (auto* k : currentPanel->knobs)
    {
        float eff;
        switch (k->param)
        {
            case pToneBody:     eff = proc.getValue (pToneBody) + macro (pMBody) * 5.0f; break;
            case pTonePresence: eff = proc.getValue (pTonePresence) + macro (pMPresence) * 5.0f; break;
            case pToneAir:      eff = proc.getValue (pToneAir) + macro (pMAir) * 5.0f; break;
            case pC1Thr:        eff = proc.getValue (pC1Thr) - macro (pMCompress) * 10.0f; break;
            case pC2Thr:        eff = proc.getValue (pC2Thr) - macro (pMCompress) * 10.0f; break;
            case pDeessThr:     eff = proc.getValue (pDeessThr) - macro (pMDeess) * 10.0f; break;
            case pMudAmt: case pBoxyAmt: case pNasalAmt:
                                eff = proc.getValue (k->param) * juce::jlimit (0.0f, 2.0f, proc.getValue (pMClean) / 50.0f); break;
            default: continue;
        }
        auto* param = proc.getParam (k->param);
        const auto& range = param->getNormalisableRange();
        const double norm = param->convertTo0to1 (juce::jlimit (range.start, range.end, eff));
        const auto current = k->slider.getProperties()["effective"];
        if (current.isVoid() || std::abs ((double) current - norm) > 1.0e-4)
        {
            k->slider.getProperties().set ("effective", norm);
            k->slider.repaint();
        }
    }
}

// BASIC knobs describe their setting in words.
void VocalSlayerEditor::updateWords()
{
    if (simplePage == 1)
        sitInfo.setText (proc.engine.isBeatPresent()
                             ? "SIT: the beat is connected on the sidechain."
                             : "SIT needs the beat on the sidechain. In FL Studio: select the beat's mixer track, right-click the arrow under "
                               "this vocal track > 'Sidechain to this track', then in the plugin wrapper > Processing route it to the sidechain input.",
                         juce::dontSendNotification);
    for (auto& r : simpleRows[simplePage])
        for (auto& b : r)
        {
            const int p = b.knob->param;
            const float v = proc.getValue (p);
            juce::String w;
            if (b.macro)
                w = v < 15.0f ? "Much less" : v < 40.0f ? "Less" : v <= 60.0f ? "Balanced" : v < 85.0f ? "More" : "Much more";
            else if (p == pPitch)
                w = std::abs (v) < 0.05f ? "Natural" : v < 0.0f ? "Lower" : "Higher";
            else if (p == pFormant)
                w = std::abs (v) < 0.05f ? "Natural" : v < 0.0f ? "Deeper" : "Smaller";
            else if (p == pFilter)
                w = std::abs (v) < 3.0f ? "Open" : v < 0.0f ? "Dark" : "Telephone";
            else if (p == pGate)
            {
                const auto& info = paramTable()[(size_t) p];
                w = v <= info.min + 0.5f ? "Off" : v < (info.min + info.max) * 0.5f ? "Gentle" : "Firm";
            }
            else if (p == pTune)
                w = v < 0.5f ? "Off" : v < 35.0f ? "Natural" : v < 75.0f ? "Tight" : "Hard";
            else
                w = v < 0.5f ? "Off" : v < 20.0f ? "Subtle" : v < 45.0f ? "Light" : v < 70.0f ? "Medium" : v < 90.0f ? "Strong" : "Max";
            b.knob->setWord (w);
        }
}

// The help bar explains whatever the mouse is over; status messages show briefly in between.
void VocalSlayerEditor::updateHelp()
{
    juce::String text;
    if (auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
        if (c == this || isParentOf (c))
            for (auto* p = c; p != nullptr && p != this; p = p->getParentComponent())
                if (auto* t = dynamic_cast<juce::TooltipClient*> (p))
                {
                    text = t->getTooltip();
                    if (text.isNotEmpty()) break;
                }
    if (statusHold > 0)
    {
        --statusHold;
        if (text.isEmpty()) text = statusText;
    }
    if (text.isEmpty())
        text = proMode ? juce::String ("Point at any control to see what it does. AUTO sets a module up for your voice.")
                       : juce::String ("Point at any control to see what it does. Follow the three steps at the top.");
    if (text != shownHelp)
    {
        shownHelp = text;
        helpLabel.setText (text, juce::dontSendNotification);
    }
}

// --- AI panels ---------------------------------------------------------------------------------------------

void VocalSlayerEditor::paintListenPanel (juce::Graphics& g)
{
    const auto& live = proc.getLiveStatus();
    const auto bounds = listenPanel.getLocalBounds().toFloat();
    g.setColour (theme().panel2);
    g.fillRoundedRectangle (bounds, 14.0f);
    g.setColour (theme().accent2);
    g.drawRoundedRectangle (bounds.reduced (1.0f), 14.0f, 2.0f);
    g.setColour (theme().text);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText ("LISTENING TO YOUR VOICE", 28, 18, 540, 28, juce::Justification::centredLeft);
    g.setColour (theme().dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Sing the song the way you will record it: about 15 seconds of singing.", 28, 46, 540, 18, juce::Justification::centredLeft);

    // Progress.
    const float progress = proc.getAnalyzeProgress();
    const juce::Rectangle<float> bar (28.0f, 74.0f, 544.0f, 10.0f);
    g.setColour (theme().track);
    g.fillRoundedRectangle (bar, 5.0f);
    g.setColour (theme().accent2);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress)), 5.0f);

    enum State { done, todo, problem };
    int y = 100;
    auto row = [&] (State st, const juce::String& text)
    {
        const auto c = st == done ? theme().good : st == problem ? juce::Colours::orangered : theme().dim;
        g.setColour (c);
        g.fillEllipse (32.0f, (float) y + 4.0f, 10.0f, 10.0f);
        g.setColour (st == todo ? theme().dim : theme().text);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (text, 52, y, 520, 18, juce::Justification::centredLeft);
        y += 25;
    };
    const float sung = live.singingSeconds.load();
    row (sung >= (float) vs::VocalEngine::analyzeSeconds ? done : todo,
         "Singing: " + juce::String (sung, 1) + " of " + juce::String (juce::roundToInt (vs::VocalEngine::analyzeSeconds)) + " seconds");
    const float level = live.levelDb.load(), peak = live.peakDb.load();
    if (sung < 0.5f)             row (todo, "Level: waiting for your voice...");
    else if (level < -42.0f)     row (problem, "Level: very quiet. Turn up the gain on your audio interface.");
    else if (peak > -1.0f)       row (problem, "Level: very hot. Turn the interface gain down a little.");
    else                         row (done, "Level: good (" + juce::String (juce::roundToInt (level)) + " dBFS)");
    row (live.clipped.load() > 0 ? problem : done, live.clipped.load() > 0 ? juce::String ("Clipping! Lower the interface gain and start again.")
                                                                            : juce::String ("No clipping"));
    row (live.sibilantSeconds.load() >= 0.3f ? done : todo,
         live.sibilantSeconds.load() >= 0.3f ? juce::String ("S sounds heard (for the de-esser)") : juce::String ("Sing some words with S sounds"));
    row (live.silenceSeconds.load() >= 1.0f ? done : todo,
         live.silenceSeconds.load() >= 1.0f ? juce::String ("Pauses heard (for the noise measurement)") : juce::String ("Leave a short pause of silence somewhere"));
    const float lo = live.lowMidi.load(), hi = live.highMidi.load();
    row (hi - lo >= 5.0f ? done : todo, lo > 0.0f ? "Range: " + ai::noteName (lo) + " - " + ai::noteName (hi) : juce::String ("Range: waiting for held notes..."));
    if (live.beat.load()) row (done, "Beat connected on the sidechain");
}

void VocalSlayerEditor::paintReportPanel (juce::Graphics& g)
{
    const auto report = proc.getAiReport();
    const auto bounds = reportPanel.getLocalBounds().toFloat();
    g.setColour (theme().panel2);
    g.fillRoundedRectangle (bounds, 14.0f);
    g.setColour (theme().accent2);
    g.drawRoundedRectangle (bounds.reduced (1.0f), 14.0f, 2.0f);
    g.setColour (theme().text);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText ("AI REPORT  -  " + report.getProperty ("style").toString(), 24, 16, 560, 28, juce::Justification::centredLeft);
    g.setColour (theme().dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Confidence " + juce::String (juce::roundToInt ((float) report.getProperty ("confidence") * 100.0f)) + "%  |  fitted in "
                    + juce::String ((double) report.getProperty ("seconds"), 1) + " s",
                24, 44, 560, 16, juce::Justification::centredLeft);

    // Scores.
    const char* names[] = { "TONE", "S SOUNDS", "DYNAMICS", "RECORDING" };
    const char* keys[] = { "tone", "sibilance", "dynamics", "recording" };
    for (int i = 0; i < 4; ++i)
    {
        const float v = (float) report.getProperty (keys[i], 0.0f);
        const juce::Rectangle<int> cell (24 + i * 170, 70, 158, 54);
        g.setColour (theme().panel);
        g.fillRoundedRectangle (cell.toFloat(), 8.0f);
        g.setColour (theme().dim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (names[i], cell.getX() + 10, cell.getY() + 6, 100, 14, juce::Justification::centredLeft);
        g.setColour (theme().text);
        g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        g.drawText (juce::String (juce::roundToInt (v)) + "%", cell.getX() + 10, cell.getY() + 20, 80, 22, juce::Justification::centredLeft);
        const juce::Rectangle<float> bar ((float) cell.getX() + 10.0f, (float) cell.getBottom() - 10.0f, (float) cell.getWidth() - 20.0f, 4.0f);
        g.setColour (theme().track);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (v >= 80.0f ? theme().good : v >= 55.0f ? theme().warn : juce::Colours::orangered);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, v / 100.0f)), 2.0f);
    }

    // Suggested style.
    const auto suggestion = report.getProperty ("suggestion").toString();
    if (suggestion.isNotEmpty())
    {
        g.setColour (theme().dim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("AUTO STYLE suggests " + suggestion + ": " + report.getProperty ("suggestionReason").toString(), 24, 134, 672, 16,
                    juce::Justification::centredLeft);
    }
    g.setColour (theme().dim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("WHAT THE AI FOUND  ->  WHAT IT DID", 24, 170, 400, 16, juce::Justification::centredLeft);
}

void VocalSlayerEditor::ReportLines::paint (juce::Graphics& g)
{
    int y = 0;
    for (int i = 0; i < report.getNumChildren(); ++i)
    {
        const auto line = report.getChild (i);
        const int kind = (int) line.getProperty ("kind");
        const auto c = kind == 1 ? theme().good : kind == 2 ? juce::Colours::orangered : theme().dim;
        g.setColour (c);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText (kind == 1 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x9c\x93")) : kind == 2 ? juce::String ("!") : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa2")),
                    4, y + 4, 18, 18, juce::Justification::centred);
        g.setColour (theme().text);
        g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
        g.drawText (line.getProperty ("found").toString(), 28, y + 2, getWidth() - 32, 18, juce::Justification::centredLeft, true);
        g.setColour (theme().dim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (line.getProperty ("action").toString(), 28, y + 21, getWidth() - 32, 17, juce::Justification::centredLeft, true);
        y += lineHeight;
    }
}

void VocalSlayerEditor::showAiReport (bool show)
{
    const auto report = proc.getAiReport();
    if (show && ! report.isValid()) return;
    if (show)
    {
        reportLines.report = report.createCopy();
        reportLines.setSize (reportView.getWidth() - 10, juce::jmax (1, report.getNumChildren() * ReportLines::lineHeight));
        const auto suggestion = report.getProperty ("suggestion").toString();
        reportTry.setButtonText ("TRY " + suggestion.toUpperCase());
        reportTry.setVisible (suggestion.isNotEmpty() && suggestion != proc.getPresetName());
        reportRefit.setColour (juce::TextButton::buttonColourId, theme().accent2.withAlpha (0.7f));
        reportPanel.setVisible (true);
        reportPanel.toFront (false);
        reportLines.repaint();
        reportPanel.repaint();
    }
    else
        reportPanel.setVisible (false);
}

// --- The chain: menus ---------------------------------------------------------------------------------------

void VocalSlayerEditor::addChainItems (juce::PopupMenu& menu, const std::vector<VocalSlayerProcessor::ChainEntry>& chains)
{
    const auto current = proc.getChainName();
    menu.addSectionHeader ("TEMPLATES");
    bool user = false;
    for (size_t i = 0; i < chains.size(); ++i)
    {
        if (! chains[i].factory && ! user) { menu.addSectionHeader ("YOUR CHAINS"); user = true; }
        juce::PopupMenu::Item item (chains[i].name == "Empty" ? juce::String ("Start empty") : chains[i].name);
        item.itemID = 1000 + (int) i;
        item.isTicked = chains[i].name == current;
        item.shortcutKeyDescription = chains[i].description;
        menu.addItem (item);
    }
}

void VocalSlayerEditor::showChainMenu()
{
    const auto chains = proc.getChainList();
    juce::PopupMenu menu;
    addChainItems (menu, chains);
    menu.addSeparator();
    menu.addItem (1, "Save this chain...", proc.getChain().size > 0);
    menu.addItem (2, "Let the AI build the chain (adds the repair modules your take needs, tries the orders)", true, ! proc.isChainManual());
    juce::Component::SafePointer<VocalSlayerEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, chains] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1) safe->showSaveChainDialog();
        else if (r == 2) safe->proc.letAiChooseOrder();
        else if (r >= 1000 && r - 1000 < (int) chains.size())
        {
            safe->proc.applyChain (chains[(size_t) (r - 1000)]);
            safe->chainView->refresh();
            const auto c = safe->proc.getChain();
            safe->showModule (c.size > 0 ? c[0] : ModuleRef {});
        }
    });
}

void VocalSlayerEditor::showUnitMenu (ModuleRef m)
{
    const auto chain = proc.getChain();
    const int index = chain.indexOf (m);
    juce::PopupMenu menu;
    menu.addSectionHeader (proc.getModuleName (m) + "  -  " + juce::String (index + 1) + " of " + juce::String (chain.size));
    menu.addItem (1, "Rename...");
    menu.addItem (2, "Duplicate", proc.canAdd (m.type));
    menu.addItem (3, "Move up", index > 0);
    menu.addItem (4, "Move down", index < chain.size - 1);
    menu.addItem (5, "Remove from the chain");
    menu.addSeparator();
    if (const int role = roleParamOf (m); role >= 0)
    {
        juce::PopupMenu roles;
        const auto& choices = paramTable()[(size_t) role].choices;
        const int current = juce::roundToInt (proc.getValue (role));
        for (int i = 0; i < choices.size(); ++i) roles.addItem (100 + i, choices[i], true, i == current);
        menu.addSubMenu ("AI role", roles);
    }
    menu.addItem (6, "Switched on", true, proc.getValue (onParamOf (m)) > 0.5f);
    menu.addItem (7, "Listen to what it does", true, juce::roundToInt (proc.getValue (pListenModule)) == m.id());
    menu.addItem (8, "Lock (presets and the AI leave it alone)", true, proc.isLocked (m));
    if (proc.hasAuto (m)) menu.addItem (9, "AUTO: set it up from your voice");
    juce::Component::SafePointer<VocalSlayerEditor> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe, m, index] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        switch (r)
        {
            case 1: safe->showRenameDialog (m); break;
            case 2: { const auto copy = p.duplicateModule (m); safe->chainView->refresh(); if (copy.valid()) safe->showModule (copy); break; }
            case 3: p.moveModule (m, index - 1); break;
            case 4: p.moveModule (m, index + 1); break;
            case 5:
            {
                p.removeModule (m);
                const auto now = p.getChain();
                safe->chainView->refresh();
                safe->showModule (now.size > 0 ? now[juce::jlimit (0, now.size - 1, index)] : ModuleRef {});
                break;
            }
            case 6: p.undoManager.beginNewTransaction(); p.setValue (onParamOf (m), p.getValue (onParamOf (m)) > 0.5f ? 0.0f : 1.0f); break;
            case 7: p.setValue (pListenModule, juce::roundToInt (p.getValue (pListenModule)) == m.id() ? 0.0f : (float) m.id()); break;
            case 8: p.setLocked (m, ! p.isLocked (m)); break;
            case 9: p.undoManager.beginNewTransaction ("Auto"); p.autoModule (m); break;
            default:
                if (r >= 100) { p.undoManager.beginNewTransaction ("AI role"); p.setValue (roleParamOf (m), (float) (r - 100)); }
                break;
        }
        safe->chainView->refresh();
        safe->updateModuleHeader();
    });
}

void VocalSlayerEditor::showRenameDialog (ModuleRef m)
{
    auto* window = new juce::AlertWindow ("Rename", "Name of this module (empty = the automatic name):", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", proc.getCustomName (m).isNotEmpty() ? proc.getCustomName (m) : proc.getModuleName (m));
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<VocalSlayerEditor> safe (this);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, window, m] (int result)
    {
        if (safe == nullptr || result != 1) return;
        auto name = window->getTextEditorContents ("name").trim();
        if (name.equalsIgnoreCase (moduleName (m, safe->proc.getChain()))) name = {};
        safe->proc.renameModule (m, name);
        safe->chainView->refresh();
        safe->updateModuleHeader();
    }), true);
}

void VocalSlayerEditor::showSaveChainDialog()
{
    const auto current = proc.getChainName();
    auto* window = new juce::AlertWindow ("Save chain", "The modules in order with all their settings are saved. Name of the chain:",
                                          juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", current == "Custom" || current == "AI built" || current == "Empty" ? juce::String ("My Chain") : current);
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<VocalSlayerEditor> safe (this);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, window] (int result)
    {
        if (safe == nullptr || result != 1) return;
        juce::String error;
        if (! safe->proc.saveChain (window->getTextEditorContents ("name"), error))
        {
            safe->statusText = error;
            safe->statusHold = 150;
        }
    }), true);
}

void VocalSlayerEditor::timerCallback()
{
    theme() = makeTheme (! proMode);
    auto toDb = [] (float lin) { return lin > 0.0f ? juce::Decibels::gainToDecibels (lin, -100.0f) : -100.0f; };
    const float newIn = toDb (proc.engine.takeInputPeak()), newOut = toDb (proc.engine.takeOutputPeak());
    const float newGr = proc.engine.takeCompression(), newDe = proc.engine.takeDeEss(), newLim = proc.engine.takeLimiter();
    inDb = newIn > inDb ? newIn : inDb - 1.5f;
    outDb = newOut > outDb ? newOut : outDb - 1.5f;
    grDb = newGr > grDb ? newGr : juce::jmax (newGr, grDb - 0.5f);
    deessDb = newDe > deessDb ? newDe : juce::jmax (newDe, deessDb - 0.5f);
    limDb = newLim > limDb ? newLim : juce::jmax (newLim, limDb - 0.3f);
    shownCorrelation += (proc.engine.getCorrelation() - shownCorrelation) * 0.2f;
    if (grHistory != nullptr)   // a compressor's page: its own reduction; the limiter's: the limiter
        grHistory->push (shownModule.type == MType::comp ? proc.engine.getModuleGr (shownModule.id()) : newGr, newLim);
    root.repaint (bottomBar);

    const bool voiced = proc.engine.isVoiced();
    if (voiced)
    {
        const float m = proc.engine.getDetectedMidi();
        shownMidi += (m - shownMidi) * (std::abs (m - shownMidi) > 1.0f ? 1.0f : 0.5f);
        shownTarget = proc.engine.getTargetMidi();
    }
    shownVoiced = voiced;
    root.repaint (tunerPanel);

    const bool analyzing = proc.isAnalyzing();
    const juce::String percent = juce::String (juce::roundToInt (proc.getAnalyzeProgress() * 100.0f)) + "%";
    analyze.setToggleState (analyzing, juce::dontSendNotification);
    analyze.setButtonText (analyzing ? "LISTENING " + percent : proc.isAiWorking() ? juce::String ("AI FITTING...") : juce::String ("ANALYZE VOICE"));
    if (analyzing != listenPanel.isVisible())
    {
        listenPanel.setVisible (analyzing);
        if (analyzing) { showAiReport (false); listenPanel.toFront (false); }
    }
    if (analyzing) listenPanel.repaint();
    {
        const auto report = proc.getAiReport();
        reportButton.setVisible (report.isValid());
        const int version = (int) report.getProperty ("version", -1);
        if (version != shownReportVersion)
        {
            shownReportVersion = version;
            if (reportWanted && report.isValid()) { reportWanted = false; showAiReport (true); }
            else if (reportPanel.isVisible()) showAiReport (true);   // refresh
        }
    }
    learnNoise.setButtonText (proc.isLearningNoise() ? "LISTENING..." : proc.hasNoisePrint() ? "RE-LEARN NOISE" : "LEARN NOISE");

    // Guided steps (BASIC): a tick when done, the next step lit up.
    if (! proMode)
    {
        const bool done1 = proc.hasProfile(), done2 = assistantUsed || proc.getPresetName() != "Default";
        const auto t = tickMark() + "  ";
        steps[0].setButtonText ((done1 ? t : juce::String()) + "1  ANALYZE YOUR VOICE" + (analyzing ? "  (" + percent + ")" : juce::String()));
        steps[1].setButtonText ((done2 ? t : juce::String()) + "2  PICK A STYLE");
        steps[2].setButtonText ("3  FINE-TUNE WITH THE KNOBS");
        steps[0].setColour (juce::TextButton::buttonColourId, done1 ? theme().good.withAlpha (0.3f) : theme().accent.withAlpha (0.6f));
        steps[1].setColour (juce::TextButton::buttonColourId, done2 ? theme().good.withAlpha (0.3f) : done1 ? theme().accent.withAlpha (0.6f) : theme().panel2);
        steps[2].setColour (juce::TextButton::buttonColourId, done1 && done2 ? theme().accent2.withAlpha (0.5f) : theme().panel2);
        updateWords();
    }

    presetButton.setButtonText (proc.getPresetName() + "   (browse)");
    favourite.setColour (juce::TextButton::buttonColourId, proc.isFavourite (proc.getPresetName()) ? theme().warn.withAlpha (0.7f) : theme().panel2);
    slotA.setToggleState (proc.getABSlot() == 0, juce::dontSendNotification);
    slotB.setToggleState (proc.getABSlot() == 1, juce::dontSendNotification);
    undo.setEnabled (proc.undoManager.canUndo());
    redo.setEnabled (proc.undoManager.canRedo());
    {
        const int solo = juce::roundToInt (proc.getValue (pEqSolo));
        soloButton.setToggleState (solo > 0 && (solo - 1) / numEqBands == eqInstance, juce::dontSendNotification);
    }
    if (proMode)
    {
        chainView->refresh();
        // The module on the page left the chain (undo, a preset, the AI): show another one.
        const auto chain = proc.getChain();
        if (shownSpecial == 0 && ((shownModule.valid() && ! chain.contains (shownModule)) || (! shownModule.valid() && chain.size > 0)))
            showModule (chain.size > 0 ? chain[0] : ModuleRef {});
        if (shownModule.valid())
        {
            listenButton.setToggleState (juce::roundToInt (proc.getValue (pListenModule)) == shownModule.id(), juce::dontSendNotification);
            const auto name = proc.getModuleName (shownModule);
            if (moduleTitle.getText() != name) updateModuleHeader();
        }
    }

    if (proc.getStatusVersion() != shownStatusVersion)
    {
        shownStatusVersion = proc.getStatusVersion();
        statusText = proc.getStatus();
        statusHold = 150;   // about 5 seconds
    }
    updateHelp();

    if (proMode)
    {
        updateEffectiveRings();
        juce::StringArray res;
        if (const auto node = proc.apvts.state.getChildWithName ("VoiceProfile"); node.isValid())
            for (int i = 0; i < 3; ++i)
                if (const float f = (float) node.getProperty ("res" + juce::String (i) + "f", 0.0f); f > 0.0f)
                    res.add (f >= 1000.0f ? juce::String (f / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz");
        resonanceInfo.setText (res.isEmpty() ? "No resonances found yet: run ANALYZE VOICE." : "Found: " + res.joinIntoString (", "),
                               juce::dontSendNotification);
        auto& lm = proc.engine.getLoudness();
        auto fmt = [] (float v) { return v <= -69.9f ? juce::String ("--") : juce::String (v, 1); };
        loudnessInfo.setText ("Integrated " + fmt (lm.integrated.load()) + " LUFS   |   LRA " + juce::String (lm.range.load(), 1)
                                  + " LU   |   True peak " + fmt (lm.truePeakDb.load()) + " dBTP",
                              juce::dontSendNotification);
    }
}
