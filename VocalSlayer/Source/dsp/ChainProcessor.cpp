#include "dsp/ChainProcessor.h"

namespace vs
{
using namespace units;

namespace
{
// Built-in harmony styles (index = HarmonyType; 0 = Custom uses the voice parameters).
const HarmonyVoiceDef harmonyStyles[12][4] = {
    { },
    { { true, 12, 0, 0, 0, 0, 0, 0 } },                                                                   // Octave Down
    { { true, 2, 0, -0.3f, 0, 6, 0, 0 } },                                                                // 3rd Up
    { { true, 4, 0, 0.3f, 0, -6, 0, 0 } },                                                                // 5th Up
    { { true, 2, -1, -0.5f, 0, 6, 0, 0 }, { true, 4, -1, 0.5f, 0, -6, 0, 0 } },                           // 3rd + 5th
    { { true, 6, -3, 0, 0, 0, 0, 0 } },                                                                   // Octave Up
    { { true, 8, 0, 0, 0, 0, 0, 0 } },                                                                    // 3rd Down
    { { true, 12, -1, -0.4f, 0, 0, 0, 0 }, { true, 4, -2, 0.4f, 0, -5, 0, 0 } },                          // Oct Down + 5th
    { { true, 0, -3, -0.85f, 0, 9, 18, 0 }, { true, 0, -3, 0.85f, 0, -9, 26, 0 } },                       // Doubles
    { { true, 6, -6, -0.4f, 0, 0, 0, 0 }, { true, 12, -3, 0.4f, 0, 0, 0, 0 } },                           // Octaves
    { { true, 2, -2, -0.45f, 0, 7, 12, 1 }, { true, 4, -2, 0.45f, 0, -7, 20, 1 },                         // Choir
      { true, 6, -8, -0.75f, 0, 5, 28, 2 }, { true, 0, -5, 0.75f, 0, 12, 34, 1 } },
    { { true, 0, -4, -0.6f, 0, 5, 10, 3 }, { true, 0, -4, 0.6f, 0, -5, 16, 3 } },                         // Whisper
};
}

HarmonyVoiceDef harmonyStyleVoice (int style, int voice)
{
    return harmonyStyles[juce::jlimit (0, 11, style)][juce::jlimit (0, 3, voice)];
}

ModuleRef toneEqOf (const Chain& c, const Values& v)
{
    ModuleRef firstAi, first;
    for (const auto& m : c)
    {
        if (m.type != MType::eq) continue;
        const int role = idx (v, roleParamOf (m));
        if (role == eqAiTone || role == eqAiFull) return m;
        if (! firstAi.valid() && role != eqManual) firstAi = m;
        if (! first.valid()) first = m;
    }
    return firstAi.valid() ? firstAi : first;
}

bool listenRemoves (MType t)
{
    switch (t)
    {
        case MType::cleanEq: case MType::declick: case MType::denoise: case MType::gate: case MType::plosive:
        case MType::breath: case MType::comp: case MType::multiband: case MType::deesser: case MType::limiter:
            return true;
        default:
            return false;
    }
}

// --- Units ------------------------------------------------------------------------------------------------

void CleanEq::prepare (double sampleRate)
{
    fs = sampleRate;
    for (auto& s : side)
    {
        for (auto& b : s.hpf) b.reset();
        s.mud.prepare (fs);
        s.nasal.prepare (fs);
        s.boxy.reset();
        for (auto& t : s.tame) t.prepare (fs);
    }
    slope = -1;
    lastHpf = lastBoxyF = -1.0f;
    lastBoxyDb = 1.0e9f;
}

void CleanEq::configure (const Values& v, const Macros& m, const std::array<gs::Resonance, 3>& resonances)
{
    const int sl = idx (v, pHpfSlope);
    const bool hpfChanged = v[pHpf] != lastHpf || sl != slope;
    lastHpf = v[pHpf];
    slope = sl;
    const float cleanScale = std::clamp (m.clean * 2.0f, 0.0f, 2.0f);   // the CLEAN macro scales the cuts
    const float boxyDb = -v[pBoxyAmt] * cleanScale;
    const bool boxyChanged = v[pBoxyFreq] != lastBoxyF || boxyDb != lastBoxyDb;
    lastBoxyF = v[pBoxyFreq];
    lastBoxyDb = boxyDb;
    const double tame = pct (v, pTame) * std::min (cleanScale, 1.5f);
    for (auto& s : side)
    {
        if (hpfChanged)
        {
            const double f = v[pHpf];
            for (auto& b : s.hpf) b.setIdentity();
            if (sl == 0)      s.hpf[0].setHighPass (fs, f, 0.7071);
            else if (sl == 1) { s.hpf[0].setHighPass (fs, f, 1.0); s.hpf[1].setFirstOrderHighPass (fs, f); }
            else              { s.hpf[0].setHighPass (fs, f, 0.5412); s.hpf[1].setHighPass (fs, f, 1.3066); }
        }
        s.mud.setParams (v[pMudFreq], 1.2, -5.0, v[pMudAmt] * cleanScale);
        s.mud.updateCoefficients();
        if (boxyChanged) s.boxy.setPeak (fs, v[pBoxyFreq], 1.4, boxyDb);
        s.nasal.setParams (v[pNasalFreq], 2.0, -14.0, v[pNasalAmt] * cleanScale);
        s.nasal.updateCoefficients();
        for (size_t i = 0; i < s.tame.size(); ++i)
        {
            const auto& r = resonances[i];
            if (r.freq > 0.0f && tame > 0.001)
                s.tame[i].setParams (r.freq, v[pTameQ], r.thresholdDb, tame * std::min ((double) v[pTameDepth], r.excessDb + 6.0), tame);
            else
                s.tame[i].setParams (1000.0, 1.0, 0.0, 0.0);
            s.tame[i].updateCoefficients();
        }
    }
}

void Denoise::configure (const Values& v)
{
    SpectralCleaner::Settings sp;
    sp.denoise = pct (v, pDenoise);
    sp.denoiseSensDb = v[pDenoiseSens];
    sp.learned = idx (v, pDenoiseMode) == 1;
    sp.deroom = pct (v, pDeroom);
    sp.roomDecay = v[pDeroomTime];
    sp.smooth = pct (v, pSmooth);
    sp.smoothSens = pct (v, pSmoothSens);
    sp.smoothLow = v[pSmoothLow];
    sp.smoothHigh = v[pSmoothHigh];
    sp.smoothReleaseMs = v[pSmoothSpeed];
    sp.smoothAttackMs = v[pSmoothAttack];
    sp.smoothSharp = pct (v, pSmoothSharp);
    sp.smoothHard = idx (v, pSmoothMode) == 1;
    for (auto& s : sc) s.set (sp);
}

void Breath::prepare (double fs)
{
    control.prepare (fs);
    hf.setHighPass (fs, 4000.0, 0.7071);
    need = (int) std::ceil (0.030 * fs);   // analysis frame delay + 10 ms look-ahead, with margin
    for (auto& d : delay) d.allocate (need + 8);
    pow = hfPow = 0.0;
    extra = 0;
    lastGain = 1.0f;
}

void Tune::prepare (double sampleRate)
{
    fs = sampleRate;
    pitch.prepare (fs);
    for (auto& d : hvDelay) d.allocate ((int) (0.07 * fs));
    for (auto* arr : { &hvLp, &hvHp, &hvShelf, &hvNoise }) for (auto& b : *arr) b.reset();
    for (auto& c : lastChar) c = -1;
    hvEnv.fill (0.0);
    hpL.setHighPass (fs, 150.0, 0.7071);
    hpR.setHighPass (fs, 150.0, 0.7071);
    level.reset (fs, 0.05);
}

void Tune::configure (const Values& v)
{
    const float tuneAmt = pct (v, pTune);
    const double strength = std::min (1.0, tuneAmt * 2.0);
    const double autoSpeed = tuneAmt < 0.5f ? 150.0 - tuneAmt * 180.0 : 60.0 * (1.0 - (tuneAmt - 0.5) * 2.0);
    const double speedMs = on (v, pRetuneAuto) ? autoSpeed : v[pRetune];
    // With automatic retune, very hard tuning also flattens the vibrato (the classic hard-tune sound).
    double vib = pct (v, pVibrato);
    if (on (v, pRetuneAuto) && tuneAmt > 0.6f) vib *= 1.0 - (tuneAmt - 0.6) / 0.4;
    std::array<bool, 12> notes {};
    for (int i = 0; i < 12; ++i) notes[(size_t) i] = on (v, pNote0 + i);
    pitch.setCustomNotes (notes);
    pitch.setParams (idx (v, pKey), (Scale) idx (v, pScale), strength, speedMs);
    pitch.setStyle (pct (v, pHumanize), pct (v, pFlex), tuneAmt > 0.0f ? vib : 1.0);
    pitch.setShift (v[pPitch], v[pFormant], on (v, pRobot));
    pitch.setReference (v[pTuneRef]);
    pitch.setRobot (idx (v, pRobotNote) - 1, idx (v, pRobotOctave) - 2);
    level.setTargetValue (pct (v, pHarmony));

    // Harmony voices: a built-in style, or the four voice parameter sets (Custom).
    const int style = juce::jlimit (0, 11, idx (v, pHarmonyType));
    harmonyOn = v[pHarmony] > 0.05f;
    const float spread = pct (v, pHarmonySpread) / 0.7f, detuneScale = v[pHarmonyDetune] / 6.0f;
    for (int i = 0; i < 4; ++i)
    {
        HarmonyVoiceDef d = harmonyStyles[style][i];
        if (style == 0)
        {
            const int b = pHv1On + i * 8;
            d = { on (v, b), idx (v, b + 1), v[(size_t) b + 2], v[(size_t) b + 3] * 0.01f, v[(size_t) b + 4], v[(size_t) b + 5],
                  v[(size_t) b + 6], idx (v, b + 7) };
        }
        else
        {
            d.pan = std::clamp (d.pan * spread, -1.0f, 1.0f);
            d.detune *= detuneScale;
        }
        pitch.setVoice (i, harmonyOn && d.on, d.interval, d.detune, d.formant);
        auto& m = mix[(size_t) i];
        const float lin = (float) dbToGain (d.levelDb);
        m.on = harmonyOn && d.on;
        m.gainL = lin * std::sqrt (0.5f * (1.0f - d.pan));
        m.gainR = lin * std::sqrt (0.5f * (1.0f + d.pan));
        m.delay = d.delayMs * 0.001 * fs;
        if (d.character != lastChar[i])
        {
            lastChar[i] = d.character;
            hvLp[(size_t) i].setLowPass (fs, 3500.0, 0.7071);
            hvHp[(size_t) i].setHighPass (fs, d.character == 3 ? 1500.0 : 400.0, 0.7071);
            hvShelf[(size_t) i].setHighShelf (fs, std::min (7000.0, 0.4 * fs), 6.0);
            hvNoise[(size_t) i].setBandPass (fs, std::min (3000.0, 0.4 * fs), 0.7);
        }
        m.character = d.character;
    }
}

void Tune::process (float& l, float& r, bool stereoIn, bool tracking) noexcept
{
    const float x = stereoIn ? 0.5f * (l + r) : l;
    float harm[PitchCorrector::numHarmonies] {};
    const float lead = pitch.process (x, tracking, harm);

    // Harmony voices: delay, character, level and pan per voice.
    float hL = 0.0f, hR = 0.0f;
    for (size_t k = 0; k < 4; ++k)
    {
        auto& m = mix[k];
        hvDelay[k].push (harm[k]);
        if (! m.on) continue;
        float hv = m.delay > 1.0 ? hvDelay[k].read (1.0 + m.delay) : harm[k];
        switch (m.character)
        {
            case 1: hv = hvLp[k].process (hv) * 0.8f; break;                              // soft
            case 2: hv = hvShelf[k].process (hvHp[k].process (hv)); break;                // airy
            case 3:                                                                       // whisper: noise shaped by the voice
            {
                const double env = std::abs ((double) hv);
                hvEnv[k] = (env > hvEnv[k] ? 0.9 : 0.9995) * (hvEnv[k] - env) + env;
                noiseSeed = noiseSeed * 1664525u + 1013904223u;
                const float noise = (float) ((double) (noiseSeed >> 8) / 8388608.0 - 1.0);
                hv = hvNoise[k].process (noise) * (float) hvEnv[k] * 3.0f + 0.2f * hvHp[k].process (hv);
                break;
            }
            default: break;
        }
        hL += hv * m.gainL;
        hR += hv * m.gainR;
    }
    const float hl = level.getNextValue() * 0.8f;
    if (! harmonyOn && hl <= 0.0f) { l = r = lead; return; }
    l = lead + hpL.process (hL) * hl;
    r = lead + hpR.process (hR) * hl;
}

void Eq::prepare (double sampleRate)
{
    fs = sampleRate;
    for (auto& e : eq) e.prepare (fs);
    for (auto& side : match) for (auto& b : side) b.reset();
    for (auto& side : tone) for (auto& b : side) b.reset();
    lastMatch = { 99, 99, 99, 99 };
    lastTone = { 1.0e9, 1.0e9, 1.0e9 };
    freqs.fill (0.0f);
}

void Eq::configure (const Values& v, int inst, bool toneEq, double airDb, const Macros& m, const float* follow)
{
    isTone = toneEq;
    if (toneEq)
    {
        if (v[pMatchLow] != lastMatch[0] || v[pMatchLowMid] != lastMatch[1] || v[pMatchMid] != lastMatch[2] || v[pMatchHigh] != lastMatch[3])
        {
            lastMatch = { v[pMatchLow], v[pMatchLowMid], v[pMatchMid], v[pMatchHigh] };
            for (auto& side : match)
            {
                side[0].setLowShelf (fs, 200.0, lastMatch[0]);
                side[1].setPeak (fs, 450.0, 0.9, lastMatch[1]);
                side[2].setPeak (fs, 1800.0, 0.8, lastMatch[2]);
                side[3].setHighShelf (fs, 8000.0, lastMatch[3]);
            }
        }
        // Macros add to the tone stage: 50 % = as set, 0 % / 100 % = -5 / +5 dB.
        const double bodyDb = v[pToneBody] + (m.body - 0.5) * 10.0;
        const double presenceDb = v[pTonePresence] + (m.presence - 0.5) * 10.0;
        if (bodyDb != lastTone[0]) { lastTone[0] = bodyDb; for (auto& side : tone) side[0].setLowShelf (fs, 200.0, bodyDb); }
        if (presenceDb != lastTone[1]) { lastTone[1] = presenceDb; for (auto& side : tone) side[1].setPeak (fs, 4000.0, 0.8, presenceDb); }
        if (airDb != lastTone[2]) { lastTone[2] = airDb; for (auto& side : tone) side[2].setHighShelf (fs, std::min (11000.0, 0.4 * fs), airDb); }
    }
    for (int b = 0; b < numEqBands; ++b)
    {
        EqBandSettings s;
        s.on = on (v, eqParamOf (inst, b, eqOn));
        s.type = idx (v, eqParamOf (inst, b, eqType));
        s.freq = v[(size_t) eqParamOf (inst, b, eqFreq)];
        s.gain = v[(size_t) eqParamOf (inst, b, eqGain)];
        s.q = v[(size_t) eqParamOf (inst, b, eqQ)];
        s.slope = idx (v, eqParamOf (inst, b, eqSlope));
        s.dynamic = on (v, eqParamOf (inst, b, eqDyn));
        s.threshold = v[(size_t) eqParamOf (inst, b, eqThr)];
        s.range = v[(size_t) eqParamOf (inst, b, eqRange)];
        if (follow != nullptr && follow[b] > 0.0f) s.freq = follow[b];
        for (auto& e : eq) e.setBand (b, s);
        freqs[(size_t) b] = s.freq;
    }
}

void Deess::configure (const Values& v, int inst, const Macros& m, double airDb)
{
    auto p = [&v, inst] (int f) { return (double) v[(size_t) modParam (MType::deesser, inst, f)]; };
    double thr = p (dsThr), range = p (dsRange);
    if (juce::roundToInt (p (dsRole)) != 0)   // the DE-ESS macro moves the AI's de-essers
    {
        thr -= (m.deess - 0.5) * 20.0;
        range *= 0.5 + m.deess;
    }
    main.setParams (p (dsFreq), thr, range, juce::roundToInt (p (dsMode)) == 1);
    main.update();
    const double airAmount = p (dsAir) * 0.01;
    airOn = airAmount > 0.0;
    if (airOn)
    {
        // The air band follows the main threshold (an S carries a little less energy up there than in its own
        // band), so it reacts to the S sounds and leaves the air of the vowels alone.
        air.setParams (std::min (std::max (p (dsFreq) * 1.4, 9000.0), 0.42 * fs), thr - 4.0, airAmount * 8.0 + std::max (0.0, airDb) * 0.8);
        air.update();
    }
}

void Saturation::configure (const Values& v, int inst)
{
    auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::saturation, inst, f)]; };
    GritPro::Settings s;
    s.amount = p (sAmount) * 0.01;
    s.path.modeA = juce::roundToInt (p (sMode));
    s.path.modeB = juce::roundToInt (p (sModeB)) - 1;
    s.path.driveA = p (sDrive);
    s.path.driveB = p (sDriveB);
    s.path.mixA = p (sStageMix) * 0.01;
    s.path.mixB = p (sMixB) * 0.01;
    s.path.bias = p (sBias) * 0.01;
    s.path.dynamics = p (sDynamics) * 0.01;
    s.tone = p (sTone) * 0.01;
    s.lowCut = p (sLowCut);
    s.highCut = p (sHighCut);
    s.outputDb = p (sOutput);
    s.punish = p (sPunish) > 0.5f;
    s.autoGain = p (sAutoGain) > 0.5f;
    s.multiband = p (sMultiband) > 0.5f;
    s.xLow = p (sXLow);
    s.xHigh = p (sXHigh);
    s.bandAmount = { p (sBandLow) * 0.01, p (sBandMid) * 0.01, p (sBandHigh) * 0.01 };
    for (auto& x : g) x.set (s);
}

