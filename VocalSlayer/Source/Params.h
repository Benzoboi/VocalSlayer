#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <vector>

namespace vs
{
// How a parameter is displayed and scaled (index: a whole number, e.g. a chain slot).
enum class Kind { percent, bipolar, decibel, hertz, millis, msBipolar, seconds, semitones, cents, ratio, factor, choice, toggle, index };

// --- Modules ------------------------------------------------------------------------------------------
// The voice runs through a chain of modules in any order. A module is one instance of a module type;
// some types can be added several times (8 EQs, 8 compressors ...). The order of the types is part of
// the saved module ids: only append.
enum class MType : int
{
    none = 0,
    cleanEq, declick, denoise, gate, plosive, breath, ride,   // repair
    tune,                                                     // pitch
    eq, comp, multiband, deesser,                             // tone and dynamics
    saturation, air,                                          // character
    modulation, doubler, fan, stutter, filter,                // movement
    imager, sit,                                              // stereo and mix
    delay, reverb, reverse,                                   // space
    limiter,                                                  // output
    count
};
constexpr int numMTypes = (int) MType::count;

enum class Category { repair, pitch, tone, dynamics, character, movement, stereo, space, output, count };

constexpr int maxInstancesOf (MType t)
{
    switch (t)
    {
        case MType::eq: case MType::comp:                                                        return 8;
        case MType::deesser: case MType::saturation: case MType::air: case MType::delay:
        case MType::reverb:                                                                      return 4;
        case MType::multiband: case MType::gate: case MType::modulation: case MType::doubler:
        case MType::filter:                                                                      return 3;
        case MType::plosive: case MType::imager:                                                 return 2;
        case MType::none: case MType::count:                                                     return 0;
        default:                                                                                 return 1;
    }
}

// Module ids (stored in the chain slots): type * 16 + instance; 0 = an empty slot.
constexpr int idStride = 16;
constexpr int maxModuleId = numMTypes * idStride - 1;

struct ModuleRef
{
    MType type = MType::none;
    int inst = 0;

    constexpr bool valid() const { return type != MType::none && type != MType::count && inst >= 0 && inst < maxInstancesOf (type); }
    constexpr int id() const { return valid() ? (int) type * idStride + inst : 0; }
    constexpr bool operator== (const ModuleRef& o) const { return type == o.type && inst == o.inst; }
    constexpr bool operator!= (const ModuleRef& o) const { return ! (*this == o); }
};

constexpr ModuleRef moduleOfId (int id)
{
    const ModuleRef r { id > 0 && id <= maxModuleId ? (MType) (id / idStride) : MType::none, id > 0 ? id % idStride : 0 };
    return r.valid() ? r : ModuleRef {};
}

// The chain: up to 32 modules in signal order (each at most once).
constexpr int numChainSlots = 32;
struct Chain
{
    std::array<ModuleRef, numChainSlots> slots {};
    int size = 0;

