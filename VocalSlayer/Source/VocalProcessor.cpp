#include "VocalProcessor.h"
#include "VocalEditor.h"

using namespace vs;

// The AI fit on a background thread: analysis of the take (once per take) and the fit for a style.
class VocalSlayerProcessor::AiJob : public juce::Thread
{
public:
    AiJob (std::shared_ptr<const ai::Recording> t, std::shared_ptr<const ai::Features> f, ai::Request r)
        : juce::Thread ("VocalSlayer AI"), take (std::move (t)), features (std::move (f)), request (std::move (r))
    {
        startThread (juce::Thread::Priority::low);
    }
    ~AiJob() override
    {
        cancel.store (true);
        stopThread (15000);
    }
    void run() override
    {
        if (features == nullptr)
        {
            features = std::make_shared<const ai::Features> (ai::analyse (*take, &cancel));
            if (cancel.load()) return;
        }
        result = ai::optimise (*take, *features, request, &cancel);
        finished.store (! cancel.load());
    }
    bool isFinished() const { return finished.load(); }

    std::shared_ptr<const ai::Recording> take;
    std::shared_ptr<const ai::Features> features;
    ai::Request request;
    ai::Result result;

private:
    std::atomic<bool> cancel { false }, finished { false };
};

VocalSlayerProcessor::VocalSlayerProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain (Beat)", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, &undoManager, "VocalSlayer", createLayout())
{
    for (const auto& p : paramTable()) raw.push_back (apvts.getRawParameterValue (p.id));
    for (auto& r : resonanceData) r.store (0.0f);
    loadFavourites();
    setStatus ("Tip: press ANALYZE VOICE and sing for about 15 seconds. The AI sets up the chain for your voice.");
    startTimerHz (10);
}

VocalSlayerProcessor::~VocalSlayerProcessor()
{
    stopTimer();
    aiJob.reset();
}

bool VocalSlayerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const bool mainOk = layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
                     && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    if (layouts.inputBuses.size() < 2) return mainOk;
    const auto side = layouts.getChannelSet (true, 1);
    return mainOk && (side.isDisabled() || side == juce::AudioChannelSet::mono() || side == juce::AudioChannelSet::stereo());
}

void VocalSlayerProcessor::prepareToPlay (double sampleRate, int)
{
    currentRate = sampleRate;
    const auto print = apvts.state.getProperty ("noisePrint").toString();
    engine.prepare (sampleRate);
    if (print.isNotEmpty() && (double) apvts.state.getProperty ("noisePrintRate", 0.0) == sampleRate)
    {
        juce::MemoryBlock mb;
        mb.fromBase64Encoding (print);
        std::vector<float> p (mb.getSize() / sizeof (float));
        std::memcpy (p.data(), mb.getData(), p.size() * sizeof (float));
        engine.setNoiseProfile (p);
    }
    reportedLatency = engine.latencyFor (currentValues());
    setLatencySamples (reportedLatency);
}

// The latency follows the chain (only the modules in it count) and tracking mode (zero).
void VocalSlayerProcessor::updateLatency()
{
    const int latency = engine.latencyFor (currentValues());
    if (latency == reportedLatency) return;
    const bool trackingChanged = (latency == 0) != (reportedLatency == 0);
    reportedLatency = latency;
    setLatencySamples (latency);
    if (! trackingChanged) return;
    if (getValue (pTracking) > 0.5f)
        setStatus ("Tracking mode: zero latency for recording. Tune, pitch FX, spectral cleanup and de-click are paused.");
    else
        setStatus ("Mix mode: full quality (" + juce::String (juce::roundToInt (1000.0 * latency / currentRate)) + " ms latency, compensated by the host).");
}

vs::Values VocalSlayerProcessor::currentValues() const
{
    Values v {};
    for (size_t i = 0; i < raw.size(); ++i) v[i] = raw[i]->load();
    return v;
}

void VocalSlayerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (size_t i = 0; i < raw.size(); ++i) values[i] = raw[i]->load();

    Context ctx;
    for (size_t i = 0; i < 3; ++i)
        ctx.resonances[i] = { resonanceData[i * 3].load(), resonanceData[i * 3 + 1].load(), resonanceData[i * 3 + 2].load() };
    if (auto* host = getPlayHead())
        if (auto pos = host->getPosition())
        {
            if (auto bpm = pos->getBpm()) ctx.bpm = *bpm;
            if (auto ppq = pos->getPpqPosition()) ctx.ppq = *ppq;
            ctx.playing = pos->getIsPlaying();
        }
    lastBpm.store (ctx.bpm);

    auto main = getBusBuffer (buffer, true, 0);
    if (main.getNumChannels() == 0) { buffer.clear(); return; }
    const float* sideA = nullptr;
    const float* sideB = nullptr;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto side = getBusBuffer (buffer, true, 1);
        if (side.getNumChannels() > 0) sideA = side.getReadPointer (0);
        if (side.getNumChannels() > 1) sideB = side.getReadPointer (1);
    }
    auto out = getBusBuffer (buffer, false, 0);
    engine.process (main.getReadPointer (0), main.getNumChannels() > 1 ? main.getReadPointer (1) : nullptr, sideA, sideB,
                    buffer.getNumSamples(), out.getWritePointer (0), out.getWritePointer (1), values, ctx);
}

// --- Parameters -------------------------------------------------------------

juce::RangedAudioParameter* VocalSlayerProcessor::getParam (int param) const
{
    return apvts.getParameter (paramTable()[(size_t) param].id);
}

void VocalSlayerProcessor::setValue (int param, float plainValue)
{
    if (auto* p = getParam (param))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
        p->endChangeGesture();
    }
}

// --- Analyze and AI ------------------------------------------------------------

void VocalSlayerProcessor::startAnalyze()
{
    engine.startAnalyze();
    setStatus ("Analyzing... sing the song the way you will record it (about 15 seconds of singing).");
}

void VocalSlayerProcessor::cancelAnalyze()
{
    engine.cancelAnalyze();
    setStatus ("Analyze cancelled.");
}