void Modulation::configure (const Values& v, int inst, const Context& ctx)
{
    auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::modulation, inst, f)]; };
    static constexpr double beats[] = { 8.0, 4.0, 2.0, 1.0, 0.5, 0.25 };
    ProModulation::Settings ms;
    ms.type = juce::roundToInt (p (mType));
    ms.amount = p (mAmount) * 0.01;
    ms.rateHz = p (mSync) > 0.5f ? juce::jlimit (30.0, 300.0, ctx.bpm) / 60.0 / beats[juce::jlimit (0, 5, juce::roundToInt (p (mDiv)))]
                                 : (double) p (mRate);
    ms.depth = p (mDepth) * 0.01;
    ms.feedback = p (mFeedback) * 0.01;
    ms.voices = juce::roundToInt (p (mVoices)) + 1;
    ms.delayMs = p (mDelay);
    ms.width = p (mWidth) * 0.01;
    ms.mix = 1.0;   // the module MIX blends it
    ms.highCut = p (mHighCut);
    mod.set (ms);
}

void FanUnit::configure (const Values& v, const Context& ctx)
{
    static constexpr double beats[] = { 1.0, 0.5, 0.25, 0.125, 0.0625 };
    const double hz = on (v, pFanSync) ? juce::jlimit (30.0, 300.0, ctx.bpm) / 60.0 / beats[juce::jlimit (0, 4, idx (v, pFanDiv))]
                                       : (double) v[pFanSpeed];
    fan.set (pct (v, pFan), hz, pct (v, pFanShape), pct (v, pFanWobble), v[pFanInertia], pct (v, pFanStereo));
}