    const ModuleRef* begin() const { return slots.data(); }
    const ModuleRef* end() const { return slots.data() + size; }
    const ModuleRef& operator[] (int i) const { return slots[(size_t) i]; }
    int indexOf (ModuleRef m) const { for (int i = 0; i < size; ++i) if (slots[(size_t) i] == m) return i; return -1; }
    bool contains (ModuleRef m) const { return indexOf (m) >= 0; }
    bool add (ModuleRef m) { if (! m.valid() || contains (m) || size >= numChainSlots) return false; slots[(size_t) size++] = m; return true; }
    bool insert (int index, ModuleRef m);
    void remove (ModuleRef m);
    void move (ModuleRef m, int newIndex);
    int countOf (MType t) const { int n = 0; for (const auto& m : *this) n += m.type == t ? 1 : 0; return n; }
    bool operator== (const Chain& o) const { if (size != o.size) return false; for (int i = 0; i < size; ++i) if (slots[(size_t) i] != o.slots[(size_t) i]) return false; return true; }
    bool operator!= (const Chain& o) const { return ! (*this == o); }
};

struct MTypeInfo
{
    MType type;
    const char* key;           // parameter id prefix of the generated instances
    const char* name;          // shown on the chain cards and in the module browser
    const char* description;   // one line for the module browser
    Category category;
    bool makesStereo;          // may turn the voice into stereo (everything after it runs in stereo)
};
const MTypeInfo& typeInfo (MType);
juce::String categoryName (Category);

// --- Fields of the module types that can be added more than once -------------------------------------
// Instance 1 (for the compressor 1 and 2) keeps its original parameters; the others are generated.
enum EqModField { eqmOn, eqmMix, eqmRole, eqModFields };   // plus the 8 bands (eqParamOf)
enum EqRole { eqManual = 0, eqAiCleanUp, eqAiTone, eqAiFull };
enum CompField { cOn, cStyle, cThr, cRatio, cKnee, cAttack, cRelease, cMakeup, cAutoMakeup, cMix, cScHpf, cRole, cTarget, compFields };
enum CompRole { compManual = 0, compAiPeak, compAiLevel, compAiTarget };
enum MbField { mbOn, mbLowX, mbHighX, mbLThr, mbLRatio, mbLGain, mbMThr, mbMRatio, mbMGain, mbHThr, mbHRatio, mbHGain, mbMix, mbFields };
enum DeessField { dsOn, dsFreq, dsMode, dsThr, dsRange, dsAir, dsMix, dsRole, deessFields };
enum SatField { sOn, sAmount, sMode, sDrive, sTone, sBias, sStageMix, sModeB, sDriveB, sMixB, sDynamics, sPunish, sLowCut, sHighCut,
                sOutput, sAutoGain, sMultiband, sXLow, sXHigh, sBandLow, sBandMid, sBandHigh, sMix, satFields };
enum AirField { aOn, aAmount, aFreq, aMode, aDrive, aMix, airFields };
enum GateField { gOn, gThr, gRange, gAttack, gHold, gRelease, gMix, gateFields };
enum PlosiveField { plOn, plAmount, plFreq, plMix, plosiveFields };
enum ModField { mOn, mAmount, mType, mRate, mDepth, mFeedback, mSync, mDiv, mVoices, mDelay, mWidth, mMix, mHighCut, modFields };
enum DoubleField { dOn, dAmount, dVoices, dSpread, dDelay, dDetune, dTight, dMicroShift, dHaas, dMix, doubleFields };
enum FilterField { fOn, fAmount, fRes, fType, fLfo, fLfoDiv, fEnv, fMix, filterFields };
enum ImagerField { iOn, iStereoize, iMode, iLowWidth, iMidWidth, iHighWidth, iXLow, iXHigh, iMonoBass, iPan, iWidth, iMix, imagerFields };
enum DelayField { dlOn, dlLevel, dlStyle, dlMode, dlPattern, dlFeel, dlSync, dlDivL, dlDivR, dlLink, dlMsL, dlMsR, dlFeedback, dlHp, dlLp,
                  dlDrive, dlWow, dlDiffusion, dlMod, dlPitch, dlSwing, dlFreeze, dlDuck, dlWidth, dlMix, delayFields };
enum ReverbField { rvOn, rvLevel, rvAlgo, rvPreDelay, rvPreSync, rvDecay, rvSize, rvEarly, rvDiffusion, rvDamping, rvBass, rvBassX,
                   rvModRate, rvModDepth, rvLowCut, rvHighCut, rvWidth, rvShimmer, rvGate, rvFreeze, rvDuck, rvMix, reverbFields };

constexpr int pooledFieldsOf (MType t)
{
    switch (t)
    {
        case MType::eq:         return eqModFields;
        case MType::comp:       return compFields;
        case MType::multiband:  return mbFields;
        case MType::deesser:    return deessFields;
        case MType::saturation: return satFields;
        case MType::air:        return airFields;
        case MType::gate:       return gateFields;
        case MType::plosive:    return plosiveFields;
        case MType::modulation: return modFields;
        case MType::doubler:    return doubleFields;
        case MType::filter:     return filterFields;
        case MType::imager:     return imagerFields;
        case MType::delay:      return delayFields;
        case MType::reverb:     return reverbFields;
        default:                return 0;
    }
}
constexpr int legacyInstancesOf (MType t) { return t == MType::comp ? 2 : 1; }
constexpr int pooledParamCount()
{
    int n = 0;
    for (int t = 1; t < numMTypes; ++t)
        if (maxInstancesOf ((MType) t) > legacyInstancesOf ((MType) t))
            n += pooledFieldsOf ((MType) t) * (maxInstancesOf ((MType) t) - legacyInstancesOf ((MType) t));
    return n;
}

// X(name, id, display name, kind, min, max, default, choices, module type, instance)
#define VS_PARAM_LIST(X) \
    X(Bypass,         "bypass",         "Bypass (level-matched)", toggle,    0,     1,     0,     "", none, 0) \
    X(Tracking,       "tracking",       "Tracking Mode",          toggle,    0,     1,     0,     "", none, 0) \
    X(Input,          "input",          "Input",                  decibel,   -24,   24,    0,     "", none, 0) \
    X(Output,         "output",         "Output",                 decibel,   -24,   12,    0,     "", none, 0) \
    X(DryWet,         "dryWet",         "Dry/Wet",                percent,   0,     100,   100,   "", none, 0) \
    X(MClean,         "clean",          "Clean",                  percent,   0,     100,   50,    "", none, 0) \
    X(MDeess,         "deess",          "De-Ess",                 percent,   0,     100,   50,    "", none, 0) \
    X(MCompress,      "compress",       "Compress",               percent,   0,     100,   50,    "", none, 0) \
    X(MBody,          "body",           "Body",                   percent,   0,     100,   50,    "", none, 0) \
    X(MPresence,      "presence",       "Presence",               percent,   0,     100,   50,    "", none, 0) \
    X(MAir,           "air",            "Air",                    percent,   0,     100,   50,    "", none, 0) \
    X(OnTune,         "onTune",         "Tune & Pitch On",        toggle,    0,     1,     1,     "", tune, 0) \
    X(OnEq,           "onEq",           "EQ On",                  toggle,    0,     1,     1,     "", eq, 0) \
    X(OnDeess,        "onDeess",        "De-Esser On",            toggle,    0,     1,     1,     "", deesser, 0) \
    X(OnGrit,         "onGrit",         "Grit On",                toggle,    0,     1,     1,     "", saturation, 0) \
    X(OnDelay,        "onDelay",        "Delay On",               toggle,    0,     1,     1,     "", delay, 0) \
    X(OnReverb,       "onReverb",       "Reverb On",              toggle,    0,     1,     1,     "", reverb, 0) \
    X(OnOutput,       "onOutput",       "Limiter On",             toggle,    0,     1,     1,     "", limiter, 0) \
    X(OnImager,       "onImager",       "Imager On",              toggle,    0,     1,     1,     "", imager, 0) \
    X(Hpf,            "hpf",            "Low Cut",                hertz,     20,    400,   90,    "", cleanEq, 0) \
    X(HpfSlope,       "hpfSlope",       "Low Cut Slope",          choice,    0,     2,     1,     "12 dB/oct|18 dB/oct|24 dB/oct", cleanEq, 0) \
    X(Declick,        "declick",        "De-Click",               percent,   0,     100,   0,     "", declick, 0) \
    X(DeclickSens,    "declickSens",    "De-Click Sensitivity",   percent,   0,     100,   50,    "", declick, 0) \
    X(Denoise,        "denoise",        "Denoise",                percent,   0,     100,   0,     "", denoise, 0) \
    X(DenoiseSens,    "denoiseSens",    "Denoise Sensitivity",    decibel,   -10,   10,    0,     "", denoise, 0) \
    X(DenoiseMode,    "denoiseMode",    "Denoise Mode",           choice,    0,     1,     0,     "Adaptive|Learned", denoise, 0) \
    X(Deroom,         "deroom",         "De-Room",                percent,   0,     100,   0,     "", denoise, 0) \
    X(DeroomTime,     "deroomTime",     "Room Decay",             seconds,   0.2f,  3.0f,  0.6f,  "", denoise, 0) \
    X(Smooth,         "smooth",         "Smooth",                 percent,   0,     100,   0,     "", denoise, 0) \
    X(SmoothSens,     "smoothSens",     "Smooth Sensitivity",     percent,   0,     100,   50,    "", denoise, 0) \
    X(SmoothLow,      "smoothLow",      "Smooth Low",             hertz,     100,   4000,  200,   "", denoise, 0) \
    X(SmoothHigh,     "smoothHigh",     "Smooth High",            hertz,     2000,  20000, 14000, "", denoise, 0) \
    X(SmoothSpeed,    "smoothSpeed",    "Smooth Release",         millis,    10,    500,   80,    "", denoise, 0) \
    X(SmoothAttack,   "smoothAttack",   "Smooth Attack",          millis,    0.5f,  100,   5,     "", denoise, 0) \
    X(SmoothSharp,    "smoothSharp",    "Smooth Sharpness",       percent,   0,     100,   50,    "", denoise, 0) \
    X(SmoothMode,     "smoothMode",     "Smooth Mode",            choice,    0,     1,     0,     "Soft|Hard", denoise, 0) \
    X(Gate,           "gate",           "Gate Threshold",         decibel,   -80,   -20,   -80,   "", gate, 0) \
    X(GateRange,      "gateRange",      "Gate Range",             decibel,   0,     60,    18,    "", gate, 0) \
    X(GateAttack,     "gateAttack",     "Gate Attack",            millis,    0.1f,  50,    2,     "", gate, 0) \
    X(GateHold,       "gateHold",       "Gate Hold",              millis,    0,     500,   60,    "", gate, 0) \
    X(GateRelease,    "gateRelease",    "Gate Release",           millis,    10,    1000,  150,   "", gate, 0) \
    X(Deplosive,      "deplosive",      "De-Plosive",             percent,   0,     100,   40,    "", plosive, 0) \
    X(DeplosiveFreq,  "deplosiveFreq",  "De-Plosive Frequency",   hertz,     50,    250,   90,    "", plosive, 0) \
    X(Breath,         "breath",         "Breath",                 percent,   0,     100,   0,     "", breath, 0) \
    X(BreathSens,     "breathSens",     "Breath Sensitivity",     percent,   0,     100,   50,    "", breath, 0) \
    X(Ride,           "ride",           "Ride",                   percent,   0,     100,   40,    "", ride, 0) \
    X(RideTarget,     "rideTarget",     "Ride Target",            decibel,   -30,   -10,   -20,   "", ride, 0) \
    X(RideSpeed,      "rideSpeed",      "Ride Speed",             millis,    50,    2000,  250,   "", ride, 0) \
    X(MudFreq,        "mudFreq",        "Mud Frequency",          hertz,     120,   500,   250,   "", cleanEq, 0) \
    X(MudAmt,         "mudAmt",         "Mud Cut",                decibel,   0,     12,    3,     "", cleanEq, 0) \
    X(BoxyFreq,       "boxyFreq",       "Boxy Frequency",         hertz,     300,   1000,  550,   "", cleanEq, 0) \
    X(BoxyAmt,        "boxyAmt",        "Boxy Cut",               decibel,   0,     10,    1.5f,  "", cleanEq, 0) \
    X(NasalFreq,      "nasalFreq",      "Nasal Frequency",        hertz,     600,   2500,  1000,  "", cleanEq, 0) \
    X(NasalAmt,       "nasalAmt",       "Nasal Cut",              decibel,   0,     10,    2,     "", cleanEq, 0) \
    X(Tame,           "tame",           "Tame",                   percent,   0,     100,   0,     "", cleanEq, 0) \
    X(TameDepth,      "tameDepth",      "Tame Depth",             decibel,   0,     12,    6,     "", cleanEq, 0) \
    X(TameQ,          "tameQ",          "Tame Q",                 factor,    2,     20,    8.6f,  "", cleanEq, 0) \
    X(Sit,            "sit",            "Sit (Beat Sidechain)",   percent,   0,     100,   0,     "", sit, 0) \
    X(SitLow,         "sitLow",         "Sit Focus From",         hertz,     200,   3000,  700,   "", sit, 0) \
    X(SitHigh,        "sitHigh",        "Sit Focus To",           hertz,     2000,  12000, 6000,  "", sit, 0) \
    X(SitMaxBoost,    "sitMaxBoost",    "Sit Max Boost",          decibel,   0,     8,     4,     "", sit, 0) \
    X(SitSpeed,       "sitSpeed",       "Sit Speed",              millis,    20,    1000,  150,   "", sit, 0) \
    X(Tune,           "tune",           "Tune",                   percent,   0,     100,   0,     "", tune, 0) \
    X(Key,            "key",            "Key",                    choice,    0,     11,    0,     "C|C#|D|D#|E|F|F#|G|G#|A|A#|B", tune, 0) \
    X(Scale,          "scale",          "Scale",                  choice,    0,     7,     0,     "Chromatic|Major|Minor|Harmonic Minor|Major Pentatonic|Minor Pentatonic|Blues|Custom", tune, 0) \
    X(RetuneAuto,     "retuneAuto",     "Retune Auto",            toggle,    0,     1,     1,     "", tune, 0) \
    X(Retune,         "retune",         "Retune Speed",           millis,    0,     400,   50,    "", tune, 0) \
    X(Humanize,       "humanize",       "Humanize",               percent,   0,     100,   0,     "", tune, 0) \
    X(Flex,           "flex",           "Flex",                   percent,   0,     100,   0,     "", tune, 0) \
    X(Vibrato,        "vibrato",        "Vibrato",                percent,   0,     200,   100,   "", tune, 0) \
    X(TuneRef,        "tuneRef",        "Reference A4",           hertz,     430,   450,   440,   "", tune, 0) \
    X(Note0,          "note0",          "Note C",                 toggle,    0,     1,     1,     "", tune, 0) \
    X(Note1,          "note1",          "Note C#",                toggle,    0,     1,     1,     "", tune, 0) \
    X(Note2,          "note2",          "Note D",                 toggle,    0,     1,     1,     "", tune, 0) \
    X(Note3,          "note3",          "Note D#",                toggle,    0,     1,     1,     "", tune, 0) \
    X(Note4,          "note4",          "Note E",                 toggle,    0,     1,     1,     "", tune, 0) \
    X(Note5,          "note5",          "Note F",                 toggle,    0,     1,     1,     "", tune, 0) \
    X(Note6,          "note6",          "Note F#",                toggle,    0,     1,     1,     "", tune, 0) \
    X(Note7,          "note7",          "Note G",                 toggle,    0,     1,     1,     "", tune, 0) \
    X(Note8,          "note8",          "Note G#",                toggle,    0,     1,     1,     "", tune, 0) \
    X(Note9,          "note9",          "Note A",                 toggle,    0,     1,     1,     "", tune, 0) \
    X(Note10,         "note10",         "Note A#",                toggle,    0,     1,     1,     "", tune, 0) \
    X(Note11,         "note11",         "Note B",                 toggle,    0,     1,     1,     "", tune, 0) \
    X(Pitch,          "pitch",          "Pitch",                  semitones, -12,   12,    0,     "", tune, 0) \
    X(Formant,        "formant",        "Formant",                semitones, -7,    7,     0,     "", tune, 0) \
    X(Robot,          "robot",          "Robot",                  toggle,    0,     1,     0,     "", tune, 0) \
    X(Harmony,        "harmony",        "Harmony",                percent,   0,     100,   0,     "", tune, 0) \
    X(HarmonyType,    "harmonyType",    "Harmony Style",          choice,    0,     11,    2,     "Custom|Octave Down|3rd Up|5th Up|3rd + 5th|Octave Up|3rd Down|Oct Down + 5th|Doubles|Octaves|Choir|Whisper", tune, 0) \
    X(HarmonySpread,  "harmonySpread",  "Harmony Spread",         percent,   0,     100,   70,    "", tune, 0) \
    X(HarmonyDetune,  "harmonyDetune",  "Harmony Detune",         cents,     0,     30,    6,     "", tune, 0) \
    X(RobotNote,      "robotNote",      "Robot Note",             choice,    0,     12,    0,     "Key Root|C|C#|D|D#|E|F|F#|G|G#|A|A#|B", tune, 0) \
    X(RobotOctave,    "robotOctave",    "Robot Octave",           choice,    0,     4,     2,     "-2|-1|0|+1|+2", tune, 0) \
    X(Hv1On,          "hv1On",          "Voice 1 On",             toggle,    0,     1,     1,     "", tune, 0) \
    X(Hv1Interval,    "hv1Interval",    "Voice 1 Interval",       choice,    0,     12,    2,     "Unison|2nd Up|3rd Up|4th Up|5th Up|6th Up|Octave Up|2nd Down|3rd Down|4th Down|5th Down|6th Down|Octave Down", tune, 0) \
    X(Hv1Level,       "hv1Level",       "Voice 1 Level",          decibel,   -24,   6,     0,     "", tune, 0) \
    X(Hv1Pan,         "hv1Pan",         "Voice 1 Pan",            bipolar,   -100,  100,   -40,   "", tune, 0) \
    X(Hv1Formant,     "hv1Formant",     "Voice 1 Formant",        semitones, -7,    7,     0,     "", tune, 0) \
    X(Hv1Detune,      "hv1Detune",      "Voice 1 Detune",         cents,     -30,   30,    0,     "", tune, 0) \
    X(Hv1Delay,       "hv1Delay",       "Voice 1 Delay",          millis,    0,     60,    0,     "", tune, 0) \
    X(Hv1Char,        "hv1Char",        "Voice 1 Character",      choice,    0,     3,     0,     "Natural|Soft|Airy|Whisper", tune, 0) \
    X(Hv2On,          "hv2On",          "Voice 2 On",             toggle,    0,     1,     1,     "", tune, 0) \
    X(Hv2Interval,    "hv2Interval",    "Voice 2 Interval",       choice,    0,     12,    4,     "Unison|2nd Up|3rd Up|4th Up|5th Up|6th Up|Octave Up|2nd Down|3rd Down|4th Down|5th Down|6th Down|Octave Down", tune, 0) \
    X(Hv2Level,       "hv2Level",       "Voice 2 Level",          decibel,   -24,   6,     0,     "", tune, 0) \
    X(Hv2Pan,         "hv2Pan",         "Voice 2 Pan",            bipolar,   -100,  100,   40,    "", tune, 0) \
    X(Hv2Formant,     "hv2Formant",     "Voice 2 Formant",        semitones, -7,    7,     0,     "", tune, 0) \
    X(Hv2Detune,      "hv2Detune",      "Voice 2 Detune",         cents,     -30,   30,    0,     "", tune, 0) \
    X(Hv2Delay,       "hv2Delay",       "Voice 2 Delay",          millis,    0,     60,    0,     "", tune, 0) \
    X(Hv2Char,        "hv2Char",        "Voice 2 Character",      choice,    0,     3,     0,     "Natural|Soft|Airy|Whisper", tune, 0) \
    X(Hv3On,          "hv3On",          "Voice 3 On",             toggle,    0,     1,     0,     "", tune, 0) \
    X(Hv3Interval,    "hv3Interval",    "Voice 3 Interval",       choice,    0,     12,    6,     "Unison|2nd Up|3rd Up|4th Up|5th Up|6th Up|Octave Up|2nd Down|3rd Down|4th Down|5th Down|6th Down|Octave Down", tune, 0) \
    X(Hv3Level,       "hv3Level",       "Voice 3 Level",          decibel,   -24,   6,     0,     "", tune, 0) \
    X(Hv3Pan,         "hv3Pan",         "Voice 3 Pan",            bipolar,   -100,  100,   -70,   "", tune, 0) \
    X(Hv3Formant,     "hv3Formant",     "Voice 3 Formant",        semitones, -7,    7,     0,     "", tune, 0) \
    X(Hv3Detune,      "hv3Detune",      "Voice 3 Detune",         cents,     -30,   30,    0,     "", tune, 0) \
    X(Hv3Delay,       "hv3Delay",       "Voice 3 Delay",          millis,    0,     60,    0,     "", tune, 0) \
    X(Hv3Char,        "hv3Char",        "Voice 3 Character",      choice,    0,     3,     0,     "Natural|Soft|Airy|Whisper", tune, 0) \
    X(Hv4On,          "hv4On",          "Voice 4 On",             toggle,    0,     1,     0,     "", tune, 0) \
    X(Hv4Interval,    "hv4Interval",    "Voice 4 Interval",       choice,    0,     12,    0,     "Unison|2nd Up|3rd Up|4th Up|5th Up|6th Up|Octave Up|2nd Down|3rd Down|4th Down|5th Down|6th Down|Octave Down", tune, 0) \
    X(Hv4Level,       "hv4Level",       "Voice 4 Level",          decibel,   -24,   6,     0,     "", tune, 0) \
    X(Hv4Pan,         "hv4Pan",         "Voice 4 Pan",            bipolar,   -100,  100,   70,    "", tune, 0) \
    X(Hv4Formant,     "hv4Formant",     "Voice 4 Formant",        semitones, -7,    7,     0,     "", tune, 0) \
    X(Hv4Detune,      "hv4Detune",      "Voice 4 Detune",         cents,     -30,   30,    0,     "", tune, 0) \
    X(Hv4Delay,       "hv4Delay",       "Voice 4 Delay",          millis,    0,     60,    0,     "", tune, 0) \
    X(Hv4Char,        "hv4Char",        "Voice 4 Character",      choice,    0,     3,     0,     "Natural|Soft|Airy|Whisper", tune, 0) \
    X(ToneBody,       "toneBody",       "Body",                   decibel,   -8,    8,     0,     "", eq, 0) \
    X(TonePresence,   "tonePresence",   "Presence",               decibel,   -8,    8,     0,     "", eq, 0) \
    X(ToneAir,        "toneAir",        "Air",                    decibel,   -8,    8,     0,     "", eq, 0) \
    X(MatchLow,       "matchLow",       "Match Low",              decibel,   -6,    6,     0,     "", eq, 0) \
    X(MatchLowMid,    "matchLowMid",    "Match Low-Mid",          decibel,   -6,    6,     0,     "", eq, 0) \
    X(MatchMid,       "matchMid",       "Match Mid",              decibel,   -6,    6,     0,     "", eq, 0) \
    X(MatchHigh,      "matchHigh",      "Match High",             decibel,   -6,    6,     0,     "", eq, 0) \
    X(DeessFreq,      "deessFreq",      "De-Ess Frequency",       hertz,     2000,  14000, 6500,  "", deesser, 0) \
    X(DeessMode,      "deessMode",      "De-Ess Mode",            choice,    0,     1,     0,     "Split|Wide", deesser, 0) \
    X(DeessThr,       "deessThr",       "De-Ess Threshold",       decibel,   -30,   0,     -7,    "", deesser, 0) \
    X(DeessRange,     "deessRange",     "De-Ess Range",           decibel,   0,     24,    10,    "", deesser, 0) \
    X(AirDeess,       "airDeess",       "Air De-Ess",             percent,   0,     100,   30,    "", deesser, 0) \
    X(C1On,           "c1On",           "Comp 1 On",              toggle,    0,     1,     1,     "", comp, 0) \
    X(C1Style,        "c1Style",        "Comp 1 Style",           choice,    0,     3,     1,     "Clean|FET|Opto|Vari-Mu", comp, 0) \
    X(C1Thr,          "c1Thr",          "Comp 1 Threshold",       decibel,   -40,   0,     -12,   "", comp, 0) \
    X(C1Ratio,        "c1Ratio",        "Comp 1 Ratio",           ratio,     1,     20,    4,     "", comp, 0) \
    X(C1Knee,         "c1Knee",         "Comp 1 Knee",            decibel,   0,     24,    3,     "", comp, 0) \
    X(C1Attack,       "c1Attack",       "Comp 1 Attack",          millis,    0.05f, 100,   0.8f,  "", comp, 0) \
    X(C1Release,      "c1Release",      "Comp 1 Release",         millis,    10,    1500,  80,    "", comp, 0) \
    X(C1Makeup,       "c1Makeup",       "Comp 1 Makeup",          decibel,   -12,   24,    0,     "", comp, 0) \
    X(C1AutoMakeup,   "c1AutoMakeup",   "Comp 1 Auto Makeup",     toggle,    0,     1,     1,     "", comp, 0) \
    X(C1Mix,          "c1Mix",          "Comp 1 Mix",             percent,   0,     100,   100,   "", comp, 0) \
    X(C1ScHpf,        "c1ScHpf",        "Comp 1 Sidechain HPF",   hertz,     20,    400,   80,    "", comp, 0) \
    X(C2On,           "c2On",           "Comp 2 On",              toggle,    0,     1,     1,     "", comp, 1) \
    X(C2Style,        "c2Style",        "Comp 2 Style",           choice,    0,     3,     2,     "Clean|FET|Opto|Vari-Mu", comp, 1) \
    X(C2Thr,          "c2Thr",          "Comp 2 Threshold",       decibel,   -40,   0,     -24,   "", comp, 1) \
    X(C2Ratio,        "c2Ratio",        "Comp 2 Ratio",           ratio,     1,     20,    3,     "", comp, 1) \
    X(C2Knee,         "c2Knee",         "Comp 2 Knee",            decibel,   0,     24,    8,     "", comp, 1) \
    X(C2Attack,       "c2Attack",       "Comp 2 Attack",          millis,    0.05f, 100,   12,    "", comp, 1) \
    X(C2Release,      "c2Release",      "Comp 2 Release",         millis,    10,    1500,  180,   "", comp, 1) \
    X(C2Makeup,       "c2Makeup",       "Comp 2 Makeup",          decibel,   -12,   24,    0,     "", comp, 1) \
    X(C2AutoMakeup,   "c2AutoMakeup",   "Comp 2 Auto Makeup",     toggle,    0,     1,     1,     "", comp, 1) \
    X(C2Mix,          "c2Mix",          "Comp 2 Mix",             percent,   0,     100,   100,   "", comp, 1) \
    X(C2ScHpf,        "c2ScHpf",        "Comp 2 Sidechain HPF",   hertz,     20,    400,   80,    "", comp, 1) \
    X(MbOn,           "mbOn",           "Multiband On",           toggle,    0,     1,     0,     "", multiband, 0) \
    X(MbLowX,         "mbLowX",         "Multiband Low X-Over",   hertz,     80,    1000,  250,   "", multiband, 0) \
    X(MbHighX,        "mbHighX",        "Multiband High X-Over",  hertz,     1000,  12000, 3500,  "", multiband, 0) \
    X(MbLThr,         "mbLThr",         "Low Threshold",          decibel,   -40,   0,     -20,   "", multiband, 0) \
    X(MbLRatio,       "mbLRatio",       "Low Ratio",              ratio,     1,     10,    2,     "", multiband, 0) \
    X(MbLGain,        "mbLGain",        "Low Gain",               decibel,   -12,   12,    0,     "", multiband, 0) \
    X(MbMThr,         "mbMThr",         "Mid Threshold",          decibel,   -40,   0,     -20,   "", multiband, 0) \
    X(MbMRatio,       "mbMRatio",       "Mid Ratio",              ratio,     1,     10,    2,     "", multiband, 0) \
    X(MbMGain,        "mbMGain",        "Mid Gain",               decibel,   -12,   12,    0,     "", multiband, 0) \
    X(MbHThr,         "mbHThr",         "High Threshold",         decibel,   -40,   0,     -20,   "", multiband, 0) \
    X(MbHRatio,       "mbHRatio",       "High Ratio",             ratio,     1,     10,    2,     "", multiband, 0) \
    X(MbHGain,        "mbHGain",        "High Gain",              decibel,   -12,   12,    0,     "", multiband, 0) \
    X(LimCeiling,     "limCeiling",     "Limiter Ceiling",        decibel,   -12,   0,     -1,    "", limiter, 0) \
    X(LimTruePeak,    "limTruePeak",    "True Peak",              toggle,    0,     1,     1,     "", limiter, 0) \
    X(LufsTarget,     "lufsTarget",     "LUFS Target",            decibel,   -30,   -6,    -16,   "", none, 0) \
    X(LimDrive,       "limDrive",       "Limiter Drive",          decibel,   0,     18,    0,     "", limiter, 0) \
    X(LimRelease,     "limRelease",     "Limiter Release",        millis,    1,     1000,  60,    "", limiter, 0) \
    X(LimAutoRelease, "limAutoRelease", "Limiter Auto Release",   toggle,    0,     1,     1,     "", limiter, 0) \
    X(LimLookahead,   "limLookahead",   "Limiter Lookahead",      millis,    0.1f,  5,     1.5f,  "", limiter, 0) \
    X(LimStyle,       "limStyle",       "Limiter Style",          choice,    0,     4,     0,     "Modern|Transparent|Punchy|Aggressive|Safe", limiter, 0) \
    X(LimLink,        "limLink",        "Limiter Stereo Link",    percent,   0,     100,   100,   "", limiter, 0) \
    X(Grit,           "grit",           "Grit",                   percent,   0,     100,   0,     "", saturation, 0) \
    X(GritMode,       "gritMode",       "Grit Character",         choice,    0,     13,    0,     "Tape|Tube|Transformer|Console|Overdrive|Distortion|Amp|Fuzz|Rectify|Wavefold|Bitcrush|Downsample|Phone|Megaphone", saturation, 0) \
    X(GritDrive,      "gritDrive",      "Grit Drive",             decibel,   0,     40,    12,    "", saturation, 0) \
    X(GritTone,       "gritTone",       "Grit Tone",              bipolar,   -100,  100,   0,     "", saturation, 0) \
    X(GritBias,       "gritBias",       "Grit Bias",              percent,   0,     100,   0,     "", saturation, 0) \
    X(GritMix,        "gritMix",        "Grit Mix",               percent,   0,     100,   100,   "", saturation, 0) \
    X(GritModeB,      "gritModeB",      "Grit Stage 2",           choice,    0,     14,    0,     "Off|Tape|Tube|Transformer|Console|Overdrive|Distortion|Amp|Fuzz|Rectify|Wavefold|Bitcrush|Downsample|Phone|Megaphone", saturation, 0) \
    X(GritDriveB,     "gritDriveB",     "Stage 2 Drive",          decibel,   0,     40,    8,     "", saturation, 0) \
    X(GritMixB,       "gritMixB",       "Stage 2 Mix",            percent,   0,     100,   50,    "", saturation, 0) \
    X(GritDynamics,   "gritDynamics",   "Grit Dynamics",          bipolar,   -100,  100,   0,     "", saturation, 0) \
    X(GritPunish,     "gritPunish",     "Punish",                 toggle,    0,     1,     0,     "", saturation, 0) \
    X(GritLowCut,     "gritLowCut",     "Grit Low Cut",           hertz,     20,    1000,  20,    "", saturation, 0) \
    X(GritHighCut,    "gritHighCut",    "Grit High Cut",          hertz,     1000,  20000, 20000, "", saturation, 0) \
    X(GritOutput,     "gritOutput",     "Grit Output",            decibel,   -12,   12,    0,     "", saturation, 0) \
    X(GritAutoGain,   "gritAutoGain",   "Grit Auto Gain",         toggle,    0,     1,     1,     "", saturation, 0) \
    X(GritMultiband,  "gritMultiband",  "Grit Multiband",         toggle,    0,     1,     0,     "", saturation, 0) \
    X(GritXLow,       "gritXLow",       "Grit Low X-Over",        hertz,     80,    1000,  250,   "", saturation, 0) \
    X(GritXHigh,      "gritXHigh",      "Grit High X-Over",       hertz,     1000,  10000, 3000,  "", saturation, 0) \
    X(GritBandLow,    "gritBandLow",    "Grit Low Band",          percent,   0,     200,   100,   "", saturation, 0) \
    X(GritBandMid,    "gritBandMid",    "Grit Mid Band",          percent,   0,     200,   100,   "", saturation, 0) \
    X(GritBandHigh,   "gritBandHigh",   "Grit High Band",         percent,   0,     200,   100,   "", saturation, 0) \
    X(Exciter,        "exciter",        "Exciter",                percent,   0,     100,   0,     "", air, 0) \
    X(ExciterFreq,    "exciterFreq",    "Exciter Frequency",      hertz,     1000,  12000, 4000,  "", air, 0) \
    X(ExciterMode,    "exciterMode",    "Exciter Character",      choice,    0,     2,     0,     "Tube|Tape|Bright", air, 0) \
    X(ExciterDrive,   "exciterDrive",   "Exciter Harmonics",      percent,   0,     100,   50,    "", air, 0) \
    X(Double,         "double",         "Double",                 percent,   0,     100,   0,     "", doubler, 0) \
    X(DoubleVoices,   "doubleVoices",   "Double Voices",          choice,    0,     1,     0,     "2|4", doubler, 0) \
    X(DoubleSpread,   "doubleSpread",   "Double Spread",          percent,   0,     100,   100,   "", doubler, 0) \
    X(DoubleDelay,    "doubleDelay",    "Double Delay",           millis,    5,     40,    16,    "", doubler, 0) \
    X(DoubleDetune,   "doubleDetune",   "Double Detune",          cents,     0,     25,    8,     "", doubler, 0) \
    X(DoubleTight,    "doubleTight",    "Double Tightness",       percent,   0,     100,   50,    "", doubler, 0) \
    X(MicroShift,     "microshift",     "Micro Shift",            percent,   0,     100,   0,     "", doubler, 0) \
    X(Haas,           "haas",           "Haas",                   millis,    0,     30,    0,     "", doubler, 0) \
    X(Width,          "width",          "Width",                  percent,   0,     200,   100,   "", imager, 0) \
    X(Mod,            "mod",            "Mod",                    percent,   0,     100,   0,     "", modulation, 0) \
    X(ModType,        "modType",        "Mod Type",               choice,    0,     2,     0,     "Chorus|Flanger|Phaser", modulation, 0) \
    X(ModRate,        "modRate",        "Mod Rate",               hertz,     0.05f, 10,    0.6f,  "", modulation, 0) \
    X(ModDepth,       "modDepth",       "Mod Depth",              percent,   0,     100,   50,    "", modulation, 0) \
    X(ModFeedback,    "modFeedback",    "Mod Feedback",           percent,   0,     95,    30,    "", modulation, 0) \
    X(ModSync,        "modSync",        "Mod Sync",               toggle,    0,     1,     0,     "", modulation, 0) \
    X(ModDiv,         "modDiv",         "Mod Rate (Sync)",        choice,    0,     5,     2,     "2 Bars|1 Bar|1/2|1/4|1/8|1/16", modulation, 0) \
    X(ModVoices,      "modVoices",      "Chorus Voices",          choice,    0,     5,     1,     "1|2|3|4|5|6", modulation, 0) \
    X(ModDelay,       "modDelay",       "Chorus Delay",           millis,    2,     40,    16,    "", modulation, 0) \
    X(ModWidth,       "modWidth",       "Mod Width",              percent,   0,     100,   100,   "", modulation, 0) \
    X(ModMix,         "modMix",         "Mod Mix",                percent,   0,     100,   100,   "", modulation, 0) \
    X(ModHighCut,     "modHighCut",     "Mod High Cut",           hertz,     1000,  20000, 12000, "", modulation, 0) \
    X(Fan,            "fan",            "Fan",                    percent,   0,     100,   0,     "", fan, 0) \
    X(FanSpeed,       "fanSpeed",       "Fan Speed",              hertz,     0.5f,  40,    12,    "", fan, 0) \
    X(FanSync,        "fanSync",        "Fan Sync",               toggle,    0,     1,     0,     "", fan, 0) \
    X(FanDiv,         "fanDiv",         "Fan Rate",               choice,    0,     4,     2,     "1/4|1/8|1/16|1/32|1/64", fan, 0) \
    X(FanShape,       "fanShape",       "Fan Blades",             percent,   0,     100,   50,    "", fan, 0) \
    X(FanWobble,      "fanWobble",      "Fan Wobble",             percent,   0,     100,   40,    "", fan, 0) \
    X(FanInertia,     "fanInertia",     "Fan Spin (Inertia)",     seconds,   0,     5,     0.5f,  "", fan, 0) \
    X(FanStereo,      "fanStereo",      "Fan Stereo",             percent,   0,     100,   30,    "", fan, 0) \
    X(Stutter,        "stutter",        "Stutter",                percent,   0,     100,   0,     "", stutter, 0) \
    X(StutterRate,    "stutterRate",    "Stutter Rate",           choice,    0,     3,     2,     "1/4|1/8|1/16|1/32", stutter, 0) \
    X(StutterMode,    "stutterMode",    "Stutter Mode",           choice,    0,     2,     0,     "Repeat|Gate|Reverse", stutter, 0) \
    X(StutterMix,     "stutterMix",     "Stutter Mix",            percent,   0,     100,   100,   "", stutter, 0) \
    X(StutterVar,     "stutterVar",     "Stutter Variation",      percent,   0,     100,   0,     "", stutter, 0) \
    X(Filter,         "filter",         "Filter",                 bipolar,   -100,  100,   0,     "", filter, 0) \
    X(FilterRes,      "filterRes",      "Filter Resonance",       percent,   0,     100,   30,    "", filter, 0) \
    X(FilterType,     "filterType",     "Filter Type",            choice,    0,     3,     0,     "Sweep|Low Pass|High Pass|Band Pass", filter, 0) \
    X(FilterLfo,      "filterLfo",      "Filter LFO Depth",       percent,   0,     100,   0,     "", filter, 0) \
    X(FilterLfoDiv,   "filterLfoDiv",   "Filter LFO Rate",        choice,    0,     4,     2,     "1 Bar|1/2|1/4|1/8|1/16", filter, 0) \
    X(FilterEnv,      "filterEnv",      "Filter Auto-Wah",        percent,   0,     100,   0,     "", filter, 0) \
    X(Echo,           "echo",           "Echo",                   percent,   0,     100,   0,     "", delay, 0) \
    X(DelayStyle,     "delayStyle",     "Delay Style",            choice,    0,     3,     1,     "Digital|Tape|Analog|Lo-Fi", delay, 0) \
    X(DelayMode,      "delayMode",      "Delay Mode",             choice,    0,     4,     2,     "Mono|Stereo|Ping-Pong|Reverse|Rhythm", delay, 0) \
    X(DelayPattern,   "delayPattern",   "Rhythm Pattern",         choice,    0,     4,     0,     "Gallop|Triplet Bounce|Syncopated|Stutter Taps|Cascade", delay, 0) \
    X(DelayFeel,      "delayFeel",      "Delay Feel",             msBipolar, -30,   30,    0,     "", delay, 0) \
    X(DelaySync,      "delaySync",      "Delay Sync",             toggle,    0,     1,     1,     "", delay, 0) \
    X(DelayDivL,      "delayDivL",      "Delay Time L",           choice,    0,     12,    6,     "1/32|1/16 T|1/16|1/16 D|1/8 T|1/8|1/8 D|1/4 T|1/4|1/4 D|1/2|1/2 D|1 Bar", delay, 0) \
    X(DelayDivR,      "delayDivR",      "Delay Time R",           choice,    0,     12,    8,     "1/32|1/16 T|1/16|1/16 D|1/8 T|1/8|1/8 D|1/4 T|1/4|1/4 D|1/2|1/2 D|1 Bar", delay, 0) \
    X(DelayLink,      "delayLink",      "Delay Link L/R",         toggle,    0,     1,     0,     "", delay, 0) \
    X(DelayMsL,       "delayMsL",       "Delay Time L (ms)",      millis,    1,     2000,  250,   "", delay, 0) \
    X(DelayMsR,       "delayMsR",       "Delay Time R (ms)",      millis,    1,     2000,  375,   "", delay, 0) \
    X(DelayFeedback,  "delayFeedback",  "Delay Feedback",         percent,   0,     100,   35,    "", delay, 0) \
    X(DelayHp,        "delayHp",        "Delay Low Cut",          hertz,     20,    2000,  300,   "", delay, 0) \
    X(DelayLp,        "delayLp",        "Delay High Cut",         hertz,     1000,  20000, 6000,  "", delay, 0) \
    X(DelayDrive,     "delayDrive",     "Delay Drive",            percent,   0,     100,   10,    "", delay, 0) \
    X(DelayWow,       "delayWow",       "Delay Wow & Flutter",    percent,   0,     100,   15,    "", delay, 0) \
    X(DelayDiffusion, "delayDiffusion", "Delay Diffusion",        percent,   0,     100,   0,     "", delay, 0) \
    X(DelayMod,       "delayMod",       "Delay Modulation",       percent,   0,     100,   10,    "", delay, 0) \
    X(DelayPitch,     "delayPitch",     "Delay Pitch",            semitones, -12,   12,    0,     "", delay, 0) \
    X(DelaySwing,     "delaySwing",     "Delay Swing",            percent,   0,     100,   0,     "", delay, 0) \
    X(DelayFreeze,    "delayFreeze",    "Delay Freeze",           toggle,    0,     1,     0,     "", delay, 0) \
    X(DelayDuck,      "delayDuck",      "Delay Ducking",          percent,   0,     100,   50,    "", delay, 0) \
    X(DelayWidth,     "delayWidth",     "Delay Width",            percent,   0,     100,   100,   "", delay, 0) \
    X(Space,          "space",          "Space",                  percent,   0,     100,   20,    "", reverb, 0) \
    X(RevAlgo,        "revAlgo",        "Reverb Type",            choice,    0,     7,     0,     "Plate|Room|Hall|Chamber|Ambience|Shimmer|Gated|Reverse", reverb, 0) \
    X(RevPreDelay,    "revPreDelay",    "Pre-Delay",              millis,    0,     250,   40,    "", reverb, 0) \
    X(RevPreSync,     "revPreSync",     "Pre-Delay Sync",         toggle,    0,     1,     0,     "", reverb, 0) \
    X(RevDecay,       "revDecay",       "Decay",                  seconds,   0.1f,  20,    1.6f,  "", reverb, 0) \
    X(RevSize,        "revSize",        "Size",                   percent,   0,     100,   60,    "", reverb, 0) \
    X(RevEarly,       "revEarly",       "Early Reflections",      percent,   0,     100,   30,    "", reverb, 0) \
    X(RevDiffusion,   "revDiffusion",   "Diffusion",              percent,   0,     100,   70,    "", reverb, 0) \
    X(RevDamping,     "revDamping",     "Damping",                percent,   0,     100,   50,    "", reverb, 0) \
    X(RevBass,        "revBass",        "Bass Multiply",          factor,    0.5f,  2.0f,  1.0f,  "", reverb, 0) \
    X(RevBassX,       "revBassX",       "Bass Crossover",         hertz,     100,   1000,  300,   "", reverb, 0) \
    X(RevModRate,     "revModRate",     "Reverb Mod Rate",        hertz,     0.1f,  5,     0.7f,  "", reverb, 0) \
    X(RevModDepth,    "revModDepth",    "Reverb Mod Depth",       percent,   0,     100,   30,    "", reverb, 0) \
    X(RevLowCut,      "revLowCut",      "Reverb Low Cut",         hertz,     20,    1000,  300,   "", reverb, 0) \
    X(RevHighCut,     "revHighCut",     "Reverb High Cut",        hertz,     1000,  20000, 9000,  "", reverb, 0) \
    X(RevWidth,       "revWidth",       "Reverb Width",           percent,   0,     100,   100,   "", reverb, 0) \
    X(RevShimmer,     "revShimmer",     "Shimmer Pitch",          semitones, -12,   12,    12,    "", reverb, 0) \
    X(RevGate,        "revGate",        "Gate Time",              millis,    50,    1000,  300,   "", reverb, 0) \
    X(RevFreeze,      "revFreeze",      "Reverb Freeze",          toggle,    0,     1,     0,     "", reverb, 0) \
    X(RevDuck,        "revDuck",        "Reverb Ducking",         percent,   0,     100,   50,    "", reverb, 0) \
    X(Reverse,        "reverse",        "Reverse Swell",          percent,   0,     100,   0,     "", reverse, 0) \
    X(ReverseLength,  "reverseLength",  "Reverse Length",         choice,    0,     3,     1,     "1/4|1/2|1 Bar|2 Bars", reverse, 0) \
    X(ReverseDecay,   "reverseDecay",   "Reverse Decay",          seconds,   0.5f,  8,     2.5f,  "", reverse, 0) \
    X(Stereoize,      "stereoize",      "Stereoize",              percent,   0,     100,   0,     "", imager, 0) \
    X(StereoizeMode,  "stereoizeMode",  "Stereoize Mode",         choice,    0,     2,     0,     "Natural|Wide|Haas", imager, 0) \
    X(ImgLowWidth,    "imgLowWidth",    "Low Width",              percent,   0,     200,   100,   "", imager, 0) \
    X(ImgMidWidth,    "imgMidWidth",    "Mid Width",              percent,   0,     200,   100,   "", imager, 0) \
    X(ImgHighWidth,   "imgHighWidth",   "High Width",             percent,   0,     200,   100,   "", imager, 0) \
    X(ImgXLow,        "imgXLow",        "Imager Low X-Over",      hertz,     80,    1000,  300,   "", imager, 0) \
    X(ImgXHigh,       "imgXHigh",       "Imager High X-Over",     hertz,     1000,  12000, 4000,  "", imager, 0) \
    X(ImgMonoBass,    "imgMonoBass",    "Mono Bass",              hertz,     20,    400,   120,   "", imager, 0) \
    X(ImgPan,         "imgPan",         "Pan",                    bipolar,   -100,  100,   0,     "", imager, 0) \
    X(OnAir,          "onAir",          "Air On",                 toggle,    0,     1,     1,     "", air, 0) \
    X(EqSolo,         "eqSolo",         "EQ Band Solo",           index,     0,     64,    0,     "", none, 0) \
    X(ListenModule,   "listenModule",   "Listen (Module Delta)",  index,     0,     415,   0,     "", none, 0) \
    X(CleanEqOn,      "cleanEqOn",      "Clean EQ On",            toggle,    0,     1,     1,     "", cleanEq, 0) \
    X(CleanEqMix,     "cleanEqMix",     "Clean EQ Mix",           percent,   0,     100,   100,   "", cleanEq, 0) \
    X(DeclickOn,      "declickOn",      "De-Click On",            toggle,    0,     1,     1,     "", declick, 0) \
    X(DeclickMix,     "declickMix",     "De-Click Mix",           percent,   0,     100,   100,   "", declick, 0) \
    X(DenoiseOn,      "denoiseOn",      "Denoise On",             toggle,    0,     1,     1,     "", denoise, 0) \
    X(DenoiseMix,     "denoiseMix",     "Denoise Mix",            percent,   0,     100,   100,   "", denoise, 0) \
    X(GateOn,         "gateOn",         "Gate On",                toggle,    0,     1,     1,     "", gate, 0) \
    X(GateMix,        "gateMix",        "Gate Mix",               percent,   0,     100,   100,   "", gate, 0) \
    X(PlosiveOn,      "plosiveOn",      "De-Plosive On",          toggle,    0,     1,     1,     "", plosive, 0) \
    X(PlosiveMix,     "plosiveMix",     "De-Plosive Mix",         percent,   0,     100,   100,   "", plosive, 0) \
    X(BreathOn,       "breathOn",       "De-Breath On",           toggle,    0,     1,     1,     "", breath, 0) \
    X(BreathMix,      "breathMix",      "De-Breath Mix",          percent,   0,     100,   100,   "", breath, 0) \
    X(RideOn,         "rideOn",         "Ride On",                toggle,    0,     1,     1,     "", ride, 0) \
    X(RideMix,        "rideMix",        "Ride Mix",               percent,   0,     100,   100,   "", ride, 0) \
    X(TuneMix,        "tuneMix",        "Tune Mix",               percent,   0,     100,   100,   "", tune, 0) \
    X(Eq1Mix,         "eq1Mix",         "EQ 1 Mix",               percent,   0,     100,   100,   "", eq, 0) \
    X(Eq1Role,        "eq1Role",        "EQ 1 AI Role",           choice,    0,     3,     3,     "Manual|AI Clean-Up|AI Tone|AI Full", eq, 0) \
    X(C1Role,         "c1Role",         "Comp 1 AI Role",         choice,    0,     3,     1,     "Manual|AI Peak|AI Level|AI Target", comp, 0) \
    X(C1Target,       "c1Target",       "Comp 1 AI Target",       decibel,   0,     20,    4,     "", comp, 0) \
    X(C2Role,         "c2Role",         "Comp 2 AI Role",         choice,    0,     3,     2,     "Manual|AI Peak|AI Level|AI Target", comp, 1) \
    X(C2Target,       "c2Target",       "Comp 2 AI Target",       decibel,   0,     20,    4,     "", comp, 1) \
    X(MbMix,          "mbMix",          "Multiband Mix",          percent,   0,     100,   100,   "", multiband, 0) \
    X(Deess1Mix,      "deess1Mix",      "De-Esser 1 Mix",         percent,   0,     100,   100,   "", deesser, 0) \
    X(Deess1Role,     "deess1Role",     "De-Esser 1 AI Role",     choice,    0,     1,     1,     "Manual|AI", deesser, 0) \
    X(Sat1Mix,        "sat1Mix",        "Saturation 1 Mix",       percent,   0,     100,   100,   "", saturation, 0) \
    X(Air1Mix,        "air1Mix",        "Air 1 Mix",              percent,   0,     100,   100,   "", air, 0) \
    X(ModOn,          "modOn",          "Modulation On",          toggle,    0,     1,     1,     "", modulation, 0) \
    X(DoubleOn,       "doubleOn",       "Doubler On",             toggle,    0,     1,     1,     "", doubler, 0) \
    X(DoubleMix,      "doubleMix",      "Doubler Mix",            percent,   0,     100,   100,   "", doubler, 0) \
    X(FanOn,          "fanOn",          "Fan On",                 toggle,    0,     1,     1,     "", fan, 0) \
    X(FanMix,         "fanMix",         "Fan Mix",                percent,   0,     100,   100,   "", fan, 0) \
    X(StutterOn,      "stutterOn",      "Stutter On",             toggle,    0,     1,     1,     "", stutter, 0) \
    X(FilterOn,       "filterOn",       "Filter On",              toggle,    0,     1,     1,     "", filter, 0) \
    X(FilterMix,      "filterMix",      "Filter Mix",             percent,   0,     100,   100,   "", filter, 0) \
    X(ImagerMix,      "imagerMix",      "Imager Mix",             percent,   0,     100,   100,   "", imager, 0) \
    X(SitOn,          "sitOn",          "Sit On",                 toggle,    0,     1,     1,     "", sit, 0) \
    X(SitMix,         "sitMix",         "Sit Mix",                percent,   0,     100,   100,   "", sit, 0) \
    X(DelayMix,       "delayMix",       "Delay Mix",              percent,   0,     100,   100,   "", delay, 0) \
    X(ReverbMix,      "reverbMix",      "Reverb Mix",             percent,   0,     100,   100,   "", reverb, 0) \
    X(ReverseOn,      "reverseOn",      "Reverse On",             toggle,    0,     1,     1,     "", reverse, 0) \
    X(ReverseMix,     "reverseMix",     "Reverse Mix",            percent,   0,     100,   100,   "", reverse, 0) \
    X(LimiterMix,     "limiterMix",     "Limiter Mix",            percent,   0,     100,   100,   "", limiter, 0) \
    X(Chain1,         "chain1",         "Chain Slot 1",           index,     0,     415,   0,     "", none, 0) \
    X(Chain2,         "chain2",         "Chain Slot 2",           index,     0,     415,   0,     "", none, 0) \
    X(Chain3,         "chain3",         "Chain Slot 3",           index,     0,     415,   0,     "", none, 0) \
    X(Chain4,         "chain4",         "Chain Slot 4",           index,     0,     415,   0,     "", none, 0) \
    X(Chain5,         "chain5",         "Chain Slot 5",           index,     0,     415,   0,     "", none, 0) \
    X(Chain6,         "chain6",         "Chain Slot 6",           index,     0,     415,   0,     "", none, 0) \
    X(Chain7,         "chain7",         "Chain Slot 7",           index,     0,     415,   0,     "", none, 0) \
    X(Chain8,         "chain8",         "Chain Slot 8",           index,     0,     415,   0,     "", none, 0) \
    X(Chain9,         "chain9",         "Chain Slot 9",           index,     0,     415,   0,     "", none, 0) \
    X(Chain10,        "chain10",        "Chain Slot 10",          index,     0,     415,   0,     "", none, 0) \
    X(Chain11,        "chain11",        "Chain Slot 11",          index,     0,     415,   0,     "", none, 0) \
    X(Chain12,        "chain12",        "Chain Slot 12",          index,     0,     415,   0,     "", none, 0) \
    X(Chain13,        "chain13",        "Chain Slot 13",          index,     0,     415,   0,     "", none, 0) \
    X(Chain14,        "chain14",        "Chain Slot 14",          index,     0,     415,   0,     "", none, 0) \
    X(Chain15,        "chain15",        "Chain Slot 15",          index,     0,     415,   0,     "", none, 0) \
    X(Chain16,        "chain16",        "Chain Slot 16",          index,     0,     415,   0,     "", none, 0) \
    X(Chain17,        "chain17",        "Chain Slot 17",          index,     0,     415,   0,     "", none, 0) \
    X(Chain18,        "chain18",        "Chain Slot 18",          index,     0,     415,   0,     "", none, 0) \
    X(Chain19,        "chain19",        "Chain Slot 19",          index,     0,     415,   0,     "", none, 0) \
    X(Chain20,        "chain20",        "Chain Slot 20",          index,     0,     415,   0,     "", none, 0) \
    X(Chain21,        "chain21",        "Chain Slot 21",          index,     0,     415,   0,     "", none, 0) \
    X(Chain22,        "chain22",        "Chain Slot 22",          index,     0,     415,   0,     "", none, 0) \
    X(Chain23,        "chain23",        "Chain Slot 23",          index,     0,     415,   0,     "", none, 0) \
    X(Chain24,        "chain24",        "Chain Slot 24",          index,     0,     415,   0,     "", none, 0) \
    X(Chain25,        "chain25",        "Chain Slot 25",          index,     0,     415,   0,     "", none, 0) \
    X(Chain26,        "chain26",        "Chain Slot 26",          index,     0,     415,   0,     "", none, 0) \
    X(Chain27,        "chain27",        "Chain Slot 27",          index,     0,     415,   0,     "", none, 0) \
    X(Chain28,        "chain28",        "Chain Slot 28",          index,     0,     415,   0,     "", none, 0) \
    X(Chain29,        "chain29",        "Chain Slot 29",          index,     0,     415,   0,     "", none, 0) \
    X(Chain30,        "chain30",        "Chain Slot 30",          index,     0,     415,   0,     "", none, 0) \
    X(Chain31,        "chain31",        "Chain Slot 31",          index,     0,     415,   0,     "", none, 0) \
    X(Chain32,        "chain32",        "Chain Slot 32",          index,     0,     415,   0,     "", none, 0)
// Parameter indices: the list, the EQ bands of the 8 EQs, then the generated module instances.
constexpr int numEqBands = 8;
constexpr int numEqInstances = maxInstancesOf (MType::eq);
enum EqField { eqOn = 0, eqType, eqFreq, eqGain, eqQ, eqSlope, eqDyn, eqThr, eqRange, eqFollow, eqHarmonic, eqFields };

enum Param : int
{
#define VS_ENUM(name, ...) p##name,
    VS_PARAM_LIST (VS_ENUM)
#undef VS_ENUM
    pEqFirst,
    pEqLast = pEqFirst + numEqInstances * numEqBands * eqFields - 1,
    pPoolFirst,
    numParams = pPoolFirst + pooledParamCount()
};
enum EqType { bell = 0, lowShelf, highShelf, lowCut, highCut, notch, bandPass, tilt };

constexpr int eqParam (int band, int field) { return pEqFirst + band * eqFields + field; }   // EQ 1
constexpr int eqParamOf (int instance, int band, int field) { return pEqFirst + (instance * numEqBands + band) * eqFields + field; }

// The parameter of a field of a module instance (fields: the enums above).
int modParam (MType, int inst, int field);
inline int modParam (ModuleRef m, int field) { return modParam (m.type, m.inst, field); }
int onParamOf (ModuleRef);
int mixParamOf (ModuleRef);
int roleParamOf (ModuleRef);            // -1: the module has no AI role
const std::vector<int>& paramsOf (ModuleRef);   // every parameter of the instance (EQ: with its bands)

struct ParamInfo
{
    juce::String id, name;
    Kind kind;
    float min, max, def;
    juce::StringArray choices;
    MType type = MType::none;   // none: a global parameter
    int inst = 0;
};

const std::vector<ParamInfo>& paramTable();
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
juce::String formatValue (const ParamInfo&, float value);

// Plain parameter values, indexed by Param.
using Values = std::array<float, numParams>;
Values defaultValues();

// The chain stored in the values (the "chain" slots; empty slots, invalid ids and repeats are skipped).
Chain chainOf (const Values&);
void setChain (Values&, const Chain&);
juce::String chainName (const Chain&);                    // "Clean EQ > Tune > EQ > ..."
Chain standardChain();                                    // the chain of a new plugin

// "EQ", or "EQ 2" when there are several EQs in the chain (numbered in chain order).
juce::String moduleName (ModuleRef, const Chain&);
// Fitted by the AI (the modules it sets up from the voice analysis, and those with an AI role).
bool isAiModule (ModuleRef, const Values&);

// Beats per delay division (see DelayDivL choices).
double delayDivisionBeats (int index);
} // namespace vs