void VocalSlayerProcessor::timerCallback()
{
    updateLatency();

    if (engine.analyzeFinished())
    {
        auto take = std::make_shared<ai::Recording>();
        take->sampleRate = currentRate;
        take->voice = engine.takeRecording (&take->beat);
        engine.acknowledgeAnalyze();
        aiTake = take;
        aiFeatures = nullptr;
        aiTakeEncoded.clear();
        startAiJob (1.0f, "AI: listening to your take and fitting the chain...");
    }

    if (aiJob != nullptr && aiJob->isFinished())
    {
        std::unique_ptr<AiJob> job;
        std::swap (job, aiJob);
        if (job->features != nullptr && job->features->valid && job->take == aiTake) aiFeatures = job->features;
        applyAiResult (job->result);
    }

    if (learnNoiseRunning && ! engine.getSpectral().isLearning())
    {
        learnNoiseRunning = false;
        const auto p = engine.getSpectral().getProfile();
        juce::MemoryBlock mb (p.data(), p.size() * sizeof (float));
        apvts.state.setProperty ("noisePrint", mb.toBase64Encoding(), nullptr);
        apvts.state.setProperty ("noisePrintRate", currentRate, nullptr);
        setValue (pDenoiseMode, 1.0f);
        if (getValue (pDenoise) < 1.0f) setValue (pDenoise, 50.0f);
        setStatus ("Noise print learned. Denoise now uses it (mode: Learned).");
    }
}

bool VocalSlayerProcessor::hasAuto (ModuleRef m) const
{
    switch (m.type)
    {
        case MType::cleanEq: case MType::declick: case MType::denoise: case MType::gate: case MType::plosive: case MType::breath:
        case MType::ride: case MType::sit: case MType::tune: case MType::deesser: case MType::comp:
        case MType::delay: case MType::reverb: case MType::imager: case MType::limiter:
            return true;
        case MType::eq:   // the tone match lives in the tone EQ
        {
            const auto v = currentValues();
            return toneEqOf (chainOf (v), v) == m;
        }
        default:
            return false;
    }
}

void VocalSlayerProcessor::autoModule (ModuleRef m)
{
    const double bpm = juce::jlimit (40.0, 240.0, lastBpm.load());
    auto p = [m] (int field) { return modParam (m, field); };
    switch (m.type)
    {
        case MType::cleanEq:
            if (! profile.valid) break;
            setValue (pHpf, profile.hpfHz);
            setValue (pMudFreq, profile.mudHz);
            if (profile.resonances[0].freq > 0.0f) { setValue (pTame, 60.0f); setValue (pTameDepth, 6.0f); }   // resonances found: tame them
            break;
        case MType::denoise:
            setValue (pDenoise, profile.valid ? profile.denoise : 30.0f);
            setValue (pSmooth, 25.0f);
            setValue (pSmoothMode, 0.0f);
            setValue (pSmoothAttack, 5.0f);
            setValue (pSmoothSharp, 50.0f);
            break;
        case MType::gate:     setValue (p (gThr), profile.valid ? profile.gateDb : -50.0f); break;
        case MType::plosive:  setValue (p (plAmount), profile.valid ? profile.deplosive : 40.0f); break;
        case MType::declick:  setValue (pDeclick, 25.0f); break;
        case MType::breath:   setValue (pBreath, 30.0f); break;
        case MType::ride:     setValue (pRide, profile.valid ? profile.ride : 40.0f); break;
        case MType::sit:
            if (profile.valid && profile.deessHz > 0.0f)   // focus: presence band, up to just below the sibilance
            {
                setValue (pSitLow, 700.0f);
                setValue (pSitHigh, juce::jlimit (2000.0f, 12000.0f, profile.deessHz * 0.8f));
            }
            break;
        case MType::tune:
            if (profile.valid && profile.key >= 0)
            {
                setValue (pKey, (float) profile.key);
                const int scale = juce::roundToInt (getValue (pScale));
                if (scale <= 2) setValue (pScale, profile.minor ? 2.0f : 1.0f);   // keep special scales
            }
            break;
        case MType::eq:
            if (! profile.valid) break;
            setValue (pMatchLow, profile.matchEq[0]);
            setValue (pMatchLowMid, profile.matchEq[1]);
            setValue (pMatchMid, profile.matchEq[2]);
            setValue (pMatchHigh, profile.matchEq[3]);
            break;
        case MType::deesser:
            if (profile.valid) setValue (p (dsFreq), profile.deessHz);
            setValue (p (dsThr), -7.0f);
            setValue (p (dsRange), 10.0f);
            break;
        case MType::comp:
        {
            // A peak compressor just under the loud peaks, the others just under the typical level.
            const float peak = profile.valid ? profile.peakDb : -8.0f, level = profile.valid ? profile.levelDb : -20.0f;
            const bool isPeak = juce::roundToInt (getValue (p (cRole))) == compAiPeak;
            setValue (p (cThr), juce::jlimit (-40.0f, 0.0f, (isPeak ? peak : level) - 4.0f));
            break;
        }
        case MType::delay:
            setValue (p (dlSync), 1.0f);
            setValue (p (dlDivL), 6.0f);   // 1/8 dotted
            setValue (p (dlDivR), 8.0f);   // 1/4
            setValue (p (dlLink), 0.0f);
            setValue (p (dlMode), 2.0f);
            setValue (p (dlStyle), 1.0f);
            setValue (p (dlFeedback), bpm > 140.0 ? 25.0f : 32.0f);
            setValue (p (dlHp), 300.0f);
            setValue (p (dlLp), 5500.0f);
            setValue (p (dlDuck), 60.0f);
            break;
        case MType::reverb:
            setValue (p (rvPreDelay), (float) juce::jlimit (15.0, 90.0, 60000.0 / bpm / 16.0));   // a 1/64 note
            setValue (p (rvDecay), (float) juce::jlimit (0.8, 3.5, 60.0 / bpm * 2.5));
            setValue (p (rvLowCut), 300.0f);
            setValue (p (rvHighCut), 9000.0f);
            setValue (p (rvDuck), 55.0f);
            break;
        case MType::imager:
            // Solid mono centre, a little width in the mids, air spread wide.
            setValue (p (iStereoize), 30.0f);
            setValue (p (iMode), 0.0f);
            setValue (p (iLowWidth), 0.0f);
            setValue (p (iMidWidth), 100.0f);
            setValue (p (iHighWidth), 130.0f);
            setValue (p (iMonoBass), 150.0f);
            setValue (p (iPan), 0.0f);
            break;
        case MType::limiter:
            // A safe, transparent-sounding default: true-peak ceiling, auto release, gentle drive.
            setValue (pLimCeiling, -1.0f);
            setValue (pLimTruePeak, 1.0f);
            setValue (pLimStyle, 0.0f);
            setValue (pLimDrive, profile.valid ? juce::jlimit (0.0f, 4.0f, -6.0f - profile.peakDb) : 2.0f);
            setValue (pLimAutoRelease, 1.0f);
            setValue (pLimRelease, (float) juce::jlimit (30.0, 150.0, 60000.0 / bpm / 8.0));   // about a 1/32 note
            setValue (pLimLookahead, 1.5f);
            setValue (pLimLink, 100.0f);
            break;
        default:
            break;
    }
}