void FilterUnit::configure (const Values& v, int inst, const Context& ctx)
{
    auto p = [&v, inst] (int field) { return v[(size_t) modParam (MType::filter, inst, field)]; };
    static constexpr double beats[] = { 4.0, 2.0, 1.0, 0.5, 0.25 };
    f.setParams (juce::roundToInt (p (fType)), p (fAmount) * 0.01, p (fRes) * 0.01, p (fLfo) * 0.01,
                 beats[juce::jlimit (0, 4, juce::roundToInt (p (fLfoDiv)))], p (fEnv) * 0.01, ctx.bpm);
}

void Imager::configure (const Values& v, int inst)
{
    auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::imager, inst, f)]; };
    StereoImager::Settings im;
    im.on = true;
    im.stereoize = p (iStereoize) * 0.01;
    im.mode = juce::roundToInt (p (iMode));
    im.lowWidth = p (iLowWidth) * 0.01;
    im.midWidth = p (iMidWidth) * 0.01;
    im.highWidth = p (iHighWidth) * 0.01;
    im.xLow = p (iXLow);
    im.xHigh = p (iXHigh);
    im.monoBass = p (iMonoBass);
    im.pan = p (iPan) * 0.01;
    img.set (im);
    width.set (0.0, 0.0, p (iWidth) * 0.01);
}

