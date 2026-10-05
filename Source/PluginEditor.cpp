#include "PluginEditor.h"

namespace Colours
{
    const juce::Colour background { 0xff1b1d22 };
    const juce::Colour panel      { 0xff25282f };
    const juce::Colour track      { 0xff3a3e47 };
    const juce::Colour accent     { 0xffe08a3c };
    const juce::Colour text       { 0xffe8e6e3 };
    const juce::Colour dim        { 0xff9a9ca3 };
    const juce::Colour meter      { 0xff6fbf73 };
}

namespace
{
constexpr int editorWidth = 940;

// Top-level layout rows (y, height).
const juce::Rectangle<int> mainPanel     { 16, 96, editorWidth - 32, 232 };
const juce::Rectangle<int> bottomPanel   { 16, 340, editorWidth - 32, 132 };
const juce::Rectangle<int> advancedPanel { 16, 520, editorWidth - 32, 212 };
}

GuitarSlayerLookAndFeel::GuitarSlayerLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::ComboBox::backgroundColourId, Colours::panel);
    setColour (juce::ComboBox::outlineColourId, Colours::track);
    setColour (juce::ComboBox::textColourId, Colours::text);
    setColour (juce::ComboBox::arrowColourId, Colours::accent);
    setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accent);
    setColour (juce::TextButton::buttonColourId, Colours::track);
    setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, Colours::background);
    setColour (juce::ToggleButton::textColourId, Colours::text);
    setColour (juce::ToggleButton::tickColourId, Colours::accent);
    setColour (juce::ToggleButton::tickDisabledColourId, Colours::dim);
    setColour (juce::TooltipWindow::backgroundColourId, Colours::panel);
    setColour (juce::TooltipWindow::textColourId, Colours::text);
    setColour (juce::AlertWindow::backgroundColourId, Colours::panel);
    setColour (juce::AlertWindow::textColourId, Colours::text);
    setColour (juce::TextEditor::backgroundColourId, Colours::background);
    setColour (juce::TextEditor::textColourId, Colours::text);
}

void GuitarSlayerLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                                                float sliderPos, float startAngle, float endAngle, juce::Slider& slider)
{
    // Bipolar ranges (EQ, alignment) draw their arc from the centre.
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float zeroPos = bipolar ? (float) slider.valueToProportionOfLength (0.0) : 0.0f;

    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (5.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    const auto centre = bounds.getCentre();
    const float lineW = juce::jmax (3.0f, radius * 0.12f);
    const float arcR = radius - lineW / 2.0f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);

    juce::Path bg;
    bg.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (Colours::track);
    g.strokePath (bg, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path value;
    const float fromAngle = startAngle + zeroPos * (endAngle - startAngle);
    value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, juce::jmin (fromAngle, angle), juce::jmax (fromAngle, angle), true);
    g.setColour (Colours::accent);
    g.strokePath (value, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float capR = arcR - lineW * 1.6f;
    g.setColour (Colours::panel.brighter (0.08f));
    g.fillEllipse (centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f);

    const juce::Point<float> tip (centre.x + (capR - 3.0f) * std::sin (angle),
                                  centre.y - (capR - 3.0f) * std::cos (angle));
    g.setColour (Colours::text);
    g.drawLine ({ centre, tip }, 2.5f);
}

GuitarSlayerEditor::GuitarSlayerEditor (GuitarSlayerProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    // Header.
    setupChoice (source, ParamID::source,
                 "DI: piezo fixes and body model. Mic: tuned for a miked guitar. "
                 "DI + Mic: stereo track with the mic on input 1 (left) and the DI on input 2 (right).");
    setupChoice (style, ParamID::style, "Compression character for finger playing or pick strumming.");

    setupButton (learn, "Play for about 10 seconds: sets the input level, matches the tone to a reference "
                        "and finds resonances for TAME. Click again to cancel.");
    learn.onClick = [this]
    {
        if (proc.isLearning()) proc.cancelLearn();
        else                   proc.startLearn();
    };

    setupButton (bypass, "Level-matched bypass: compare raw and processed at equal loudness.");
    bypass.setClickingTogglesState (true);
    bypassAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ParamID::bypass, bypass);

    // Presets and A/B.
    presetBox.setTooltip ("Presets change the sound, never your Learn calibration, input level or source.");
    presetBox.setTextWhenNothingSelected ("Preset");
    addAndMakeVisible (presetBox);
    presetBox.onChange = [this]
    {
        const int index = presetBox.getSelectedItemIndex();
        if (index >= 0 && index < (int) presetEntries.size())
            proc.applyPreset (presetEntries[(size_t) index]);
    };
    auto step = [this] (int delta)
    {
        const int count = (int) presetEntries.size();
        if (count == 0) return;
        const int index = (juce::jmax (0, presetBox.getSelectedItemIndex()) + delta + count) % count;
        presetBox.setSelectedItemIndex (index);
    };
    setupButton (prevPreset, "Previous preset");
    setupButton (nextPreset, "Next preset");
    prevPreset.onClick = [step] { step (-1); };
    nextPreset.onClick = [step] { step (1); };
    setupButton (savePreset, "Save the current sound as your own preset.");
    savePreset.onClick = [this] { showSaveDialog(); };

    setupButton (slotA, "Compare two settings: A and B each remember their own knob positions.");
    setupButton (slotB, "Compare two settings: A and B each remember their own knob positions.");
    slotA.setClickingTogglesState (false);
    slotB.setClickingTogglesState (false);
    slotA.onClick = [this] { proc.selectAB (0); };
    slotB.onClick = [this] { proc.selectAB (1); };

    setupButton (advanced, "Show or hide the advanced panel.");
    advanced.onClick = [this] { setAdvancedVisible (! advancedVisible); };

    // Macros.
    setupKnob (macros[0], ParamID::body,    "BODY",    "Restores the wooden body sound a piezo pickup misses. With a body IR loaded: how much of the IR is used.", true);
    setupKnob (macros[1], ParamID::warmth,  "WARMTH",  "Low-end warmth and gentle tape saturation.", true);
    setupKnob (macros[2], ParamID::sparkle, "SPARKLE", "Presence and air. Harshness control follows it automatically.", true);
    setupKnob (macros[3], ParamID::punch,   "PUNCH",   "Left: smooth and even. Right: pick and finger attacks come through.", true);
    setupKnob (macros[4], ParamID::clean,   "CLEAN",   "How much quack, mud and boxiness is removed.", true);
    setupKnob (macros[5], ParamID::space,   "SPACE",   "Reverb amount and length. Lows and highs of the reverb are filtered so it never gets muddy.", true);
    setupKnob (macros[6], ParamID::echo,    "ECHO",    "Soft, filtered echo that follows the song tempo.", true);
    setupChoice (reverbType, ParamID::reverbType, "Room: small and close. Plate: dense and smooth. Hall: big and wide.");
    setupChoice (echoDiv, ParamID::echoDiv, "Echo time in note values of the song tempo.");

    // Levels and cleanup.
    setupKnob (input,  ParamID::input,  "INPUT",  "Input level. Learn sets it for you.", false);
    setupKnob (output, ParamID::output, "OUTPUT", "Output level.", false);
    setupKnob (noise,  ParamID::noise,  "NOISE",  "Turns down hiss between phrases. Keep it as low as does the job.", false);
    setupKnob (tame,   ParamID::tame,   "TAME",   "Calms notes that boom or ring. Uses the resonances found by Learn, so run Learn first.", false);
    setupChoice (hum, ParamID::hum, "Removes mains hum. 50 Hz in Europe, 60 Hz in America.");
    humLabel.setText ("HUM", juce::dontSendNotification);
    humLabel.setJustificationType (juce::Justification::centred);
    humLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    humLabel.setColour (juce::Label::textColourId, Colours::dim);
    addAndMakeVisible (humLabel);

    // Advanced panel.
    setupKnob (eqLow,     ParamID::eqLow,     "LOW",      "Low shelf at 120 Hz.", false);
    setupKnob (eqMid,     ParamID::eqMid,     "MID",      "Bell at 800 Hz.", false);
    setupKnob (eqHigh,    ParamID::eqHigh,    "HIGH",     "High shelf at 6 kHz.", false);
    setupKnob (lrnLow,    ParamID::lrnLow,    "LOW",      "Tone match set by Learn: low shelf at 120 Hz.", false);
    setupKnob (lrnLowMid, ParamID::lrnLowMid, "LOW-MID",  "Tone match set by Learn: 300 Hz.", false);
    setupKnob (lrnMid,    ParamID::lrnMid,    "MID",      "Tone match set by Learn: 2 kHz.", false);
    setupKnob (lrnHigh,   ParamID::lrnHigh,   "HIGH",     "Tone match set by Learn: high shelf at 7 kHz.", false);
    setupKnob (blend,     ParamID::blend,     "BLEND",    "DI + Mic mode: 0% = DI only, 100% = mic only.", false);
    setupKnob (align,     ParamID::align,     "ALIGN",    "DI + Mic mode: time offset between mic and DI. Learn sets it.", false);

    setupButton (useIr, "Use the loaded body IR instead of the built-in body model (DI source only).");
    useIrAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ParamID::useIr, useIr);
    setupButton (invertMic, "Flip the mic polarity in DI + Mic mode. Learn sets it.");
    invertAttachment = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, ParamID::invertMic, invertMic);

    setupButton (createIr, "Record the same playing with DI and a mic (a phone works), then pick the two files. "
                           "The plugin learns how your guitar really sounds.");
    createIr.onClick = [this] { chooseIrFiles(); };
    setupButton (loadIr, "Load an existing body IR (WAV).");
    loadIr.onClick = [this] { chooseIrToLoad(); };
    setupButton (removeIr, "Remove the body IR and use the built-in body model.");
    removeIr.onClick = [this] { proc.clearIr(); };

    for (auto* l : { &irName, &resonanceText, &statusLabel })
    {
        l->setFont (juce::FontOptions (13.0f));
        l->setColour (juce::Label::textColourId, Colours::dim);
        addAndMakeVisible (*l);
    }

    refreshPresets();
    setAdvancedVisible (false);
    startTimerHz (30);
}

