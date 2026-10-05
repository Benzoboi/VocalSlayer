#include "Params.h"
#include <algorithm>

namespace vs
{
namespace
{
struct FieldName { const char* key; const char* name; };

// Per pooled module type: the field keys and names of the generated instances, and the parameters of the
// instances that kept their original ids (instance 1; for the compressor 1 and 2).
struct PoolDef
{
    MType type;
    std::vector<FieldName> fields;
    std::vector<std::vector<int>> legacy;
};

const std::vector<PoolDef>& poolDefs()
{
    static const std::vector<PoolDef> defs {
        // (not "eq2On": EQ 1's band ids are "eq1On" ... "eq8On")
        { MType::eq, { { "Power", "On" }, { "Mix", "Mix" }, { "Role", "AI Role" } },
          { { pOnEq, pEq1Mix, pEq1Role } } },
        { MType::comp, { { "On", "On" }, { "Style", "Style" }, { "Thr", "Threshold" }, { "Ratio", "Ratio" }, { "Knee", "Knee" },
                         { "Attack", "Attack" }, { "Release", "Release" }, { "Makeup", "Makeup" }, { "AutoMakeup", "Auto Makeup" },
                         { "Mix", "Mix" }, { "ScHpf", "Sidechain HPF" }, { "Role", "AI Role" }, { "Target", "AI Target" } },
          { { pC1On, pC1Style, pC1Thr, pC1Ratio, pC1Knee, pC1Attack, pC1Release, pC1Makeup, pC1AutoMakeup, pC1Mix, pC1ScHpf, pC1Role, pC1Target },
            { pC2On, pC2Style, pC2Thr, pC2Ratio, pC2Knee, pC2Attack, pC2Release, pC2Makeup, pC2AutoMakeup, pC2Mix, pC2ScHpf, pC2Role, pC2Target } } },
        { MType::multiband, { { "On", "On" }, { "LowX", "Low X-Over" }, { "HighX", "High X-Over" }, { "LThr", "Low Threshold" },
                              { "LRatio", "Low Ratio" }, { "LGain", "Low Gain" }, { "MThr", "Mid Threshold" }, { "MRatio", "Mid Ratio" },
                              { "MGain", "Mid Gain" }, { "HThr", "High Threshold" }, { "HRatio", "High Ratio" }, { "HGain", "High Gain" },
                              { "Mix", "Mix" } },
          { { pMbOn, pMbLowX, pMbHighX, pMbLThr, pMbLRatio, pMbLGain, pMbMThr, pMbMRatio, pMbMGain, pMbHThr, pMbHRatio, pMbHGain, pMbMix } } },
        { MType::deesser, { { "On", "On" }, { "Freq", "Frequency" }, { "Mode", "Mode" }, { "Thr", "Threshold" }, { "Range", "Range" },
                            { "Air", "Air De-Ess" }, { "Mix", "Mix" }, { "Role", "AI Role" } },
          { { pOnDeess, pDeessFreq, pDeessMode, pDeessThr, pDeessRange, pAirDeess, pDeess1Mix, pDeess1Role } } },
        { MType::saturation, { { "On", "On" }, { "Amount", "Amount" }, { "Mode", "Character" }, { "Drive", "Drive" }, { "Tone", "Tone" },
                               { "Bias", "Bias" }, { "StageMix", "Stage 1 Mix" }, { "ModeB", "Stage 2" }, { "DriveB", "Stage 2 Drive" },
                               { "MixB", "Stage 2 Mix" }, { "Dynamics", "Dynamics" }, { "Punish", "Punish" }, { "LowCut", "Low Cut" },
                               { "HighCut", "High Cut" }, { "Output", "Output" }, { "AutoGain", "Auto Gain" }, { "Multiband", "Multiband" },
                               { "XLow", "Low X-Over" }, { "XHigh", "High X-Over" }, { "BandLow", "Low Band" }, { "BandMid", "Mid Band" },
                               { "BandHigh", "High Band" }, { "Mix", "Mix" } },
          { { pOnGrit, pGrit, pGritMode, pGritDrive, pGritTone, pGritBias, pGritMix, pGritModeB, pGritDriveB, pGritMixB, pGritDynamics,
              pGritPunish, pGritLowCut, pGritHighCut, pGritOutput, pGritAutoGain, pGritMultiband, pGritXLow, pGritXHigh, pGritBandLow,
              pGritBandMid, pGritBandHigh, pSat1Mix } } },
        { MType::air, { { "On", "On" }, { "Amount", "Amount" }, { "Freq", "Frequency" }, { "Mode", "Character" }, { "Drive", "Harmonics" },
                        { "Mix", "Mix" } },
          { { pOnAir, pExciter, pExciterFreq, pExciterMode, pExciterDrive, pAir1Mix } } },
        { MType::gate, { { "On", "On" }, { "Thr", "Threshold" }, { "Range", "Range" }, { "Attack", "Attack" }, { "Hold", "Hold" },
                         { "Release", "Release" }, { "Mix", "Mix" } },
          { { pGateOn, pGate, pGateRange, pGateAttack, pGateHold, pGateRelease, pGateMix } } },
        { MType::plosive, { { "On", "On" }, { "Amount", "Amount" }, { "Freq", "Frequency" }, { "Mix", "Mix" } },
          { { pPlosiveOn, pDeplosive, pDeplosiveFreq, pPlosiveMix } } },
        { MType::modulation, { { "On", "On" }, { "Amount", "Amount" }, { "Type", "Type" }, { "Rate", "Rate" }, { "Depth", "Depth" },
                               { "Feedback", "Feedback" }, { "Sync", "Sync" }, { "Div", "Rate (Sync)" }, { "Voices", "Voices" },
                               { "Delay", "Delay" }, { "Width", "Width" }, { "Mix", "Mix" }, { "HighCut", "High Cut" } },
          { { pModOn, pMod, pModType, pModRate, pModDepth, pModFeedback, pModSync, pModDiv, pModVoices, pModDelay, pModWidth, pModMix, pModHighCut } } },
        { MType::doubler, { { "On", "On" }, { "Amount", "Amount" }, { "Voices", "Voices" }, { "Spread", "Spread" }, { "Delay", "Delay" },
                            { "Detune", "Detune" }, { "Tight", "Tightness" }, { "MicroShift", "Micro Shift" }, { "Haas", "Haas" },
                            { "Mix", "Mix" } },
          { { pDoubleOn, pDouble, pDoubleVoices, pDoubleSpread, pDoubleDelay, pDoubleDetune, pDoubleTight, pMicroShift, pHaas, pDoubleMix } } },
        { MType::filter, { { "On", "On" }, { "Amount", "Filter" }, { "Res", "Resonance" }, { "Type", "Type" }, { "Lfo", "LFO Depth" },
                           { "LfoDiv", "LFO Rate" }, { "Env", "Auto-Wah" }, { "Mix", "Mix" } },
          { { pFilterOn, pFilter, pFilterRes, pFilterType, pFilterLfo, pFilterLfoDiv, pFilterEnv, pFilterMix } } },
        { MType::imager, { { "On", "On" }, { "Stereoize", "Stereoize" }, { "Mode", "Stereoize Mode" }, { "LowWidth", "Low Width" },
                           { "MidWidth", "Mid Width" }, { "HighWidth", "High Width" }, { "XLow", "Low X-Over" }, { "XHigh", "High X-Over" },
                           { "MonoBass", "Mono Bass" }, { "Pan", "Pan" }, { "Width", "Width" }, { "Mix", "Mix" } },
          { { pOnImager, pStereoize, pStereoizeMode, pImgLowWidth, pImgMidWidth, pImgHighWidth, pImgXLow, pImgXHigh, pImgMonoBass, pImgPan,
              pWidth, pImagerMix } } },
        { MType::delay, { { "On", "On" }, { "Level", "Level" }, { "Style", "Style" }, { "Mode", "Mode" }, { "Pattern", "Rhythm Pattern" },
                          { "Feel", "Feel" }, { "Sync", "Sync" }, { "DivL", "Time L" }, { "DivR", "Time R" }, { "Link", "Link L/R" },
                          { "MsL", "Time L (ms)" }, { "MsR", "Time R (ms)" }, { "Feedback", "Feedback" }, { "Hp", "Low Cut" },
                          { "Lp", "High Cut" }, { "Drive", "Drive" }, { "Wow", "Wow & Flutter" }, { "Diffusion", "Diffusion" },
                          { "Mod", "Modulation" }, { "Pitch", "Pitch" }, { "Swing", "Swing" }, { "Freeze", "Freeze" },
                          { "Duck", "Ducking" }, { "Width", "Width" }, { "Mix", "Mix" } },
          { { pOnDelay, pEcho, pDelayStyle, pDelayMode, pDelayPattern, pDelayFeel, pDelaySync, pDelayDivL, pDelayDivR, pDelayLink,
              pDelayMsL, pDelayMsR, pDelayFeedback, pDelayHp, pDelayLp, pDelayDrive, pDelayWow, pDelayDiffusion, pDelayMod, pDelayPitch,
              pDelaySwing, pDelayFreeze, pDelayDuck, pDelayWidth, pDelayMix } } },
        { MType::reverb, { { "On", "On" }, { "Level", "Level" }, { "Algo", "Type" }, { "PreDelay", "Pre-Delay" }, { "PreSync", "Pre-Delay Sync" },
                           { "Decay", "Decay" }, { "Size", "Size" }, { "Early", "Early Reflections" }, { "Diffusion", "Diffusion" },
                           { "Damping", "Damping" }, { "Bass", "Bass Multiply" }, { "BassX", "Bass X-Over" }, { "ModRate", "Mod Rate" },
                           { "ModDepth", "Mod Depth" }, { "LowCut", "Low Cut" }, { "HighCut", "High Cut" }, { "Width", "Width" },
                           { "Shimmer", "Shimmer Pitch" }, { "Gate", "Gate Time" }, { "Freeze", "Freeze" }, { "Duck", "Ducking" },
                           { "Mix", "Mix" } },
          { { pOnReverb, pSpace, pRevAlgo, pRevPreDelay, pRevPreSync, pRevDecay, pRevSize, pRevEarly, pRevDiffusion, pRevDamping, pRevBass,
              pRevBassX, pRevModRate, pRevModDepth, pRevLowCut, pRevHighCut, pRevWidth, pRevShimmer, pRevGate, pRevFreeze, pRevDuck, pReverbMix } } },
    };
    return defs;
}

// [type][instance][field] -> parameter, filled while the table is built.
std::array<std::vector<std::vector<int>>, numMTypes>& fieldTable()
{
    static std::array<std::vector<std::vector<int>>, numMTypes> table;
    return table;
}

juce::String titleCase (const char* upper)
{
    juce::String s (upper), out;
    bool start = true;
    for (auto c : s)
    {
        out += start ? juce::CharacterFunctions::toUpperCase (c) : juce::CharacterFunctions::toLowerCase (c);
        start = c == ' ' || c == '-';
    }
    return out;
}
}

const MTypeInfo& typeInfo (MType t)
{
    static const MTypeInfo infos[numMTypes] = {
        { MType::none,       "",        "",           "",                                                                         Category::repair,    false },
        { MType::cleanEq,    "cleaneq", "CLEAN EQ",   "Low cut and the AI's cuts for mud, boxiness, nasal tone and mic resonances.", Category::repair, false },
        { MType::declick,    "declick", "DE-CLICK",   "Removes mouth clicks and lip smacks.",                                     Category::repair,    false },
        { MType::denoise,    "denoise", "DENOISE",    "Spectral noise and room removal, plus resonance smoothing.",               Category::repair,    false },
        { MType::gate,       "gate",    "GATE",       "Silences the noise between phrases.",                                      Category::repair,    false },
        { MType::plosive,    "plosive", "DE-PLOSIVE", "Catches the low pops of P and B sounds.",                                  Category::repair,    false },
        { MType::breath,     "breath",  "DE-BREATH",  "Turns breaths down, not out, so they stay natural.",                       Category::repair,    false },
        { MType::ride,       "ride",    "RIDE",       "Rides the level like an engineer on the fader.",                           Category::dynamics,  false },
        { MType::tune,       "tune",    "TUNE",       "Pitch correction, pitch and formant shift, robot and harmony voices.",     Category::pitch,     true },
        { MType::eq,         "eq",      "EQ",         "8-band dynamic EQ with live spectrum, band solo and pitch follow.",        Category::tone,      false },
        { MType::comp,       "comp",    "COMPRESSOR", "Clean, FET, Opto or Vari-Mu compression; MIX for parallel.",               Category::dynamics,  false },
        { MType::multiband,  "mb",      "MULTIBAND",  "3-band compressor for low, mid and high.",                                 Category::dynamics,  false },
        { MType::deesser,    "deess",   "DE-ESSER",   "Softens harsh S and SH sounds.",                                           Category::dynamics,  false },
        { MType::saturation, "sat",     "SATURATION", "Tape, tube, drive, fuzz and more: 14 characters, two stages.",             Category::character, false },
        { MType::air,        "air",     "AIR",        "Exciter: new high harmonics for shine without harshness.",                 Category::character, false },
        { MType::modulation, "mod",     "MODULATION", "Chorus, flanger or phaser.",                                               Category::movement,  true },
        { MType::doubler,    "double",  "DOUBLER",    "Double-tracked copies left and right, micro shift and Haas.",              Category::movement,  true },
        { MType::fan,        "fan",     "FAN",        "The sound of singing into a spinning fan.",                                Category::movement,  true },
        { MType::stutter,    "stutter", "STUTTER",    "Repeats, gates or reverses slices in time with the song.",                 Category::movement,  false },
        { MType::filter,     "filter",  "FILTER",     "Sweep, low pass, high pass or band pass with LFO and auto-wah.",           Category::movement,  false },
        { MType::imager,     "imager",  "IMAGER",     "Stereoize, 3-band width, mono bass and pan.",                              Category::stereo,    true },
        { MType::sit,        "sit",     "SIT",        "Makes the vocal sit on the beat (needs the beat on the sidechain).",       Category::stereo,    false },
        { MType::delay,      "delay",   "DELAY",      "Tempo delays: styles, rhythm patterns, tape character and ducking.",       Category::space,     true },
        { MType::reverb,     "reverb",  "REVERB",     "Plate, room, hall, chamber, shimmer and more, ducked under the voice.",    Category::space,     true },
        { MType::reverse,    "reverse", "REVERSE",    "A reverse reverb that swells up behind the voice.",                        Category::space,     true },
        { MType::limiter,    "limiter", "LIMITER",    "True-peak look-ahead limiter with five styles.",                           Category::output,    false },
    };
    const int i = juce::jlimit (0, numMTypes - 1, (int) t);
    return infos[i];
}

juce::String categoryName (Category c)
{
    static const char* names[] = { "REPAIR", "PITCH", "EQ & TONE", "DYNAMICS", "CHARACTER", "MOVEMENT", "STEREO & MIX", "SPACE", "OUTPUT" };
    return names[juce::jlimit (0, (int) Category::count - 1, (int) c)];
}

// --- Chain ------------------------------------------------------------------------------------------------

bool Chain::insert (int index, ModuleRef m)
{
    if (! m.valid() || contains (m) || size >= numChainSlots) return false;
    index = juce::jlimit (0, size, index);
    for (int i = size; i > index; --i) slots[(size_t) i] = slots[(size_t) i - 1];
    slots[(size_t) index] = m;
    ++size;
    return true;
}

void Chain::remove (ModuleRef m)
{
    const int i = indexOf (m);
    if (i < 0) return;
    for (int k = i; k < size - 1; ++k) slots[(size_t) k] = slots[(size_t) k + 1];
    slots[(size_t) --size] = {};
}

void Chain::move (ModuleRef m, int newIndex)
{
    if (! contains (m)) return;
    remove (m);
    insert (newIndex, m);
}

Chain chainOf (const Values& v)
{
    Chain c;
    for (int k = 0; k < numChainSlots; ++k)
        c.add (moduleOfId (juce::roundToInt (v[(size_t) (pChain1 + k)])));
    return c;
}

void setChain (Values& v, const Chain& c)
{
    for (int k = 0; k < numChainSlots; ++k) v[(size_t) (pChain1 + k)] = (float) (k < c.size ? c[k].id() : 0);
}

Chain standardChain()
{
    Chain c;
    for (auto m : { ModuleRef { MType::cleanEq, 0 }, ModuleRef { MType::plosive, 0 }, ModuleRef { MType::tune, 0 }, ModuleRef { MType::ride, 0 },
                    ModuleRef { MType::eq, 0 }, ModuleRef { MType::deesser, 0 }, ModuleRef { MType::comp, 0 }, ModuleRef { MType::comp, 1 },
                    ModuleRef { MType::reverb, 0 }, ModuleRef { MType::limiter, 0 } })
        c.add (m);
    return c;
}

juce::String moduleName (ModuleRef m, const Chain& c)
{
    const juce::String base (typeInfo (m.type).name);
    if (c.countOf (m.type) > 1 && c.contains (m))
    {
        int n = 0;
        for (const auto& x : c)
        {
            if (x.type == m.type) ++n;
            if (x == m) break;
        }
        return base + " " + juce::String (n);
    }
    return c.contains (m) || m.inst == 0 ? base : base + " " + juce::String (m.inst + 1);
}

juce::String chainName (const Chain& c)
{
    juce::StringArray parts;
    for (const auto& m : c) parts.add (titleCase (moduleName (m, c).toRawUTF8()));
    return parts.isEmpty() ? juce::String ("(empty)") : parts.joinIntoString (" > ");
}

// --- Parameters -------------------------------------------------------------------------------------------

const std::vector<ParamInfo>& paramTable()
{
    static const std::vector<ParamInfo> table = []
    {
        std::vector<ParamInfo> t;
#define VS_INFO(name, id, display, kind, mn, mx, def, choices, type, inst) \
        t.push_back ({ id, display, Kind::kind, (float) (mn), (float) (mx), (float) (def), \
                       juce::StringArray::fromTokens (choices, "|", ""), MType::type, inst });
        VS_PARAM_LIST (VS_INFO)
#undef VS_INFO

        // A new plugin runs the standard chain.
        const auto standard = standardChain();
        for (int k = 0; k < standard.size; ++k) t[(size_t) (pChain1 + k)].def = (float) standard[k].id();

        // EQ bands: low cut, low shelf, four bells, high shelf, high cut (all off by default).
        static const EqType types[numEqBands] = { lowCut, lowShelf, bell, bell, bell, bell, highShelf, highCut };
        static const float freqs[numEqBands] = { 80, 150, 300, 800, 2000, 4500, 10000, 18000 };
        const auto typeNames = juce::StringArray::fromTokens ("Bell|Low Shelf|High Shelf|Low Cut|High Cut|Notch|Band Pass|Tilt", "|", "");
        const auto slopeNames = juce::StringArray::fromTokens ("12 dB/oct|24 dB/oct|36 dB/oct|48 dB/oct", "|", "");
        const auto harmNames = juce::StringArray::fromTokens ("1st|2nd|3rd|4th|5th|6th|7th|8th", "|", "");
        jassert ((int) t.size() == pEqFirst);
        for (int inst = 0; inst < numEqInstances; ++inst)
            for (int b = 0; b < numEqBands; ++b)
            {
                // EQ 1 keeps its original ids ("eq3Gain"); the others are "eq2b3Gain" etc.
                const juce::String n (b + 1), pre (inst == 0 ? "eq" + n : "eq" + juce::String (inst + 1) + "b" + n);
                const juce::String disp (inst == 0 ? "EQ " + n : "EQ" + juce::String (inst + 1) + " Band " + n);
                const auto m = MType::eq;
                t.push_back ({ pre + "On",    disp + " On",        Kind::toggle,  0, 1, 0, {}, m, inst });
                t.push_back ({ pre + "Type",  disp + " Type",      Kind::choice,  0, 7, (float) types[b], typeNames, m, inst });
                t.push_back ({ pre + "Freq",  disp + " Frequency", Kind::hertz,   20, 20000, freqs[b], {}, m, inst });
                t.push_back ({ pre + "Gain",  disp + " Gain",      Kind::decibel, -18, 18, 0, {}, m, inst });
                t.push_back ({ pre + "Q",     disp + " Q",         Kind::factor,  0.1f, 18.0f, 0.7f, {}, m, inst });
                t.push_back ({ pre + "Slope", disp + " Slope",     Kind::choice,  0, 3, 1, slopeNames, m, inst });
                t.push_back ({ pre + "Dyn",   disp + " Dynamic",   Kind::toggle,  0, 1, 0, {}, m, inst });
                t.push_back ({ pre + "Thr",   disp + " Threshold", Kind::decibel, -60, 0, -24, {}, m, inst });
                t.push_back ({ pre + "Range", disp + " Dyn Range", Kind::decibel, -12, 12, -4, {}, m, inst });
                t.push_back ({ pre + "Follow", disp + " Follow Pitch", Kind::toggle, 0, 1, 0, {}, m, inst });
                t.push_back ({ pre + "Harm", disp + " Harmonic", Kind::choice, 0, 7, 0, harmNames, m, inst });
            }

        // The generated instances: a copy of the original parameter of each field, under a new id.
        jassert ((int) t.size() == pPoolFirst);
        auto& fields = fieldTable();
        for (const auto& def : poolDefs())
        {
            const int maxInst = maxInstancesOf (def.type);
            auto& perInst = fields[(size_t) def.type];
            perInst.assign ((size_t) maxInst, std::vector<int> (def.fields.size(), -1));
            for (size_t k = 0; k < def.legacy.size(); ++k)
            {
                jassert (def.legacy[k].size() == def.fields.size());
                perInst[k] = def.legacy[k];
            }
            const auto& info = typeInfo (def.type);
            for (int inst = (int) def.legacy.size(); inst < maxInst; ++inst)
                for (size_t f = 0; f < def.fields.size(); ++f)
                {
                    ParamInfo p = t[(size_t) def.legacy[0][f]];
                    p.id = juce::String (info.key) + juce::String (inst + 1) + def.fields[f].key;
                    p.name = titleCase (info.name) + " " + juce::String (inst + 1) + " " + def.fields[f].name;
                    p.type = def.type;
                    p.inst = inst;
                    const juce::String key (def.fields[f].key);
                    if (def.type == MType::eq && key == "Role") p.def = eqManual;         // the AI fits EQ 1; more EQs are yours
                    if (def.type == MType::comp && key == "Role") p.def = compAiTarget;   // extra compressors: the AI sets them to their target
                    if (def.type == MType::deesser && key == "Air") p.def = 0.0f;
                    if (def.type == MType::deesser && key == "Range") p.def = 6.0f;
                    perInst[(size_t) inst][f] = (int) t.size();
                    t.push_back (p);
                }
        }
        jassert ((int) t.size() == numParams);
#if JUCE_DEBUG
        juce::StringArray ids;
        for (const auto& info : t) { jassert (! ids.contains (info.id)); ids.add (info.id); }   // every id exactly once
#endif
        return t;
    }();
    return table;
}

int modParam (MType type, int inst, int field)
{
    paramTable();   // builds the field table
    const auto& perInst = fieldTable()[(size_t) juce::jlimit (0, numMTypes - 1, (int) type)];
    if (inst < 0 || inst >= (int) perInst.size() || field < 0 || field >= (int) perInst[(size_t) inst].size()) { jassertfalse; return -1; }
    return perInst[(size_t) inst][(size_t) field];
}

int onParamOf (ModuleRef m)
{
    switch (m.type)
    {
        case MType::cleanEq: return pCleanEqOn;
        case MType::declick: return pDeclickOn;
        case MType::denoise: return pDenoiseOn;
        case MType::breath:  return pBreathOn;
        case MType::ride:    return pRideOn;
        case MType::tune:    return pOnTune;
        case MType::fan:     return pFanOn;
        case MType::stutter: return pStutterOn;
        case MType::sit:     return pSitOn;
        case MType::reverse: return pReverseOn;
        case MType::limiter: return pOnOutput;
        case MType::none: case MType::count: return -1;
        default:             return modParam (m.type, m.inst, 0);   // field 0 of every pooled type is "On"
    }
}

int mixParamOf (ModuleRef m)
{
    switch (m.type)
    {
        case MType::cleanEq:    return pCleanEqMix;
        case MType::declick:    return pDeclickMix;
        case MType::denoise:    return pDenoiseMix;
        case MType::breath:     return pBreathMix;
        case MType::ride:       return pRideMix;
        case MType::tune:       return pTuneMix;
        case MType::fan:        return pFanMix;
        case MType::stutter:    return pStutterMix;
        case MType::sit:        return pSitMix;
        case MType::reverse:    return pReverseMix;
        case MType::limiter:    return pLimiterMix;
        case MType::eq:         return modParam (m, eqmMix);
        case MType::comp:       return modParam (m, cMix);
        case MType::multiband:  return modParam (m, mbMix);
        case MType::deesser:    return modParam (m, dsMix);
        case MType::saturation: return modParam (m, sMix);
        case MType::air:        return modParam (m, aMix);
        case MType::gate:       return modParam (m, gMix);
        case MType::plosive:    return modParam (m, plMix);
        case MType::modulation: return modParam (m, mMix);
        case MType::doubler:    return modParam (m, dMix);
        case MType::filter:     return modParam (m, fMix);
        case MType::imager:     return modParam (m, iMix);
        case MType::delay:      return modParam (m, dlMix);
        case MType::reverb:     return modParam (m, rvMix);
        default:                return -1;
    }
}

int roleParamOf (ModuleRef m)
{
    switch (m.type)
    {
        case MType::eq:      return modParam (m, eqmRole);
        case MType::comp:    return modParam (m, cRole);
        case MType::deesser: return modParam (m, dsRole);
        default:             return -1;
    }
}

const std::vector<int>& paramsOf (ModuleRef m)
{
    static const std::vector<std::vector<int>> byId = []
    {
        std::vector<std::vector<int>> v ((size_t) maxModuleId + 1);
        const auto& t = paramTable();
        for (size_t i = 0; i < t.size(); ++i)
            if (t[i].type != MType::none)
                v[(size_t) ModuleRef { t[i].type, t[i].inst }.id()].push_back ((int) i);
        return v;
    }();
    return byId[(size_t) m.id()];
}

bool isAiModule (ModuleRef m, const Values& v)
{
    switch (m.type)
    {
        case MType::cleanEq: case MType::declick: case MType::denoise: case MType::gate: case MType::plosive:
        case MType::breath: case MType::ride: case MType::tune:
            return true;
        case MType::eq: case MType::comp: case MType::deesser:
            return juce::roundToInt (v[(size_t) roleParamOf (m)]) != 0;
        default:
            return false;
    }
}

juce::String formatValue (const ParamInfo& p, float v)
{
    using juce::String;
    switch (p.kind)
    {
        case Kind::percent:   return String (juce::roundToInt (v)) + "%";
        case Kind::bipolar:   return (v > 0.5f ? "+" : "") + String (juce::roundToInt (v)) + "%";
        case Kind::decibel:
            if (p.id == "gate" && v <= -79.5f) return "Off";
            return (v > 0.04f ? "+" : "") + String (v, 1) + " dB";
        case Kind::hertz:     return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (juce::roundToInt (v)) + " Hz";
        case Kind::millis:    return v < 10.0f ? String (v, 2) + " ms" : String (juce::roundToInt (v)) + " ms";
        case Kind::msBipolar: return (v > 0.05f ? "+" : "") + String (v, 1) + " ms";
        case Kind::seconds:   return String (v, 2) + " s";
        case Kind::semitones: return (v > 0.04f ? "+" : "") + String (v, 1) + " st";
        case Kind::cents:     return (p.min < 0.0f && v > 0.5f ? "+" : "") + String (juce::roundToInt (v)) + " ct";
        case Kind::ratio:     return String (v, v < 10.0f ? 1 : 0) + ":1";
        case Kind::factor:    return String (v, 2);
        case Kind::choice:    return p.choices[juce::jlimit (0, p.choices.size() - 1, juce::roundToInt (v))];
        case Kind::toggle:    return v > 0.5f ? "On" : "Off";
        case Kind::index:     return String (juce::roundToInt (v));
    }
    return String (v);
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& p : paramTable())
    {
        const ParameterID pid { p.id, 1 };
        if (p.kind == Kind::index)   // the chain slots, the listened module and the band solo: state, not automation
        {
            layout.add (std::make_unique<AudioParameterInt> (pid, p.name, (int) p.min, (int) p.max, juce::roundToInt (p.def),
                                                             AudioParameterIntAttributes().withAutomatable (false)));
            continue;
        }
        if (p.kind == Kind::choice)
        {
            layout.add (std::make_unique<AudioParameterChoice> (pid, p.name, p.choices, juce::roundToInt (p.def)));
            continue;
        }
        if (p.kind == Kind::toggle)
        {
            layout.add (std::make_unique<AudioParameterBool> (pid, p.name, p.def > 0.5f));
            continue;
        }

        NormalisableRange<float> range (p.min, p.max);
        const bool logScale = p.kind == Kind::hertz || p.kind == Kind::millis || p.kind == Kind::seconds
                           || p.kind == Kind::ratio || (p.kind == Kind::factor && p.min > 0.0f);
        if (logScale)
        {
            const float lo = std::max (p.min, p.max * 1.0e-4f);
            range.setSkewForCentre (std::sqrt (lo * p.max));
        }
        range.interval = p.kind == Kind::percent || p.kind == Kind::bipolar ? 0.1f : 0.0f;

        const ParamInfo info = p;
        auto attributes = AudioParameterFloatAttributes()
            .withStringFromValueFunction ([info] (float v, int) { return formatValue (info, v); })
            .withValueFromStringFunction ([info] (const String& t)
            {
                if (info.id == "gate" && t.containsIgnoreCase ("off")) return -80.0f;
                const float v = t.retainCharacters ("0123456789.-").getFloatValue();
                return info.kind == Kind::hertz && t.containsIgnoreCase ("k") ? v * 1000.0f : v;
            });
        layout.add (std::make_unique<AudioParameterFloat> (pid, p.name, range, p.def, attributes));
    }
    return layout;
}

Values defaultValues()
{
    Values v {};
    const auto& t = paramTable();
    for (size_t i = 0; i < t.size(); ++i) v[i] = t[i].def;
    return v;
}

double delayDivisionBeats (int index)
{
    static constexpr double beats[] = { 0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 3.0, 4.0 };
    return beats[juce::jlimit (0, 12, index)];
}
} // namespace vs