void Delay::configure (const Values& v, int inst, const Context& ctx)
{
    auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::delay, inst, f)]; };
    ProDelay::Settings d;
    d.style = juce::roundToInt (p (dlStyle));
    d.mode = juce::roundToInt (p (dlMode));
    const double beat = 60.0 / juce::jlimit (30.0, 300.0, ctx.bpm);
    const bool sync = p (dlSync) > 0.5f;
    double tl = sync ? beat * delayDivisionBeats (juce::roundToInt (p (dlDivL))) : p (dlMsL) * 0.001;
    double tr = sync ? beat * delayDivisionBeats (juce::roundToInt (p (dlDivR))) : p (dlMsR) * 0.001;
    if (p (dlLink) > 0.5f) tr = tl;
    tl = std::max (0.002, tl + p (dlFeel) * 0.001);   // feel: rushing (early) or dragging (late)
    tr = std::max (0.002, tr + p (dlFeel) * 0.001);
    tr *= 1.0 + p (dlSwing) * 0.01 * 0.33;            // swing pushes the right repeats late
    d.timeL = std::min (tl, 4.0);
    d.timeR = std::min (tr, 4.0);
    d.feedback = p (dlFeedback) * 0.01;
    d.lowCut = p (dlHp);
    d.highCut = p (dlLp);
    d.drive = p (dlDrive) * 0.01;
    d.wow = p (dlWow) * 0.01;
    d.diffusion = p (dlDiffusion) * 0.01;
    d.mod = p (dlMod) * 0.01;
    d.pitchSemis = p (dlPitch);
    d.width = p (dlWidth) * 0.01;
    d.freeze = p (dlFreeze) > 0.5f;
    d.pattern = juce::roundToInt (p (dlPattern));
    d.beatSeconds = beat;
    dl.set (d);
    duck.setAmount (p (dlDuck) * 0.01);
    level.setTargetValue (p (dlLevel) * 0.01f * 0.9f);
}