void VocalSlayerProcessor::runAssistant (int presetIndex, float intensity, float effects, float width)
{
    const auto& presets = factoryPresets();
    if (presetIndex < 0 || presetIndex >= (int) presets.size()) return;
    undoManager.beginNewTransaction ("Assistant");
    suppressRefit = true;   // the fit below uses the intensity
    applyPreset ({ presets[(size_t) presetIndex].name, presets[(size_t) presetIndex].category, true, presetIndex, {} });
    suppressRefit = false;
    const bool fitted = hasAiTake();

    // Intensity scales how far the style goes: macro deviations (or, with a take, the AI's style target)
    // and the character effects.
    const float k = juce::jlimit (0.0f, 2.0f, intensity / 50.0f);
    if (! fitted)
        for (int p : { (int) pMClean, (int) pMDeess, (int) pMCompress, (int) pMBody, (int) pMPresence, (int) pMAir })
            setValue (p, juce::jlimit (0.0f, 100.0f, 50.0f + (getValue (p) - 50.0f) * k));
    for (int p : { (int) pGrit, (int) pHarmony, (int) pFan, (int) pStutter })
        setValue (p, juce::jlimit (0.0f, 100.0f, getValue (p) * k));

    // Effects: delay, reverb, reverse swell and modulation.
    const float fx = juce::jlimit (0.0f, 2.0f, effects / 50.0f);
    for (int p : { (int) pEcho, (int) pSpace, (int) pReverse, (int) pMod })
        setValue (p, juce::jlimit (0.0f, 100.0f, getValue (p) * fx));

    // Width: doubles, stereoize and harmony spread.
    const float w = juce::jlimit (0.0f, 1.0f, width / 100.0f);
    setValue (pDouble, juce::jlimit (0.0f, 100.0f, getValue (pDouble) * (0.4f + 1.2f * w)));
    setValue (pStereoize, juce::jlimit (0.0f, 100.0f, (w - 0.35f) * 110.0f));
    setValue (pHarmonySpread, 40.0f + 60.0f * w);
    setValue (pImgHighWidth, 100.0f + 60.0f * std::max (0.0f, w - 0.5f));

    for (const auto& m : getChain())
        if ((m.type == MType::delay || m.type == MType::reverb) && ! isLocked (m)) autoModule (m);
    if (fitted)
    {
        startAiJob (k, "AI Assistant: fitting " + presets[(size_t) presetIndex].name + " to your voice...");
        return;
    }
    for (const auto& m : getChain())
        if (m.type != MType::delay && m.type != MType::reverb && hasAuto (m) && ! isLocked (m)) autoModule (m);
    setStatus ("AI Assistant: " + presets[(size_t) presetIndex].name + " - intensity " + juce::String (juce::roundToInt (intensity))
               + "%, effects " + juce::String (juce::roundToInt (effects)) + "%, width " + juce::String (juce::roundToInt (width)) + "%"
               + (profile.valid ? ", tuned to your voice." : ". Run ANALYZE VOICE to fit it to your voice too."));
}

void VocalSlayerProcessor::copyHarmonyStyleToCustom()
{
    const int style = juce::roundToInt (getValue (pHarmonyType));
    if (style == 0) return;
    undoManager.beginNewTransaction ("Edit harmony");
    for (int i = 0; i < 4; ++i)
    {
        const auto d = harmonyStyleVoice (style, i);
        const int b = pHv1On + i * 8;
        setValue (b, d.on ? 1.0f : 0.0f);
        setValue (b + 1, (float) d.interval);
        setValue (b + 2, d.levelDb);
        setValue (b + 3, d.pan * 100.0f);
        setValue (b + 4, d.formant);
        setValue (b + 5, d.detune);
        setValue (b + 6, d.delayMs);
        setValue (b + 7, (float) d.character);
    }
    setValue (pHarmonyType, 0.0f);
    setStatus ("Harmony style copied to the four voices: edit them freely (style is now Custom).");
}

static juce::File settingsFile()
{
    return userPresetFolder().getParentDirectory().getChildFile ("settings.txt");
}

bool VocalSlayerProcessor::isOnboarded()
{
    return settingsFile().loadFileAsString().contains ("onboarded=1");
}

void VocalSlayerProcessor::setOnboarded()
{
    settingsFile().getParentDirectory().createDirectory();
    settingsFile().replaceWithText ("onboarded=1\n");
}