GuitarSlayerEditor::~GuitarSlayerEditor()
{
    setLookAndFeel (nullptr);
}

void GuitarSlayerEditor::setupKnob (Knob& k, const char* paramId, const juce::String& name, const juce::String& tip, bool large)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, large ? 72 : 64, large ? 18 : 16);
    k.slider.setTooltip (tip);
    addAndMakeVisible (k.slider);

    k.label.setText (name, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (juce::FontOptions (large ? 13.0f : 12.0f, juce::Font::bold));
    k.label.setColour (juce::Label::textColourId, Colours::dim);
    addAndMakeVisible (k.label);

    k.attachment = std::make_unique<APVTS::SliderAttachment> (proc.apvts, paramId, k.slider);
}

void GuitarSlayerEditor::setupChoice (Choice& c, const char* paramId, const juce::String& tip)
{
    if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (paramId)))
        c.box.addItemList (param->choices, 1);
    c.box.setJustificationType (juce::Justification::centred);
    c.box.setTooltip (tip);
    addAndMakeVisible (c.box);
    c.attachment = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, paramId, c.box);
}

void GuitarSlayerEditor::setupButton (juce::Button& b, const juce::String& tip)
{
    b.setTooltip (tip);
    addAndMakeVisible (b);
}

void GuitarSlayerEditor::refreshPresets()
{
    presetEntries = proc.getPresetList();
    presetBox.clear (juce::dontSendNotification);
    bool addedSeparator = false;
    for (size_t i = 0; i < presetEntries.size(); ++i)
    {
        if (! presetEntries[i].factory && ! addedSeparator)
        {
            presetBox.addSeparator();
            addedSeparator = true;
        }
        presetBox.addItem (presetEntries[i].name, (int) i + 1);
    }

    shownPresetName = proc.getPresetName();
    for (size_t i = 0; i < presetEntries.size(); ++i)
        if (presetEntries[i].name == shownPresetName)
            presetBox.setSelectedItemIndex ((int) i, juce::dontSendNotification);
}

