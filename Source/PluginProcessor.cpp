#include "PluginProcessor.h"
#include "PluginEditor.h"

GuitarSlayerProcessor::GuitarSlayerProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "GuitarSlayer", createLayout())
{
    auto raw = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    p = { raw (ParamID::source), raw (ParamID::style), raw (ParamID::body), raw (ParamID::warmth),
          raw (ParamID::sparkle), raw (ParamID::punch), raw (ParamID::clean), raw (ParamID::space),
          raw (ParamID::reverbType), raw (ParamID::echo), raw (ParamID::echoDiv), raw (ParamID::hum),
          raw (ParamID::noise), raw (ParamID::tame), raw (ParamID::input), raw (ParamID::output),
          raw (ParamID::bypass), raw (ParamID::eqLow), raw (ParamID::eqMid), raw (ParamID::eqHigh),
          raw (ParamID::lrnLow), raw (ParamID::lrnLowMid), raw (ParamID::lrnMid), raw (ParamID::lrnHigh),
          raw (ParamID::useIr), raw (ParamID::blend), raw (ParamID::align), raw (ParamID::invertMic) };

    for (auto& r : resonanceData) r.store (0.0f);
    setStatus ("Tip: press LEARN and play for about 10 seconds, then pick a preset.");
    startTimerHz (10);
}

GuitarSlayerProcessor::~GuitarSlayerProcessor()
{
    stopTimer();
    if (irJob != nullptr) irJob->waitForThreadToExit (-1);
}

juce::AudioProcessorValueTreeState::ParameterLayout GuitarSlayerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto percent = [&] (const char* id, const char* name, float def)
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 100.0f, 0.1f), def,
            AudioParameterFloatAttributes()
                .withLabel ("%")
                .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + "%"; })
                .withValueFromStringFunction ([] (const String& t) { return t.retainCharacters ("0123456789.-").getFloatValue(); })));
    };
    auto decibels = [&] (const char* id, const char* name, float lo, float hi, float def)
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 0.1f), def,
            AudioParameterFloatAttributes()
                .withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return (v > 0.04f ? "+" : "") + String (v, 1) + " dB"; })
                .withValueFromStringFunction ([] (const String& t) { return t.retainCharacters ("0123456789.-").getFloatValue(); })));
    };
    auto choice = [&] (const char* id, const char* name, StringArray items, int def)
    {
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def));
    };
    auto toggle = [&] (const char* id, const char* name, bool def)
    {
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };

    choice (ParamID::source, "Source", { "DI (Piezo)", "Mic", "DI + Mic" }, 0);
    choice (ParamID::style, "Style", { "Fingers", "Pick" }, 0);

    percent (ParamID::body,    "Body",    50.0f);
    percent (ParamID::warmth,  "Warmth",  50.0f);
    percent (ParamID::sparkle, "Sparkle", 50.0f);
    percent (ParamID::punch,   "Punch",   50.0f);
    percent (ParamID::clean,   "Clean",   50.0f);
    percent (ParamID::space,   "Space",   25.0f);
    choice (ParamID::reverbType, "Reverb Type", { "Room", "Plate", "Hall" }, 1);
    percent (ParamID::echo,    "Echo",    0.0f);
    choice (ParamID::echoDiv, "Echo Time", { "1/4", "1/8", "1/8 dotted" }, 2);

    choice (ParamID::hum, "Hum Filter", { "Off", "50 Hz", "60 Hz" }, 0);
    percent (ParamID::noise, "Noise Reduction", 0.0f);
    percent (ParamID::tame,  "Tame Resonances", 0.0f);

    decibels (ParamID::input,  "Input",  -24.0f, 24.0f, 0.0f);
    decibels (ParamID::output, "Output", -24.0f, 12.0f, 0.0f);
    toggle (ParamID::bypass, "Bypass (level-matched)", false);

    decibels (ParamID::eqLow,  "EQ Low",  -6.0f, 6.0f, 0.0f);
    decibels (ParamID::eqMid,  "EQ Mid",  -6.0f, 6.0f, 0.0f);
    decibels (ParamID::eqHigh, "EQ High", -6.0f, 6.0f, 0.0f);

    decibels (ParamID::lrnLow,    "Match Low",     -6.0f, 6.0f, 0.0f);
    decibels (ParamID::lrnLowMid, "Match Low-Mid", -6.0f, 6.0f, 0.0f);
    decibels (ParamID::lrnMid,    "Match Mid",     -6.0f, 6.0f, 0.0f);
    decibels (ParamID::lrnHigh,   "Match High",    -6.0f, 6.0f, 0.0f);

    toggle (ParamID::useIr, "Use Body IR", false);
    percent (ParamID::blend, "DI/Mic Blend", 50.0f);
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::align, 1 }, "Mic Align", NormalisableRange<float> (-10.0f, 10.0f, 0.01f), 0.0f,
        AudioParameterFloatAttributes()
            .withLabel ("ms")
            .withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " ms"; })
            .withValueFromStringFunction ([] (const String& t) { return t.retainCharacters ("0123456789.-").getFloatValue(); })));
    toggle (ParamID::invertMic, "Mic Polarity Invert", false);

    return layout;
}