bool VocalSlayerProcessor::matchReference (const juce::File& file, juce::String& message)
{
    std::array<float, gs::learnBands> ref {};
    if (! analyseReference (file, ref, message)) return false;
    if (! profile.valid)
    {
        message = "Run ANALYZE VOICE first, so there is a voice to match.";
        return false;
    }
    // A song file is a full mix; an a cappella / vocal stem can be matched more strongly.
    const bool fullMix = ! file.getFileName().containsIgnoreCase ("acapella") && ! file.getFileName().containsIgnoreCase ("a cappella")
                      && ! file.getFileName().containsIgnoreCase ("vocal");
    if (hasAiTake())
    {
        juce::StringArray bands;
        for (float v : ref) bands.add (juce::String (v, 2));
        apvts.state.setProperty ("referenceSpectrum", bands.joinIntoString (","), nullptr);
        apvts.state.setProperty ("referenceIsMix", fullMix, nullptr);
        apvts.state.setProperty ("referenceName", file.getFileNameWithoutExtension(), nullptr);
        message = "Fitting your voice to " + file.getFileName() + (fullMix ? " (full song: tonal balance)" : " (vocal stem)") + "...";
        startAiJob (1.0f, message);
        return true;
    }
    const auto eq = matchToReference (profile.spectrumDb, ref, currentRate, fullMix);
    undoManager.beginNewTransaction ("Reference match");
    setValue (pMatchLow, eq[0]);
    setValue (pMatchLowMid, eq[1]);
    setValue (pMatchMid, eq[2]);
    setValue (pMatchHigh, eq[3]);
    apvts.state.setProperty ("referenceName", file.getFileNameWithoutExtension(), nullptr);
    message = "Matched to " + file.getFileName() + (fullMix ? " (full song: tonal balance only)" : " (vocal stem)") + ": "
            + juce::String (eq[0], 1) + " / " + juce::String (eq[1], 1) + " / " + juce::String (eq[2], 1) + " / " + juce::String (eq[3], 1) + " dB";
    setStatus (message);
    return true;
}

void VocalSlayerProcessor::matchLoudness()
{
    const float integrated = engine.getLoudness().integrated.load();
    if (integrated <= -69.0f) { setStatus ("Play the song first so the loudness can be measured."); return; }
    const float change = getValue (pLufsTarget) - integrated;
    // A limiter at the end of the chain: louder through its drive, so its ceiling still holds.
    const auto c = getChain();
    if (change > 0.0f && c.size > 0 && c[c.size - 1].type == MType::limiter && getValue (pOnOutput) > 0.5f)
    {
        const float drive = getValue (pLimDrive), newDrive = juce::jlimit (0.0f, 18.0f, drive + change);
        setValue (pLimDrive, newDrive);
        setValue (pOutput, juce::jlimit (-24.0f, 12.0f, getValue (pOutput) + change - (newDrive - drive)));
    }
    else
        setValue (pOutput, juce::jlimit (-24.0f, 12.0f, getValue (pOutput) + change));
    engine.getLoudness().resetRequested.store (true);
    setStatus ("Output adjusted by " + juce::String (change, 1) + " dB towards " + juce::String (getValue (pLufsTarget), 0) + " LUFS.");
}

void VocalSlayerProcessor::startLearnNoise()
{
    ensureModule (MType::denoise);   // the noise print is learned by the Denoise module
    engine.getSpectral().startLearning (1.5);
    learnNoiseRunning = true;
    setStatus ("Learning the noise: play 2 seconds of room noise only (no singing)...");
}

void VocalSlayerProcessor::storeProfile (const VoiceProfile& p)
{
    profile = p;
    juce::ValueTree node ("VoiceProfile");
    auto set = [&node] (const char* k, float v) { node.setProperty (k, v, nullptr); };
    set ("hpf", p.hpfHz); set ("gate", p.gateDb); set ("denoise", p.denoise); set ("deplosive", p.deplosive); set ("ride", p.ride);
    set ("mud", p.mudHz); set ("deess", p.deessHz); set ("level", p.levelDb); set ("peak", p.peakDb);
    set ("key", (float) p.key); set ("minor", p.minor ? 1.0f : 0.0f);
    for (int i = 0; i < 4; ++i) node.setProperty ("match" + juce::String (i), p.matchEq[(size_t) i], nullptr);
    juce::StringArray spec;
    for (float v : p.spectrumDb) spec.add (juce::String (v, 2));
    node.setProperty ("spectrum", spec.joinIntoString (","), nullptr);
    for (size_t i = 0; i < 3; ++i)
    {
        const auto& r = p.resonances[i];
        resonanceData[i * 3].store (r.freq);
        resonanceData[i * 3 + 1].store (r.thresholdDb);
        resonanceData[i * 3 + 2].store (r.excessDb);
        node.setProperty ("res" + juce::String ((int) i) + "f", r.freq, nullptr);
        node.setProperty ("res" + juce::String ((int) i) + "t", r.thresholdDb, nullptr);
        node.setProperty ("res" + juce::String ((int) i) + "e", r.excessDb, nullptr);
    }
    apvts.state.removeChild (apvts.state.getChildWithName ("VoiceProfile"), nullptr);
    apvts.state.appendChild (node, nullptr);
    apvts.state.setProperty ("profile", p.summary, nullptr);
}

void VocalSlayerProcessor::readProfileFromState()
{
    const auto node = apvts.state.getChildWithName ("VoiceProfile");
    profile = VoiceProfile();
    if (! node.isValid()) { for (auto& r : resonanceData) r.store (0.0f); return; }
    auto get = [&node] (const char* k, float def) { return (float) node.getProperty (k, def); };
    profile.valid = true;
    profile.hpfHz = get ("hpf", 90); profile.gateDb = get ("gate", -80); profile.denoise = get ("denoise", 0);
    profile.deplosive = get ("deplosive", 40); profile.ride = get ("ride", 40); profile.mudHz = get ("mud", 250);
    profile.deessHz = get ("deess", 6500); profile.levelDb = get ("level", -20); profile.peakDb = get ("peak", -8);
    profile.key = juce::roundToInt (get ("key", -1)); profile.minor = get ("minor", 0) > 0.5f;
    for (int i = 0; i < 4; ++i) profile.matchEq[(size_t) i] = (float) node.getProperty ("match" + juce::String (i), 0.0f);
    const auto spec = juce::StringArray::fromTokens (node.getProperty ("spectrum").toString(), ",", "");
    for (int i = 0; i < juce::jmin (spec.size(), gs::learnBands); ++i) profile.spectrumDb[(size_t) i] = spec[i].getFloatValue();
    profile.summary = apvts.state.getProperty ("profile").toString();
    for (size_t i = 0; i < 3; ++i)
    {
        resonanceData[i * 3].store ((float) node.getProperty ("res" + juce::String ((int) i) + "f", 0.0f));
        resonanceData[i * 3 + 1].store ((float) node.getProperty ("res" + juce::String ((int) i) + "t", 0.0f));
        resonanceData[i * 3 + 2].store ((float) node.getProperty ("res" + juce::String ((int) i) + "e", 0.0f));
        profile.resonances[i] = { resonanceData[i * 3].load(), resonanceData[i * 3 + 1].load(), resonanceData[i * 3 + 2].load() };
    }
}