void GuitarSlayerEditor::showSaveDialog()
{
    auto* window = new juce::AlertWindow ("Save preset", "Name of the new preset:", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", proc.getPresetName());
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<GuitarSlayerEditor> safe (this);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, window] (int result)
    {
        if (safe == nullptr || result != 1) return;
        juce::String error;
        if (safe->proc.saveUserPreset (window->getTextEditorContents ("name"), error))
            safe->refreshPresets();
        else
            safe->statusLabel.setText (error, juce::dontSendNotification);
    }), true);
}

void GuitarSlayerEditor::chooseIrFiles()
{
    chooser = std::make_unique<juce::FileChooser> ("Step 1 of 2: choose the DI recording", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        pendingDiFile = fc.getResult();
        if (! pendingDiFile.existsAsFile()) return;

        chooser = std::make_unique<juce::FileChooser> ("Step 2 of 2: choose the mic recording of the same take",
                                                       pendingDiFile.getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc2)
        {
            const auto micFile = fc2.getResult();
            if (micFile.existsAsFile()) proc.createIr (pendingDiFile, micFile);
        });
    });
}

void GuitarSlayerEditor::chooseIrToLoad()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a body IR", gs::userIrFolder(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (file.existsAsFile())
        {
            proc.loadIr (file);
            proc.apvts.getParameter (ParamID::useIr)->setValueNotifyingHost (1.0f);
        }
    });
}

void GuitarSlayerEditor::setAdvancedVisible (bool shouldShow)
{
    advancedVisible = shouldShow;
    advanced.setToggleState (shouldShow, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &eqLow.slider, &eqLow.label, &eqMid.slider, &eqMid.label, &eqHigh.slider, &eqHigh.label,
             &lrnLow.slider, &lrnLow.label, &lrnLowMid.slider, &lrnLowMid.label, &lrnMid.slider, &lrnMid.label,
             &lrnHigh.slider, &lrnHigh.label, &blend.slider, &blend.label, &align.slider, &align.label,
             &useIr, &invertMic, &createIr, &loadIr, &removeIr, &irName, &resonanceText })
        c->setVisible (shouldShow);
    setSize (editorWidth, shouldShow ? advancedHeight : simpleHeight);
}

void GuitarSlayerEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
    g.drawText ("GUITARSLAYER", 24, 12, 300, 30, juce::Justification::centredLeft);
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("ACOUSTIC DI MIXER", 26, 38, 300, 16, juce::Justification::centredLeft);

    auto panel = [&] (juce::Rectangle<int> r) { g.setColour (Colours::panel); g.fillRoundedRectangle (r.toFloat(), 8.0f); };
    auto caption = [&] (const juce::String& t, int x, int y, int w)
    {
        g.setColour (Colours::dim.withAlpha (0.8f));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (t, x, y, w, 14, juce::Justification::centredLeft);
    };

    panel (mainPanel);
    panel (bottomPanel);
    caption ("LEVELS", 30, bottomPanel.getY() + 6, 100);
    caption ("CLEANUP", 250, bottomPanel.getY() + 6, 100);
    caption ("METERS", meterArea.getX(), bottomPanel.getY() + 6, 100);

    if (advancedVisible)
    {
        panel (advancedPanel);
        const int y1 = advancedPanel.getY() + 6, y2 = advancedPanel.getY() + 112;
        caption ("EQ", 30, y1, 100);
        caption ("LEARNED TONE MATCH", 300, y1, 200);
        caption ("BODY IR", 30, y2, 100);
        caption ("DI + MIC", 620, y2, 100);
    }

    // Meters: IN and OUT show peak level (-60..0 dB), GR shows compression (0..12 dB).
    auto area = meterArea.withTrimmedTop (18);
    const int rowH = area.getHeight() / 3;
    auto drawMeter = [&] (const juce::String& name, float fraction, juce::Colour c, bool fromRight)
    {
        auto row = area.removeFromTop (rowH).reduced (0, 6);
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (name, row.removeFromLeft (36), juce::Justification::centredLeft);
        g.setColour (Colours::track);
        g.fillRoundedRectangle (row.toFloat(), 3.0f);
        const int w = (int) (row.getWidth() * juce::jlimit (0.0f, 1.0f, fraction));
        auto bar = fromRight ? row.removeFromRight (w) : row.removeFromLeft (w);
        g.setColour (c);
        g.fillRoundedRectangle (bar.toFloat(), 3.0f);
    };
    auto levelFraction = [] (float db) { return (db + 60.0f) / 60.0f; };
    drawMeter ("IN",  levelFraction (inDb), inDb > -3.0f ? juce::Colours::orangered : Colours::meter, false);
    drawMeter ("GR",  grDb / 12.0f, Colours::accent, true);
    drawMeter ("OUT", levelFraction (outDb), outDb > -1.5f ? juce::Colours::orangered : Colours::meter, false);
}