bool GuitarSlayerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void GuitarSlayerProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (0);
}

void GuitarSlayerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    gs::Settings s;
    s.source       = (gs::Source) juce::roundToInt (p.source->load());
    s.pick         = p.style->load() > 0.5f;
    s.body         = p.body->load() * 0.01f;
    s.warmth       = p.warmth->load() * 0.01f;
    s.sparkle      = p.sparkle->load() * 0.01f;
    s.punch        = p.punch->load() * 0.01f;
    s.clean        = p.clean->load() * 0.01f;
    s.space        = p.space->load() * 0.01f;
    s.echo         = p.echo->load() * 0.01f;
    s.noise        = p.noise->load() * 0.01f;
    s.tame         = p.tame->load() * 0.01f;
    s.reverbType   = juce::roundToInt (p.reverbType->load());
    s.echoDivision = juce::roundToInt (p.echoDiv->load());
    s.hum          = juce::roundToInt (p.hum->load());
    s.inputDb      = p.input->load();
    s.outputDb     = p.output->load();
    s.eqLow        = p.eqLow->load();
    s.eqMid        = p.eqMid->load();
    s.eqHigh       = p.eqHigh->load();
    s.learnedEq    = { p.lrnLow->load(), p.lrnLowMid->load(), p.lrnMid->load(), p.lrnHigh->load() };
    s.useIr        = p.useIr->load() > 0.5f;
    s.blend        = p.blend->load() * 0.01f;
    s.alignMs      = p.align->load();
    s.invertMic    = p.invertMic->load() > 0.5f;
    s.bypass       = p.bypass->load() > 0.5f;
    for (size_t i = 0; i < 3; ++i)
        s.resonances[i] = { resonanceData[i * 3].load(), resonanceData[i * 3 + 1].load(), resonanceData[i * 3 + 2].load() };

    if (auto* host = getPlayHead())
        if (auto pos = host->getPosition())
            if (auto bpm = pos->getBpm())
                s.bpm = *bpm;

    const int numIn = getTotalNumInputChannels();
    const float* inA = numIn > 0 ? buffer.getReadPointer (0) : nullptr;
    const float* inB = numIn > 1 ? buffer.getReadPointer (1) : nullptr;
    if (inA == nullptr)
    {
        buffer.clear();
        return;
    }

    // The engine reads its input before writing each output sample of the same
    // index, so in-place processing is safe.
    engine.process (inA, inB, buffer.getNumSamples(), buffer.getWritePointer (0), buffer.getWritePointer (1), s);
}

// --- Learn ---

void GuitarSlayerProcessor::startLearn()
{
    engine.startLearn();
    setStatus ("Learning... play the way you will play in the song (about 10 seconds of playing).");
}

void GuitarSlayerProcessor::cancelLearn()
{
    engine.cancelLearn();
    setStatus ("Learn cancelled.");
}