// --- Presets, favourites, locks, A/B ---------------------------------------------

void VocalSlayerProcessor::setCurrentProgram (int index)
{
    const auto& presets = factoryPresets();
    if (index < 0 || index >= (int) presets.size()) return;
    applyPreset ({ presets[(size_t) index].name, presets[(size_t) index].category, true, index, {} });
}

const juce::String VocalSlayerProcessor::getProgramName (int index)
{
    const auto& presets = factoryPresets();
    return index >= 0 && index < (int) presets.size() ? presets[(size_t) index].name : juce::String();
}

std::vector<VocalSlayerProcessor::PresetEntry> VocalSlayerProcessor::getPresetList() const
{
    std::vector<PresetEntry> list;
    const auto& factory = factoryPresets();
    for (size_t i = 0; i < factory.size(); ++i)
        list.push_back ({ factory[i].name, factory[i].category, true, (int) i, {} });
    for (const auto& f : listUserPresets())
        list.push_back ({ f.getFileNameWithoutExtension(), "User", false, -1, f });
    return list;
}

std::vector<int> VocalSlayerProcessor::lockedIds() const
{
    std::vector<int> list;
    for (const auto& t : juce::StringArray::fromTokens (apvts.state.getProperty ("locks").toString(), "[]", ""))
        if (t.isNotEmpty() && moduleOfId (t.getIntValue()).valid()) list.push_back (t.getIntValue());
    return list;
}

bool VocalSlayerProcessor::isLocked (ModuleRef m) const
{
    return apvts.state.getProperty ("locks").toString().contains ("[" + juce::String (m.id()) + "]");
}

void VocalSlayerProcessor::setLocked (ModuleRef m, bool locked)
{
    auto locks = apvts.state.getProperty ("locks").toString().replace ("[" + juce::String (m.id()) + "]", "");
    if (locked) locks += "[" + juce::String (m.id()) + "]";
    apvts.state.setProperty ("locks", locks, nullptr);
}

void VocalSlayerProcessor::applyPreset (const PresetEntry& entry)
{
    undoManager.beginNewTransaction ("Preset " + entry.name);
    ParamValues presetValues;
    Chain presetChain;
    if (entry.factory)
    {
        const auto& preset = factoryPresets()[(size_t) entry.index];
        presetValues = preset.values;
        presetChain = preset.chain;
        currentProgram = entry.index;
    }
    else
    {
        UserPreset up;
        if (! readUserPreset (entry.file, up)) { setStatus ("Could not read preset " + entry.file.getFileName()); return; }
        presetValues = up.values;
        presetChain = up.chain;
    }
    const auto locked = lockedIds();
    vs::applyPresetValues (apvts, presetValues, locked);
    const auto merged = mergePresetChain (presetChain, getChain(), locked);
    for (int k = 0; k < numChainSlots; ++k) setValue (pChain1 + k, (float) (k < merged.size ? merged[k].id() : 0));
    apvts.state.setProperty ("chainManual", false, nullptr);
    apvts.state.setProperty ("chainName", entry.name, nullptr);
    apvts.state.setProperty ("chainIds", chainName (merged), nullptr);
    apvts.state.setProperty ("presetName", entry.name, nullptr);
    setStatus ("Preset: " + entry.name + (locked.empty() ? "" : " (locked modules kept)"));
    if (hasAiTake() && ! suppressRefit) startAiJob (1.0f, "Preset " + entry.name + ": fitting it to your voice...");
}

bool VocalSlayerProcessor::saveUserPreset (const juce::String& name, juce::String& error)
{
    if (! vs::saveUserPreset (apvts, name, error)) return false;
    apvts.state.setProperty ("presetName", name.trim(), nullptr);
    setStatus ("Preset saved: " + name.trim());
    return true;
}

void VocalSlayerProcessor::loadFavourites()
{
    favourites = juce::StringArray::fromLines (userPresetFolder().getParentDirectory().getChildFile ("favourites.txt").loadFileAsString());
    favourites.removeEmptyStrings();
}

void VocalSlayerProcessor::saveFavourites() const
{
    const auto file = userPresetFolder().getParentDirectory().getChildFile ("favourites.txt");
    file.getParentDirectory().createDirectory();
    file.replaceWithText (favourites.joinIntoString ("\n"));
}

void VocalSlayerProcessor::toggleFavourite (const juce::String& name)
{
    if (favourites.contains (name)) favourites.removeString (name);
    else favourites.add (name);
    saveFavourites();
}

void VocalSlayerProcessor::selectAB (int slot)
{
    if (slot == abSlot || slot < 0 || slot > 1) return;
    juce::ValueTree snapshot ("AB");
    for (size_t i = 0; i < raw.size(); ++i)
        if (i != pBypass && i != pTracking && i != pListenModule)
            snapshot.setProperty (paramTable()[i].id, raw[i]->load(), nullptr);
    abState[(size_t) abSlot] = snapshot;

    const auto& target = abState[(size_t) slot];
    if (target.isValid())
    {
        undoManager.beginNewTransaction ("A/B");
        for (size_t i = 0; i < raw.size(); ++i)
            if (target.hasProperty (paramTable()[i].id) && (float) target.getProperty (paramTable()[i].id) != raw[i]->load())
                setValue ((int) i, (float) target.getProperty (paramTable()[i].id));
    }
    abSlot = slot;
    setStatus (juce::String ("Comparing: ") + (slot == 0 ? "A" : "B"));
}