void Reverb::configure (const Values& v, int inst, const Context& ctx)
{
    auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::reverb, inst, f)]; };
    const double beat = 60.0 / juce::jlimit (30.0, 300.0, ctx.bpm);
    ProReverb::Settings r;
    r.algo = juce::roundToInt (p (rvAlgo));
    r.preDelayMs = p (rvPreSync) > 0.5f ? beat / 16.0 * 1000.0 : (double) p (rvPreDelay);
    r.decay = p (rvDecay);
    r.size = p (rvSize) * 0.01;
    r.early = p (rvEarly) * 0.01;
    r.diffusion = p (rvDiffusion) * 0.01;
    r.damping = p (rvDamping) * 0.01;
    r.bassMult = p (rvBass);
    r.bassX = p (rvBassX);
    r.modRate = p (rvModRate);
    r.modDepth = p (rvModDepth) * 0.01;
    r.lowCut = p (rvLowCut);
    r.highCut = p (rvHighCut);
    r.width = p (rvWidth) * 0.01;
    r.shimmerSemis = p (rvShimmer);
    r.gateMs = p (rvGate);
    r.freeze = p (rvFreeze) > 0.5f;
    rv.set (r);
    duck.setAmount (p (rvDuck) * 0.01);
    level.setTargetValue (std::pow (p (rvLevel) * 0.01f, 1.3f) * 1.1f);
}

// --- The chain --------------------------------------------------------------------------------------------