void GuitarSlayerProcessor::timerCallback()
{
    if (engine.learnFinished())
    {
        const int source = juce::roundToInt (p.source->load());
        const auto result = gs::analyseLearn (engine.getLearnCapture(), source, currentRate);
        engine.acknowledgeLearn();

        if (result.valid)
        {
            setParam (ParamID::input, result.inputDb);
            setParam (ParamID::lrnLow, result.eq[0]);
            setParam (ParamID::lrnLowMid, result.eq[1]);
            setParam (ParamID::lrnMid, result.eq[2]);
            setParam (ParamID::lrnHigh, result.eq[3]);
            setResonances (result.resonances);
            if (result.hasAlignment)
            {
                setParam (ParamID::align, result.alignMs);
                setParam (ParamID::invertMic, result.invertMic ? 1.0f : 0.0f);
            }
        }
        setStatus ((result.valid ? "Learned. " : "") + result.summary);
    }

    if (irJob != nullptr && irJob->done.load())
    {
        irJob->waitForThreadToExit (-1);
        const auto result = irJob->result;
        irJob.reset();
        if (result.ok)
        {
            loadIr (result.file);
            setParam (ParamID::useIr, 1.0f);
        }
        setStatus (result.message);
    }
}

void GuitarSlayerProcessor::setResonances (const std::array<gs::Resonance, 3>& r)
{
    juce::ValueTree node ("Resonances");
    for (size_t i = 0; i < 3; ++i)
    {
        resonanceData[i * 3].store (r[i].freq);
        resonanceData[i * 3 + 1].store (r[i].thresholdDb);
        resonanceData[i * 3 + 2].store (r[i].excessDb);
        juce::ValueTree item ("Resonance");
        item.setProperty ("freq", r[i].freq, nullptr);
        item.setProperty ("threshold", r[i].thresholdDb, nullptr);
        item.setProperty ("excess", r[i].excessDb, nullptr);
        node.appendChild (item, nullptr);
    }
    apvts.state.removeChild (apvts.state.getChildWithName ("Resonances"), nullptr);
    apvts.state.appendChild (node, nullptr);
}

void GuitarSlayerProcessor::readResonancesFromState()
{
    std::array<gs::Resonance, 3> r {};
    const auto node = apvts.state.getChildWithName ("Resonances");
    for (int i = 0; i < juce::jmin (3, node.getNumChildren()); ++i)
    {
        const auto item = node.getChild (i);
        r[(size_t) i] = { (float) item.getProperty ("freq", 0.0f), (float) item.getProperty ("threshold", 0.0f),
                          (float) item.getProperty ("excess", 0.0f) };
    }
    setResonances (r);
}

std::array<gs::Resonance, 3> GuitarSlayerProcessor::getResonances() const
{
    std::array<gs::Resonance, 3> r {};
    for (size_t i = 0; i < 3; ++i)
        r[i] = { resonanceData[i * 3].load(), resonanceData[i * 3 + 1].load(), resonanceData[i * 3 + 2].load() };
    return r;
}

// --- Body IR ---

void GuitarSlayerProcessor::loadIr (const juce::File& file)
{
    juce::AudioBuffer<float> ir;
    double rate = 0.0;
    juce::String error;
    if (! gs::loadIrFile (file, ir, rate, error))
    {
        setStatus (error);
        return;
    }
    engine.loadBodyIr (std::move (ir), rate);
    apvts.state.setProperty ("irPath", file.getFullPathName(), nullptr);
    setStatus ("Body IR loaded: " + file.getFileName());
}

void GuitarSlayerProcessor::clearIr()
{
    engine.clearBodyIr();
    apvts.state.setProperty ("irPath", "", nullptr);
    setParam (ParamID::useIr, 0.0f);
    setStatus ("Body IR removed. The built-in body model is used.");
}

void GuitarSlayerProcessor::createIr (const juce::File& diFile, const juce::File& micFile)
{
    if (irJob != nullptr) return;
    const auto name = diFile.getFileNameWithoutExtension() + " body";
    const auto out = gs::userIrFolder().getNonexistentChildFile (juce::File::createLegalFileName (name), ".wav");
    irJob = std::make_unique<IrJob> (diFile, micFile, out);
    irJob->startThread();
    setStatus ("Creating body IR from " + diFile.getFileName() + " and " + micFile.getFileName() + "...");
}