void VocalSlayerProcessor::copyAToB()
{
    juce::ValueTree snapshot ("AB");
    for (size_t i = 0; i < raw.size(); ++i)
        if (i != pBypass && i != pTracking && i != pListenModule)
            snapshot.setProperty (paramTable()[i].id, raw[i]->load(), nullptr);
    abState[(size_t) (1 - abSlot)] = snapshot;
    setStatus (juce::String ("Copied ") + (abSlot == 0 ? "A to B." : "B to A."));
}

// --- State -------------------------------------------------------------------

void VocalSlayerProcessor::setStatus (const juce::String& text)
{
    status = text;
    ++statusVersion;
}

void VocalSlayerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (engine.getSpectral().hasProfile() && ! engine.getSpectral().isLearning())
    {
        const auto p = engine.getSpectral().getProfile();
        juce::MemoryBlock mb (p.data(), p.size() * sizeof (float));
        apvts.state.setProperty ("noisePrint", mb.toBase64Encoding(), nullptr);
        apvts.state.setProperty ("noisePrintRate", currentRate, nullptr);
    }
    if (aiTake != nullptr && aiTakeEncoded.isEmpty())
    {
        // 24-bit FLAC keeps the take lossless at about half the size.
        juce::MemoryBlock block;
        juce::FlacAudioFormat flac;
        const int channels = aiTake->beat.size() == aiTake->voice.size() ? 2 : 1;
        if (auto* writer = flac.createWriterFor (new juce::MemoryOutputStream (block, false), aiTake->sampleRate,
                                                 (unsigned int) channels, 24, {}, 0))
        {
            std::unique_ptr<juce::AudioFormatWriter> w (writer);   // deleting it flushes the stream into `block`
            const float* data[2] = { aiTake->voice.data(), channels == 2 ? aiTake->beat.data() : nullptr };
            w->writeFromFloatArrays (data, channels, (int) aiTake->voice.size());
        }
        aiTakeEncoded = block.toBase64Encoding();
    }
    apvts.state.setProperty ("aiTake", aiTakeEncoded, nullptr);
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void VocalSlayerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            migrateLegacyState (*xml);
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            readProfileFromState();
            restoreAiTake();
            const auto print = apvts.state.getProperty ("noisePrint").toString();
            if (print.isNotEmpty() && (double) apvts.state.getProperty ("noisePrintRate", 0.0) == currentRate)
            {
                juce::MemoryBlock mb;
                mb.fromBase64Encoding (print);
                std::vector<float> p (mb.getSize() / sizeof (float));
                std::memcpy (p.data(), mb.getData(), p.size() * sizeof (float));
                engine.setNoiseProfile (p);
            }
            undoManager.clearUndoHistory();
        }
}

// --- AI fit -----------------------------------------------------------------------------------------

// --- The chain ------------------------------------------------------------------------------------------

void VocalSlayerProcessor::setChain (const Chain& c, bool byHand, const juce::String& what)
{
    undoManager.beginNewTransaction (what);
    for (int k = 0; k < numChainSlots; ++k)
    {
        const int id = k < c.size ? c[k].id() : 0;
        if (juce::roundToInt (getValue (pChain1 + k)) != id) setValue (pChain1 + k, (float) id);
    }
    if (byHand) apvts.state.setProperty ("chainManual", true, nullptr);
}

void VocalSlayerProcessor::resetModule (ModuleRef m)
{
    const auto& table = paramTable();
    for (int i : paramsOf (m))
        if (i != pKey && i != pScale && i != pTuneRef && ! (i >= pNote0 && i <= pNote11) && ! (i >= pMatchLow && i <= pMatchHigh))
            setValue (i, table[(size_t) i].def);   // the song's key and the singer's tone match stay
    for (const auto& [id, value] : moduleStartValues (m))
        if (auto* param = apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) value));
            param->endChangeGesture();
        }
    setValue (mixParamOf (m), 100.0f);
}

bool VocalSlayerProcessor::canAdd (MType t) const
{
    const auto c = getChain();
    return c.size < numChainSlots && c.countOf (t) < maxInstancesOf (t);
}

ModuleRef VocalSlayerProcessor::addModule (MType t, int index)
{
    auto c = getChain();
    if (c.size >= numChainSlots) { setStatus ("The chain is full (" + juce::String (numChainSlots) + " modules)."); return {}; }
    ModuleRef m;
    for (int inst = 0; inst < maxInstancesOf (t) && ! m.valid(); ++inst)
        if (! c.contains ({ t, inst })) m = { t, inst };
    if (! m.valid())
    {
        setStatus (juce::String ("All ") + juce::String (maxInstancesOf (t)) + " " + typeInfo (t).name + " modules are in the chain already.");
        return {};
    }
    undoManager.beginNewTransaction (juce::String ("Add ") + typeInfo (t).name);
    resetModule (m);
    apvts.state.removeProperty ("name" + juce::String (m.id()), nullptr);
    c.insert (index < 0 ? smartInsertIndex (c, t) : index, m);
    for (int k = 0; k < numChainSlots; ++k) setValue (pChain1 + k, (float) (k < c.size ? c[k].id() : 0));
    apvts.state.setProperty ("chainManual", true, nullptr);
    if (t == MType::denoise && engine.getSpectral().hasProfile()) setValue (pDenoiseMode, 1.0f);
    setStatus (getModuleName (m) + " added. Drag it to move it; right-click for more.");
    return m;
}

void VocalSlayerProcessor::removeModule (ModuleRef m)
{
    auto c = getChain();
    if (! c.contains (m)) return;
    const auto name = getModuleName (m);
    c.remove (m);
    setChain (c, true, "Remove " + name);
    if (juce::roundToInt (getValue (pListenModule)) == m.id()) setValue (pListenModule, 0.0f);
    setStatus (name + " removed from the chain.");
}

void VocalSlayerProcessor::moveModule (ModuleRef m, int index)
{
    auto c = getChain();
    if (! c.contains (m) || c.indexOf (m) == index) return;
    c.move (m, index);
    setChain (c, true, "Move " + getModuleName (m));
}