void GuitarSlayerEditor::layoutKnob (Knob& k, juce::Rectangle<int> area)
{
    k.label.setBounds (area.removeFromTop (18));
    k.slider.setBounds (area);
}

void GuitarSlayerEditor::resized()
{
    // Header: title on the left, main switches on the right.
    auto header = juce::Rectangle<int> (0, 16, editorWidth - 24, 28);
    bypass.setBounds (header.removeFromRight (90));
    header.removeFromRight (8);
    learn.setBounds (header.removeFromRight (120));
    header.removeFromRight (8);
    style.box.setBounds (header.removeFromRight (110));
    header.removeFromRight (8);
    source.box.setBounds (header.removeFromRight (130));

    // Preset row.
    auto row = juce::Rectangle<int> (24, 58, editorWidth - 48, 26);
    advanced.setBounds (row.removeFromRight (110));
    presetBox.setBounds (row.removeFromLeft (260));
    row.removeFromLeft (4);
    prevPreset.setBounds (row.removeFromLeft (28));
    row.removeFromLeft (2);
    nextPreset.setBounds (row.removeFromLeft (28));
    row.removeFromLeft (8);
    savePreset.setBounds (row.removeFromLeft (64));
    row.removeFromLeft (20);
    slotA.setBounds (row.removeFromLeft (34));
    row.removeFromLeft (2);
    slotB.setBounds (row.removeFromLeft (34));

    // Macros.
    auto macroArea = mainPanel.reduced (8, 10);
    const int colW = macroArea.getWidth() / (int) macros.size();
    for (size_t i = 0; i < macros.size(); ++i)
    {
        auto col = macroArea.removeFromLeft (colW);
        auto bottom = col.removeFromBottom (30);
        layoutKnob (macros[i], col);
        if (i == 5) reverbType.box.setBounds (bottom.reduced (10, 3));
        if (i == 6) echoDiv.box.setBounds (bottom.reduced (10, 3));
    }

    // Levels, cleanup, meters.
    auto lower = bottomPanel.reduced (12, 8).withTrimmedTop (14);
    layoutKnob (input, lower.removeFromLeft (100));
    layoutKnob (output, lower.removeFromLeft (100));
    lower.removeFromLeft (22);
    auto humCol = lower.removeFromLeft (100);
    humLabel.setBounds (humCol.removeFromTop (18));
    hum.box.setBounds (humCol.withSizeKeepingCentre (92, 26));
    layoutKnob (noise, lower.removeFromLeft (100));
    layoutKnob (tame, lower.removeFromLeft (100));
    lower.removeFromLeft (24);
    meterArea = lower.withY (bottomPanel.getY() + 6).withBottom (bottomPanel.getBottom() - 8);

    statusLabel.setBounds (24, 480, editorWidth - 48, 26);

    // Advanced panel: EQ and learned match on top, body IR and DI + Mic below.
    auto adv = advancedPanel.reduced (12, 8);
    auto top = adv.removeFromTop (100).withTrimmedTop (14);
    for (auto* k : { &eqLow, &eqMid, &eqHigh }) layoutKnob (*k, top.removeFromLeft (80));
    top.removeFromLeft (26);
    for (auto* k : { &lrnLow, &lrnLowMid, &lrnMid, &lrnHigh }) layoutKnob (*k, top.removeFromLeft (80));
    top.removeFromLeft (16);
    resonanceText.setBounds (top.reduced (0, 10));

    auto lowerAdv = adv.withTrimmedTop (18);
    auto irArea = lowerAdv.removeFromLeft (580);
    auto irButtons = irArea.removeFromTop (28);
    createIr.setBounds (irButtons.removeFromLeft (120));
    irButtons.removeFromLeft (8);
    loadIr.setBounds (irButtons.removeFromLeft (100));
    irButtons.removeFromLeft (8);
    removeIr.setBounds (irButtons.removeFromLeft (80));
    irButtons.removeFromLeft (16);
    useIr.setBounds (irButtons);
    irName.setBounds (irArea.removeFromTop (30));

    for (auto* k : { &blend, &align }) layoutKnob (*k, lowerAdv.removeFromLeft (80));
    invertMic.setBounds (lowerAdv.withSizeKeepingCentre (lowerAdv.getWidth(), 28));
}