void ChainProcessor::prepare (double sampleRate, const Chain* onlyThese)
{
    fs = sampleRate;
    auto want = [onlyThese] (MType t, int inst = -1)
    {
        if (onlyThese == nullptr) return true;
        for (const auto& m : *onlyThese)
            if (m.type == t && (inst < 0 || m.inst == inst)) return true;
        return false;
    };
    auto each = [&want] (auto& arr, MType t, double rate)
    {
        for (size_t i = 0; i < arr.size(); ++i)
            if (want (t, (int) i)) arr[i].prepare (rate);
    };
    if (want (MType::cleanEq)) cleanEq.prepare (fs);
    if (want (MType::declick)) declick.prepare (fs);
    if (want (MType::denoise)) denoise.prepare (fs);
    each (gates, MType::gate, fs);
    each (plosives, MType::plosive, fs);
    if (want (MType::breath)) breath.prepare (fs);
    if (want (MType::ride)) ride.prepare (fs);
    if (want (MType::tune)) tune.prepare (fs);
    each (eqs, MType::eq, fs);
    each (comps, MType::comp, fs);
    each (multibands, MType::multiband, fs);
    each (deessers, MType::deesser, fs);
    each (sats, MType::saturation, fs);
    each (airs, MType::air, fs);
    each (mods, MType::modulation, fs);
    each (doublers, MType::doubler, fs);
    if (want (MType::fan)) fan.prepare (fs);
    if (want (MType::stutter)) stutter.prepare (fs);
    each (filters, MType::filter, fs);
    each (imagers, MType::imager, fs);
    each (delays, MType::delay, fs);
    each (reverbs, MType::reverb, fs);
    if (want (MType::reverse)) reverse.prepare (fs);
    if (want (MType::limiter)) limiter.prepare (fs);

    const int dcl = declick.latency (false), spl = denoise.latency (false), pl = tune.latency (false), ll = limiter.latency (false);
    maxModuleLatency = std::max ({ dcl, spl, pl, breath.need, ll });
    maxLatency = dcl + spl + pl + breath.need + ll;
    if (want (MType::sit)) sit.prepare (fs, maxLatency + 8);
    for (auto& d : dry) for (auto& line : d) line.allocate (maxModuleLatency + 8);
    deltaDelay.allocate (maxLatency + 8);
    mixState.fill (1.0f);
    onFade.fill (-1.0f);
    fadeKnown = false;
    fadeStep = (float) std::min (1.0, chunkSize / (0.010 * fs));
    slots = {};
    chain = {};
    totalLatency = 0;
    stereoFrom = numChainSlots;
    rampPos = 0;
    soloFilter.reset();
    soloFreq = soloQ = -1.0f;
    followFreq = {};
    listenSlot = soloSlot = -1;
    delta = 0.0f;
}

void ChainProcessor::startBlock (double ppq, bool playing)
{
    stutter.st.startBlock (ppq, playing);
    for (auto& f : filters) f.f.startBlock (ppq, playing);
}

int ChainProcessor::latencyOf (ModuleRef m, int latencyBefore, bool trackingMode) const
{
    switch (m.type)
    {
        case MType::declick: return declick.latency (trackingMode);
        case MType::denoise: return denoise.latency (trackingMode);
        case MType::tune:    return tune.latency (trackingMode);
        case MType::breath:  return breath.latencyFor (latencyBefore, trackingMode);
        case MType::limiter: return limiter.latency (trackingMode);
        default:             return 0;
    }
}

int ChainProcessor::latencyFor (const Values& v) const
{
    const bool trackingMode = v[pTracking] > 0.5f;
    int lb = 0;
    for (const auto& m : chainOf (v)) lb += latencyOf (m, lb, trackingMode);
    return lb;
}

void ChainProcessor::updateMeters()
{
    compGr = deessGr = limiterGr = 0.0f;
    breathReducing = false;
    gateOpen = true;
    bool firstGate = true;
    for (int i = 0; i < chain.size; ++i)
    {
        auto& s = slots[(size_t) i];
        s.gr = 0.0f;
        if (! s.on) continue;
        const int inst = s.m.inst;
        switch (s.m.type)
        {
            case MType::comp:      s.gr = comps[(size_t) inst].gr(); compGr += s.gr; break;
            case MType::multiband: s.gr = multibands[(size_t) inst].gr(); compGr += s.gr; break;
            case MType::deesser:   s.gr = deessers[(size_t) inst].gr(); deessGr += s.gr; break;
            case MType::limiter:   s.gr = limiter.gr(); limiterGr = s.gr; break;
            case MType::breath:    breathReducing = breath.control.isReducing(); s.gr = breathReducing ? 1.0f : 0.0f; break;
            case MType::gate:      if (firstGate) { gateOpen = gates[(size_t) inst].g.isOpen(); firstGate = false; } break;
            default: break;
        }
    }
}