ModuleRef VocalSlayerProcessor::duplicateModule (ModuleRef source)
{
    auto c = getChain();
    if (! c.contains (source) || ! canAdd (source.type)) return {};
    ModuleRef m;
    for (int inst = 0; inst < maxInstancesOf (source.type) && ! m.valid(); ++inst)
        if (! c.contains ({ source.type, inst })) m = { source.type, inst };
    if (! m.valid()) return {};
    undoManager.beginNewTransaction ("Duplicate " + getModuleName (source));
    const auto& from = paramsOf (source);
    const auto& to = paramsOf (m);
    for (size_t k = 0; k < from.size() && k < to.size(); ++k)
        if (paramTable()[(size_t) from[k]].type == source.type) setValue (to[k], getValue (from[k]));
    if (const int role = roleParamOf (m); role >= 0 && source.type != MType::deesser)
        setValue (role, 0.0f);   // the copy is yours
    c.insert (c.indexOf (source) + 1, m);
    for (int k = 0; k < numChainSlots; ++k) setValue (pChain1 + k, (float) (k < c.size ? c[k].id() : 0));
    apvts.state.setProperty ("chainManual", true, nullptr);
    return m;
}

void VocalSlayerProcessor::ensureModule (MType t)
{
    const auto c = getChain();
    for (const auto& m : c) if (m.type == t) return;
    const ModuleRef first { t, 0 };
    auto next = c;
    next.insert (smartInsertIndex (c, t), first);
    undoManager.beginNewTransaction (juce::String ("Add ") + typeInfo (t).name);
    if (getValue (onParamOf (first)) < 0.5f) setValue (onParamOf (first), 1.0f);
    setValue (mixParamOf (first), 100.0f);
    for (int k = 0; k < numChainSlots; ++k) setValue (pChain1 + k, (float) (k < next.size ? next[k].id() : 0));
}

juce::String VocalSlayerProcessor::getModuleName (ModuleRef m) const
{
    const auto custom = getCustomName (m);
    return custom.isNotEmpty() ? custom : moduleName (m, getChain());
}

void VocalSlayerProcessor::renameModule (ModuleRef m, const juce::String& name)
{
    const auto clean = name.trim().substring (0, 24);
    if (clean.isEmpty()) apvts.state.removeProperty ("name" + juce::String (m.id()), &undoManager);
    else apvts.state.setProperty ("name" + juce::String (m.id()), clean.toUpperCase(), &undoManager);
}

std::vector<VocalSlayerProcessor::ChainEntry> VocalSlayerProcessor::getChainList() const
{
    std::vector<ChainEntry> list;
    const auto& factory = factoryChains();
    for (size_t i = 0; i < factory.size(); ++i) list.push_back ({ factory[i].name, factory[i].description, true, (int) i, {} });
    for (const auto& f : listUserChains())
    {
        ChainTemplate c;
        if (readUserChain (f, c)) list.push_back ({ c.name, "your chain", false, -1, f });
    }
    return list;
}

void VocalSlayerProcessor::applyChain (const ChainEntry& entry)
{
    ChainTemplate chain;
    if (entry.factory) chain = factoryChains()[(size_t) juce::jlimit (0, (int) factoryChains().size() - 1, entry.index)];
    else if (! readUserChain (entry.file, chain)) { setStatus ("Could not read the chain " + entry.file.getFileName()); return; }
    undoManager.beginNewTransaction ("Chain " + chain.name);
    const auto before = getChain();
    for (const auto& m : chain.chain)   // modules that were not in the chain start fresh
        if (! before.contains (m)) resetModule (m);
    for (const auto& [id, value] : chain.values)
        if (auto* param = apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) value));
            param->endChangeGesture();
        }
    for (int k = 0; k < numChainSlots; ++k) setValue (pChain1 + k, (float) (k < chain.chain.size ? chain.chain[k].id() : 0));
    const bool standard = entry.factory && entry.index == 0;   // with Standard the AI builds the chain further
    apvts.state.setProperty ("chainManual", ! standard, nullptr);
    apvts.state.setProperty ("chainName", chain.name, nullptr);
    apvts.state.setProperty ("chainIds", chainName (chain.chain), nullptr);
    if (hasAiTake() && chain.chain.size > 0) startAiJob (1.0f, "Chain " + chain.name + ": fitting it to your voice...");
    else setStatus ("Chain: " + chain.name + (chain.chain.size == 0 ? "  - add your first module with + ADD MODULE." : ""));
}

juce::String VocalSlayerProcessor::getChainName() const
{
    const auto name = apvts.state.getProperty ("chainName").toString();
    if (name.isNotEmpty() && apvts.state.getProperty ("chainIds").toString() == chainName (getChain())) return name;
    if (name.isEmpty() && getChain() == standardChain()) return "Standard";
    return getChain().size == 0 ? juce::String ("Empty") : isChainManual() ? juce::String ("Custom") : juce::String ("AI built");
}

bool VocalSlayerProcessor::saveChain (const juce::String& name, juce::String& error)
{
    if (! saveUserChain (apvts, name, error)) return false;
    apvts.state.setProperty ("chainName", name.trim(), nullptr);
    apvts.state.setProperty ("chainIds", chainName (getChain()), nullptr);
    setStatus ("Chain saved: " + name.trim());
    return true;
}

void VocalSlayerProcessor::letAiChooseOrder()
{
    apvts.state.setProperty ("chainManual", false, nullptr);
    if (hasAiTake()) startAiJob (1.0f, "AI: building the chain for your voice...");
    else setStatus ("The AI builds the chain (repair modules, order) the next time it analyses your voice.");
}

void VocalSlayerProcessor::refitAi (float intensity)
{
    if (hasAiTake()) startAiJob (intensity, "AI: fitting the chain to your voice again...");
}