void GuitarSlayerEditor::timerCallback()
{
    auto toDb = [] (float lin) { return lin > 0.0f ? juce::Decibels::gainToDecibels (lin, -100.0f) : -100.0f; };
    const float newIn = toDb (proc.engine.takeInputPeak());
    const float newOut = toDb (proc.engine.takeOutputPeak());
    const float newGr = proc.engine.takeGainReduction();

    // Fast rise, slow fall so short peaks are readable.
    inDb  = newIn  > inDb  ? newIn  : inDb  - 1.5f;
    outDb = newOut > outDb ? newOut : outDb - 1.5f;
    grDb  = newGr  > grDb  ? newGr  : juce::jmax (newGr, grDb - 0.4f);
    repaint (meterArea);

    // Learn button shows progress while learning.
    const bool learning = proc.isLearning();
    learn.setToggleState (learning, juce::dontSendNotification);
    learn.setButtonText (learning ? "LEARNING " + juce::String (juce::roundToInt (proc.getLearnProgress() * 100.0f)) + "%"
                                  : "LEARN");

    slotA.setToggleState (proc.getABSlot() == 0, juce::dontSendNotification);
    slotB.setToggleState (proc.getABSlot() == 1, juce::dontSendNotification);

    if (proc.getStatusVersion() != shownStatusVersion)
    {
        shownStatusVersion = proc.getStatusVersion();
        statusLabel.setText (proc.getStatus(), juce::dontSendNotification);
    }

    if (proc.getPresetName() != shownPresetName)
        refreshPresets();

    // Advanced panel info.
    const auto ir = proc.getIrName();
    irName.setText (proc.isBuildingIr() ? "Creating IR, this takes a few seconds..."
                    : ir.isEmpty() ? "No IR loaded: the built-in body model is used."
                                   : "Loaded: " + ir, juce::dontSendNotification);
    createIr.setEnabled (! proc.isBuildingIr());

    juce::StringArray res;
    for (const auto& r : proc.getResonances())
        if (r.freq > 0.0f)
            res.add (r.freq >= 1000.0f ? juce::String (r.freq / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (r.freq)) + " Hz");
    resonanceText.setText (res.isEmpty() ? "Resonances: run Learn to find them (TAME uses them)."
                                         : "Resonances for TAME: " + res.joinIntoString (", "), juce::dontSendNotification);
}