void ChainProcessor::configure (const Values& v, const Context& ctx, const Macros& macros, bool trackingIn,
                                const PitchCorrector* analyzer, int64_t inputTime, int analysisOffset)
{
    updateMeters();   // of the chunk that just finished
    tracking = trackingIn;
    {
        const Chain before = chain;
        chain = chainOf (v);
        for (const auto& m : before)   // a module taken out of the chain fades in when it comes back
            if (! chain.contains (m)) onFade[(size_t) m.id()] = 0.0f;
    }
    const auto toneEq = hasToneOverride ? toneOverride : toneEqOf (chain, v);
    const double airDb = v[pToneAir] + (macros.air - 0.5) * 10.0;

    // Where the voice becomes stereo: the first switched-on module that makes stereo.
    stereoFrom = chain.size;
    for (int i = 0; i < chain.size; ++i)
    {
        const auto m = chain[i];
        if (! typeInfo (m.type).makesStereo || (! on (v, onParamOf (m)) && onFade[(size_t) m.id()] <= 0.0f)) continue;
        if (m.type == MType::tune && v[pHarmony] < 0.05f) continue;   // without harmonies the tuned voice stays mono
        stereoFrom = i;
        break;
    }

    // Band solo: EQ instance and band (0 = off, 1-8 = EQ 1, 9-16 = EQ 2 ...).
    const int solo = idx (v, pEqSolo);
    soloInstance = solo > 0 ? juce::jlimit (0, numEqInstances - 1, (solo - 1) / numEqBands) : 0;
    soloBand = solo > 0 ? (solo - 1) % numEqBands : -1;
    listenSlot = soloSlot = -1;

    int lb = 0;
    for (int i = 0; i < chain.size; ++i)
    {
        auto& s = slots[(size_t) i];
        const auto m = chain[i];
        s.m = m;
        s.on = on (v, onParamOf (m));
        s.stereoIn = i > stereoFrom;
        s.stereoOut = i >= stereoFrom;
        s.latencyBefore = lb;
        s.latency = latencyOf (m, lb, tracking);
        lb += s.latency;
        const float target = std::clamp (pct (v, mixParamOf (m)), 0.0f, 1.0f);
        auto& state = mixState[(size_t) m.id()];
        auto& fade = onFade[(size_t) m.id()];
        const float onTarget = s.on ? 1.0f : 0.0f;
        if (fade < 0.0f) fade = onTarget;
        const float fadeFrom = fade;
        fade = onTarget > fade ? std::min (onTarget, fade + fadeStep) : std::max (onTarget, fade - fadeStep);
        s.mixFrom = state * fadeFrom;
        s.mixTo = target * fade;
        state = target;
        s.active = s.on || fadeFrom > 0.0f || fade > 0.0f;
        if (m.id() == listenId && s.on) listenSlot = i;
        if (! s.active) continue;   // a switched-off module is fully configured again when it comes back on

        const int inst = m.inst;
        switch (m.type)
        {
            case MType::cleanEq:    cleanEq.configure (v, macros, ctx.resonances); break;
            case MType::declick:    declick.configure (v); break;
            case MType::denoise:    denoise.configure (v); break;
            case MType::gate:       gates[(size_t) inst].configure (v, inst); break;
            case MType::plosive:    plosives[(size_t) inst].configure (v, inst); break;
            case MType::breath:     breath.configure (v); breath.extra = s.latency; break;
            case MType::ride:       ride.configure (v); break;
            case MType::tune:       tune.configure (v); break;
            case MType::eq:
            {
                // Follow: the band sits on the N-th harmonic of the note being sung right now.
                std::array<float, numEqBands> follow {};
                for (int b = 0; b < numEqBands; ++b)
                    if (on (v, eqParamOf (inst, b, eqFollow)))
                    {
                        auto& f = followFreq[(size_t) inst][(size_t) b];
                        const float f0 = analyzer != nullptr ? analyzer->f0At ((double) (inputTime - 1 - s.latencyBefore - analysisOffset)) : 0.0f;
                        if (f0 > 0.0f) f = std::min (f0 * (float) (idx (v, eqParamOf (inst, b, eqHarmonic)) + 1), (float) (0.45 * fs));
                        follow[(size_t) b] = f;
                    }
                eqs[(size_t) inst].configure (v, inst, m == toneEq, airDb, macros, follow.data());
                if (soloBand >= 0 && inst == soloInstance)
                {
                    soloSlot = i;
                    const int type = idx (v, eqParamOf (inst, soloBand, eqType));
                    const float f = eqs[(size_t) inst].freqs[(size_t) soloBand];
                    const float q = type == 0 || type == 5 || type == 6 ? std::max (0.5f, v[(size_t) eqParamOf (inst, soloBand, eqQ)]) : 0.8f;
                    if (f != soloFreq || q != soloQ)
                    {
                        soloFreq = f;
                        soloQ = q;
                        soloFilter.setBandPass (fs, std::clamp ((double) f, 20.0, 0.45 * fs), q);
                    }
                }
                break;
            }
            case MType::comp:       comps[(size_t) inst].configure (v, inst, macros); break;
            case MType::multiband:  multibands[(size_t) inst].configure (v, inst); break;
            case MType::deesser:    deessers[(size_t) inst].configure (v, inst, macros, airDb); break;
            case MType::saturation: sats[(size_t) inst].configure (v, inst); break;
            case MType::air:        airs[(size_t) inst].configure (v, inst); break;
            case MType::modulation: mods[(size_t) inst].configure (v, inst, ctx); break;
            case MType::doubler:    doublers[(size_t) inst].configure (v, inst); break;
            case MType::fan:        fan.configure (v, ctx); break;
            case MType::stutter:    stutter.configure (v, ctx); break;
            case MType::filter:     filters[(size_t) inst].configure (v, inst, ctx); break;
            case MType::imager:     imagers[(size_t) inst].configure (v, inst); break;
            case MType::sit:        sit.configure (v, tracking ? 0 : s.latencyBefore); break;   // the beat arrives now, the voice later
            case MType::delay:      delays[(size_t) inst].configure (v, inst, ctx); break;
            case MType::reverb:     reverbs[(size_t) inst].configure (v, inst, ctx); break;
            case MType::reverse:    reverse.configure (v, ctx); break;
            case MType::limiter:    limiter.configure (v, tracking); break;
            case MType::none: case MType::count: break;
        }
    }
    totalLatency = lb;
    if (! fadeKnown)   // after the first chunk, modules added later fade in
    {
        for (auto& f : onFade) if (f < 0.0f) f = 0.0f;
        fadeKnown = true;
    }
    if (listenSlot >= 0)
        deltaLatency = totalLatency - slots[(size_t) listenSlot].latencyBefore - slots[(size_t) listenSlot].latency;
    if (soloSlot >= 0)
        deltaLatency = totalLatency - slots[(size_t) soloSlot].latencyBefore;
    rampPos = 0;
}