void VocalSlayerProcessor::startAiJob (float intensity, const juce::String& why)
{
    if (aiTake == nullptr) return;
    aiJob.reset();   // a newer request replaces a running one
    ai::Request r;
    for (size_t i = 0; i < raw.size(); ++i) r.current[i] = raw[i]->load();
    r.locked = lockedIds();
    r.presetName = getPresetName();
    for (const auto& e : getPresetList())
        if (e.name == r.presetName) { r.presetCategory = e.category; break; }
    r.bpm = juce::jlimit (40.0, 240.0, lastBpm.load());
    r.intensity = intensity;
    r.orderManual = isChainManual();
    if (engine.getSpectral().hasProfile() && ! engine.getSpectral().isLearning()) r.noisePrint = engine.getSpectral().getProfile();
    const auto refValues = juce::StringArray::fromTokens (apvts.state.getProperty ("referenceSpectrum").toString(), ",", "");
    if (refValues.size() == gs::learnBands)
    {
        r.hasReference = true;
        r.referenceIsMix = (bool) apvts.state.getProperty ("referenceIsMix", true);
        for (int i = 0; i < gs::learnBands; ++i) r.reference[(size_t) i] = refValues[i].getFloatValue();
    }
    aiJob = std::make_unique<AiJob> (aiTake, aiFeatures, std::move (r));
    setStatus (why);
}

void VocalSlayerProcessor::applyAiResult (const ai::Result& r)
{
    if (! r.valid)
    {
        setStatus (r.problem.isNotEmpty() ? r.problem : juce::String ("The AI could not use this take."));
        return;
    }
    undoManager.beginNewTransaction ("AI fit");
    for (const auto& [param, value] : r.values)
        if (std::abs (getValue (param) - value) > 1.0e-6f) setValue (param, value);
    if (! r.noisePrint.empty())
    {
        engine.setNoiseProfile (r.noisePrint);
        juce::MemoryBlock mb (r.noisePrint.data(), r.noisePrint.size() * sizeof (float));
        apvts.state.setProperty ("noisePrint", mb.toBase64Encoding(), nullptr);
        apvts.state.setProperty ("noisePrintRate", aiTake != nullptr ? aiTake->sampleRate : currentRate, nullptr);
    }
    storeProfile (r.profile);

    // The report, for the editor (and saved with the project).
    juce::ValueTree report ("AiReport");
    report.setProperty ("style", r.styleName, nullptr);
    report.setProperty ("tone", r.scores.tone, nullptr);
    report.setProperty ("sibilance", r.scores.sibilance, nullptr);
    report.setProperty ("dynamics", r.scores.dynamics, nullptr);
    report.setProperty ("recording", r.scores.recording, nullptr);
    report.setProperty ("confidence", r.confidence, nullptr);
    report.setProperty ("suggestion", r.suggestion.presetName, nullptr);
    report.setProperty ("suggestionReason", r.suggestion.reason, nullptr);
    report.setProperty ("seconds", r.seconds, nullptr);
    report.setProperty ("version", (int) apvts.state.getProperty ("aiReportVersion", 0) + 1, nullptr);
    for (const auto& line : r.report)
    {
        juce::ValueTree l ("Line");
        l.setProperty ("found", line.found, nullptr);
        l.setProperty ("action", line.action, nullptr);
        l.setProperty ("kind", (int) line.kind, nullptr);
        report.appendChild (l, nullptr);
    }
    apvts.state.setProperty ("aiReportVersion", report.getProperty ("version"), nullptr);
    apvts.state.removeChild (apvts.state.getChildWithName ("AiReport"), nullptr);
    apvts.state.appendChild (report, nullptr);
    setStatus ("AI: " + r.styleName + " fitted to your voice. Tone " + juce::String (juce::roundToInt (r.scores.tone)) + "%, S sounds "
               + juce::String (juce::roundToInt (r.scores.sibilance)) + "%, dynamics " + juce::String (juce::roundToInt (r.scores.dynamics))
               + "%. Open AI REPORT for the details.");
}

void VocalSlayerProcessor::restoreAiTake()
{
    aiJob.reset();
    aiTake = nullptr;
    aiFeatures = nullptr;
    aiTakeEncoded = apvts.state.getProperty ("aiTake").toString();
    if (aiTakeEncoded.isEmpty()) return;
    juce::MemoryBlock mb;
    if (! mb.fromBase64Encoding (aiTakeEncoded)) { aiTakeEncoded.clear(); return; }
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (mb, true), true));
    if (reader == nullptr || reader->lengthInSamples <= 0) { aiTakeEncoded.clear(); return; }
    auto take = std::make_shared<ai::Recording>();
    take->sampleRate = reader->sampleRate;
    const int n = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, n);
    reader->read (&buffer, 0, n, 0, true, true);
    take->voice.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + n);
    if (buffer.getNumChannels() > 1) take->beat.assign (buffer.getReadPointer (1), buffer.getReadPointer (1) + n);
    aiTake = take;
}

// Projects from VocalSlayer 3.x: renamed ids are mapped and the chain is rebuilt from the old signal path.
void VocalSlayerProcessor::migrateLegacyState (juce::XmlElement& xml)
{
    ParamValues values;
    for (auto* e : xml.getChildWithTagNameIterator ("PARAM"))
        values.push_back ({ e->getStringAttribute ("id"), e->getDoubleAttribute ("value") });
    Chain chain;
    if (! migrateLegacyValues (values, chain)) return;
    for (int i = xml.getNumChildElements(); --i >= 0;)
        if (auto* e = xml.getChildElement (i); e->hasTagName ("PARAM")) xml.removeChildElement (e, true);
    for (const auto& [id, value] : values)
    {
        auto* e = xml.createNewChildElement ("PARAM");
        e->setAttribute ("id", id);
        e->setAttribute ("value", value);
    }
    for (int k = 0; k < numChainSlots; ++k)
    {
        auto* e = xml.createNewChildElement ("PARAM");
        e->setAttribute ("id", "chain" + juce::String (k + 1));
        e->setAttribute ("value", k < chain.size ? chain[k].id() : 0);
    }
    xml.setAttribute ("locks", "");   // the old module locks do not map to modules
}

juce::AudioProcessorEditor* VocalSlayerProcessor::createEditor()
{
    return new VocalSlayerEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalSlayerProcessor();
}