juce::String GuitarSlayerProcessor::getIrName() const
{
    const juce::File f (apvts.state.getProperty ("irPath").toString());
    return engine.hasBodyIr() && f.getFullPathName().isNotEmpty() ? f.getFileNameWithoutExtension() : juce::String();
}

// --- Presets and A/B ---

int GuitarSlayerProcessor::getNumPrograms()
{
    return (int) gs::factoryPresets().size();
}

void GuitarSlayerProcessor::setCurrentProgram (int index)
{
    const auto& presets = gs::factoryPresets();
    if (index < 0 || index >= (int) presets.size()) return;
    currentProgram = index;
    applyPreset ({ presets[(size_t) index].name, true, index, {} });
}

const juce::String GuitarSlayerProcessor::getProgramName (int index)
{
    const auto& presets = gs::factoryPresets();
    return index >= 0 && index < (int) presets.size() ? presets[(size_t) index].name : juce::String();
}

std::vector<GuitarSlayerProcessor::PresetEntry> GuitarSlayerProcessor::getPresetList() const
{
    std::vector<PresetEntry> list;
    const auto& factory = gs::factoryPresets();
    for (size_t i = 0; i < factory.size(); ++i)
        list.push_back ({ factory[i].name, true, (int) i, {} });
    for (const auto& f : gs::listUserPresets())
        list.push_back ({ f.getFileNameWithoutExtension(), false, -1, f });
    return list;
}

void GuitarSlayerProcessor::applyPreset (const PresetEntry& entry)
{
    if (entry.factory)
    {
        gs::applyValues (apvts, gs::factoryPresets()[(size_t) entry.index].values);
        currentProgram = entry.index;
    }
    else if (! gs::loadUserPreset (apvts, entry.file))
    {
        setStatus ("Could not read preset " + entry.file.getFileName());
        return;
    }
    apvts.state.setProperty ("presetName", entry.name, nullptr);
    setStatus ("Preset: " + entry.name);
}

bool GuitarSlayerProcessor::saveUserPreset (const juce::String& name, juce::String& error)
{
    if (! gs::saveUserPreset (apvts, name, error)) return false;
    apvts.state.setProperty ("presetName", name.trim(), nullptr);
    setStatus ("Preset saved: " + name.trim());
    return true;
}

void GuitarSlayerProcessor::selectAB (int slot)
{
    if (slot == abSlot || slot < 0 || slot > 1) return;

    // Remember every parameter of the current slot (bypass excluded).
    juce::ValueTree snapshot ("AB");
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (ranged->getParameterID() != ParamID::bypass)
                snapshot.setProperty (ranged->getParameterID(), ranged->getValue(), nullptr);
    abState[(size_t) abSlot] = snapshot;

    // An empty slot starts as a copy of the current settings.
    const auto& target = abState[(size_t) slot];
    if (target.isValid())
        for (auto* param : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
                if (target.hasProperty (ranged->getParameterID()))
                {
                    ranged->beginChangeGesture();
                    ranged->setValueNotifyingHost ((float) target.getProperty (ranged->getParameterID()));
                    ranged->endChangeGesture();
                }

    abSlot = slot;
    setStatus (juce::String ("Comparing: ") + (slot == 0 ? "A" : "B"));
}

// --- Helpers and state ---

void GuitarSlayerProcessor::setParam (const char* id, float plainValue)
{
    if (auto* param = apvts.getParameter (id))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (plainValue));
        param->endChangeGesture();
    }
}

void GuitarSlayerProcessor::setStatus (const juce::String& text)
{
    status = text;
    ++statusVersion;
}

void GuitarSlayerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void GuitarSlayerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            readResonancesFromState();

            const juce::File ir (apvts.state.getProperty ("irPath").toString());
            if (ir.existsAsFile()) loadIr (ir);
            else                   engine.clearBodyIr();
        }
}

juce::AudioProcessorEditor* GuitarSlayerProcessor::createEditor()
{
    return new GuitarSlayerEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GuitarSlayerProcessor();
}