void ChainProcessor::process (float& l, float& r, float beat, int64_t inputTime) noexcept
{
    if (rampPos < chunkSize) ++rampPos;
    scoped = false;
    for (int i = 0; i < chain.size; ++i)
    {
        if (tap != nullptr && i == tapIndex)
        {
            tap->push_back (0.5f * (l + r));
            if (tapOnly) { l = r = 0.0f; return; }
        }
        processModule (slots[(size_t) i], i, l, r, beat, inputTime);
    }
    if (tap != nullptr && tapIndex >= chain.size)
    {
        tap->push_back (0.5f * (l + r));
        if (tapOnly) { l = r = 0.0f; return; }
    }
    if (scopeIn != nullptr && ! scoped)   // the shown EQ is not in the chain: show the chain output
    {
        const float m = 0.5f * (l + r);
        scopeIn->push (m);
        scopeOut->push (m);
    }
    if (listenSlot >= 0 || soloSlot >= 0)
    {
        deltaDelay.push (delta);
        l = r = deltaDelay.read (1.0 + std::clamp (deltaLatency, 0, maxLatency));
    }
    delta = 0.0f;
}

void ChainProcessor::processModule (Slot& s, int index, float& l, float& r, float beat, int64_t inputTime) noexcept
{
    // The signal in front of the module, delayed by its latency (for MIX, LISTEN and a switched-off module).
    float dl = l, dr = r;
    if (s.latency > 0)
    {
        auto& d = dry[(size_t) index];
        d[0].push (l);
        d[1].push (r);
        dl = d[0].read (1.0 + s.latency);
        dr = s.stereoIn ? d[1].read (1.0 + s.latency) : dl;
    }
    if (! s.active) { l = dl; r = dr; return; }

    const int inst = s.m.inst;
    const bool st = s.stereoIn;
    switch (s.m.type)
    {
        case MType::cleanEq:    cleanEq.process (l, r, st); break;
        case MType::declick:    declick.process (l, r, st, tracking); break;
        case MType::denoise:    denoise.process (l, r, st, tracking); break;
        case MType::gate:       gates[(size_t) inst].process (l, r, st); break;
        case MType::plosive:    plosives[(size_t) inst].process (l, r, st); break;
        case MType::breath:     breath.process (l, r, st, inputTime, s.latencyBefore); break;
        case MType::ride:       ride.process (l, r, st); break;
        case MType::tune:
            if (tuneAnalysis) breath.addSample (st ? 0.5f * (l + r) : l, inputTime - s.latencyBefore);
            tune.process (l, r, st, tracking);
            break;
        case MType::eq:
        {
            const bool scopeHere = scopeIn != nullptr && inst == scopeEq && ! scoped;
            if (scopeHere) scopeIn->push (0.5f * (l + r));
            if (index == soloSlot) delta = soloFilter.process (0.5f * (l + r));
            eqs[(size_t) inst].process (l, r, st);
            if (scopeHere) { scopeOut->push (0.5f * (l + r)); scoped = true; }
            break;
        }
        case MType::comp:       comps[(size_t) inst].process (l, r, st); break;
        case MType::multiband:  multibands[(size_t) inst].process (l, r, st); break;
        case MType::deesser:    deessers[(size_t) inst].process (l, r, st); break;
        case MType::saturation: sats[(size_t) inst].process (l, r, st); break;
        case MType::air:        airs[(size_t) inst].process (l, r, st); break;
        case MType::modulation: mods[(size_t) inst].process (l, r); break;
        case MType::doubler:    doublers[(size_t) inst].process (l, r, st); break;
        case MType::fan:        fan.process (l, r); break;
        case MType::stutter:    stutter.process (l, r); break;
        case MType::filter:     filters[(size_t) inst].process (l, r); break;
        case MType::imager:     imagers[(size_t) inst].process (l, r); break;
        case MType::sit:        sit.process (l, r, st, beat); break;
        case MType::delay:      delays[(size_t) inst].process (l, r, st); break;
        case MType::reverb:     reverbs[(size_t) inst].process (l, r, st); break;
        case MType::reverse:    reverse.process (l, r, st); break;
        case MType::limiter:    limiter.process (l, r); break;
        case MType::none: case MType::count: break;
    }

    // MIX: a blend with the signal in front of the module (exactly the module's output at 100 %).
    const float mix = s.mixFrom + (s.mixTo - s.mixFrom) * (float) rampPos / (float) chunkSize;
    if (mix < 1.0f)
    {
        l = dl + mix * (l - dl);
        r = dr + mix * (r - dr);
    }
    if (index == listenSlot)
    {
        const float out = 0.5f * (l + r), in = 0.5f * (dl + dr);
        delta = listenRemoves (s.m.type) ? in - out : out - in;
    }
}
} // namespace vs
