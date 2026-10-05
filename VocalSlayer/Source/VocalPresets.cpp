#include "VocalPresets.h"

namespace vs
{
namespace
{
// Compact style recipe (the Simple-mode view of a preset).
// gritMode: 0 Tape, 1 Tube, 2 Drive, 3 Fuzz, 4 Crush, 5 Phone
// echoTime: 0 Slap, 1 1/8, 2 1/8 dotted, 3 1/4, 4 1/4 dotted, 5 1/2
// reverbType: 0 Room, 1 Plate, 2 Hall
struct Mix
{
    double tune, clean, deess, compress, body, presence, air, grit, gritMode, dbl, echo, echoTime, space, reverbType, duck, eqLow, eqMid, eqHigh;
};

// harmonyType: 0 Oct Down, 1 3rd Up, 2 5th Up, 3 3rd+5th, 4 Oct Up, 5 3rd Down, 6 Oct Down+5th
// modType: 0 Chorus, 1 Flanger, 2 Phaser; stutterRate: 0 1/4, 1 1/8, 2 1/16, 3 1/32
struct Creative
{
    double pitch = 0, formant = 0, harmony = 0, harmonyType = 1, robot = 0, mod = 0, modType = 0, stutter = 0, stutterRate = 2, filter = 0, reverse = 0;
};

struct Row { const char* name; const char* category; Mix mix; Creative fx; ParamValues extra; };

// Turns a recipe into Pro parameter values.
ParamValues expand (const Row& r)
{
    const auto& m = r.mix;
    const auto& c = r.fx;
    ParamValues v {
        { "tune", m.tune }, { "clean", m.clean }, { "deess", m.deess }, { "compress", m.compress },
        { "body", m.body }, { "presence", m.presence }, { "air", m.air },
        { "grit", m.grit }, { "double", m.dbl }, { "echo", m.echo }, { "space", m.space },
        { "delayDuck", m.duck }, { "revDuck", m.duck },
        { "pitch", c.pitch }, { "formant", c.formant }, { "harmony", c.harmony }, { "harmonyType", c.harmonyType + 1 },   // +1: index 0 is Custom
        { "robot", c.robot }, { "mod", c.mod }, { "modType", c.modType }, { "stutter", c.stutter },
        { "stutterRate", c.stutterRate }, { "filter", c.filter }, { "reverse", c.reverse },
    };

    static constexpr int gritChars[] = { 0, 1, 4, 7, 10, 12 };   // Tape, Tube, Overdrive, Fuzz, Bitcrush, Phone
    v.push_back ({ "gritMode", gritChars[juce::jlimit (0, 5, (int) m.gritMode)] });

    const int et = juce::jlimit (0, 5, (int) m.echoTime);
    if (et == 0)   // slapback: one short tape repeat
    {
        for (auto p : { std::pair<const char*, double> { "delaySync", 0 }, { "delayMsL", 95 }, { "delayMsR", 95 }, { "delayMode", 0 },
                        { "delayFeedback", 10 }, { "delayStyle", 1 } })
            v.push_back ({ p.first, p.second });
    }
    else
    {
        static constexpr int divs[] = { 0, 5, 6, 8, 9, 10 };
        v.push_back ({ "delaySync", 1 });
        v.push_back ({ "delayDivL", divs[et] });
        v.push_back ({ "delayDivR", divs[et] });
        v.push_back ({ "delayLink", 1 });
    }

    static constexpr int algos[] = { 1, 0, 2 };           // Room, Plate, Hall
    static constexpr double decays[] = { 0.8, 1.8, 2.8 };
    static constexpr double preDelays[] = { 20, 45, 60 };
    const int rt = juce::jlimit (0, 2, (int) m.reverbType);
    v.push_back ({ "revAlgo", algos[rt] });
    v.push_back ({ "revDecay", decays[rt] });
    v.push_back ({ "revPreDelay", preDelays[rt] });

    v.push_back ({ "toneBody", m.eqLow });
    v.push_back ({ "toneAir", m.eqHigh });
    if (std::abs (m.eqMid) > 0.01)
    {
        v.push_back ({ "eq4On", 1 });
        v.push_back ({ "eq4Freq", 1000 });
        v.push_back ({ "eq4Gain", m.eqMid });
        v.push_back ({ "eq4Q", 0.8 });
    }
    for (const auto& e : r.extra) v.push_back (e);   // Pro-level details win
    return v;
}

const Row rows[] = {
    //                                             tune clean deess comp body pres air  grit mode dbl echo time space rev duck  lo   mid  hi
    { "Default",               "Utility",        { 0,   50,   50,   50,  50,  50,  50,  0,   0,   0,  0,   3,   20,  1,  50,   0,   0,   0   }, {}, {} },
    { "Pop Lead",              "Pop",            { 35,  55,   55,   60,  50,  62,  68,  10,  0,   10, 15,  2,   28,  1,  60,   0,   0,   0   }, {}, {} },
    { "Pop Ballad",            "Pop",            { 30,  50,   55,   55,  55,  55,  75,  5,   0,   0,  20,  3,   45,  2,  60,   0,   0,   0   }, {}, {} },
    { "Hyperpop",              "Pop",            { 100, 60,   60,   80,  35,  70,  80,  25,  2,   40, 30,  1,   35,  1,  60,   0,   0,   0   }, {}, {} },
    { "Hyperpop Pitched",      "Pop",            { 100, 60,   60,   80,  30,  70,  85,  20,  2,   40, 30,  1,   35,  1,  60,   0,   0,   0   }, { 4, 3, 0, 1, 0, 20, 0, 0, 2, 0, 0 }, {} },
    { "Trap Lead (Hard Tune)", "Hip-Hop & Trap", { 95,  60,   60,   70,  45,  65,  70,  12,  1,   20, 18,  1,   22,  1,  70,   0,   0,   0   }, {}, {} },
    { "Trap Ad-Libs",          "Hip-Hop & Trap", { 90,  60,   55,   75,  30,  60,  55,  45,  5,   35, 40,  2,   30,  1,  50,  -3,   0,   0   }, {}, {} },
    { "Octave Down Ad-Lib",    "Hip-Hop & Trap", { 90,  60,   55,   75,  45,  60,  55,  20,  1,   20, 30,  2,   28,  1,  50,  -2,   0,   0   }, { 0, 0, 70, 0, 0, 0, 0, 0, 2, 0, 0 }, {} },
    { "Rap Dry",               "Hip-Hop & Trap", { 0,   60,   55,   72,  55,  65,  58,  10,  0,   0,  8,   0,   10,  0,  70,   0,   0,   0   }, {}, {} },
    { "R&B Smooth",            "R&B",            { 45,  55,   60,   60,  60,  52,  65,  8,   0,   15, 20,  3,   38,  2,  60,   0,   0,   0   }, {}, {} },
    { "Rock Lead",             "Rock & Alt",     { 15,  60,   50,   72,  55,  68,  55,  30,  1,   20, 12,  0,   20,  1,  60,   0,   0,   0   }, {}, {} },
    { "Dark Alt Rock",         "Rock & Alt",     { 10,  55,   50,   62,  65,  45,  40,  25,  0,   30, 18,  3,   45,  1,  45,   0,   0,  -1.5 }, {}, {} },
    { "Distorted Indie",       "Rock & Alt",     { 10,  55,   45,   70,  45,  60,  45,  55,  2,   25, 20,  0,   28,  0,  50,   0,   0,   0   }, {}, {} },
    { "Fuzz Scream",           "Distortion",     { 0,   60,   45,   80,  50,  60,  40,  70,  3,   20, 10,  0,   18,  0,  50,   0,   0,   0   }, {}, {} },
    { "Crushed Ghost",         "Distortion",     { 30,  50,   40,   75,  40,  55,  30,  75,  4,   35, 25,  2,   40,  0,  40,  -2,   0,   0   }, {},
      { { "gritModeB", 12 }, { "gritDriveB", 10 }, { "gritMixB", 40 }, { "gritHighCut", 9000 }, { "microshift", 30 } } },
    { "Industrial",            "Distortion",     { 0,   55,   45,   85,  55,  60,  40,  80,  0,   20, 15,  0,   20,  0,  50,   0,   0,   0   }, {},
      { { "gritMode", 9 }, { "gritDrive", 20 }, { "gritModeB", 11 }, { "gritDriveB", 14 }, { "gritMixB", 50 }, { "gritPunish", 1 } } },
    { "Megaphone",             "Distortion",     { 0,   55,   40,   75,  30,  60,  30,  80,  0,   0,  15,  1,   15,  0,  50,   0,   0,   0   }, {},
      { { "gritMode", 13 }, { "gritDrive", 22 } } },
    { "Blown Speaker",         "Distortion",     { 0,   55,   40,   80,  50,  55,  35,  85,  0,   10, 10,  0,   18,  0,  50,   0,   0,   0   }, {},
      { { "gritMode", 6 }, { "gritDrive", 30 }, { "gritModeB", 9 }, { "gritDriveB", 18 }, { "gritMixB", 45 }, { "gritBias", 60 } } },
    { "Screamo",               "Distortion",     { 0,   60,   40,   85,  55,  70,  45,  75,  0,   30, 12,  0,   22,  0,  50,   0,   0,   0   }, {},
      { { "gritMode", 5 }, { "gritDrive", 26 }, { "gritMultiband", 1 }, { "gritBandLow", 40 }, { "gritBandMid", 150 }, { "gritBandHigh", 110 },
        { "gritDynamics", 50 } } },
    { "Lo-Fi Tape",            "Lo-Fi & Indie",  { 20,  50,   40,   65,  55,  45,  30,  55,  0,   15, 30,  2,   30,  0,  40,   0,   0,  -3   }, {},
      { { "gritDrive", 18 }, { "gritHighCut", 7000 }, { "delayStyle", 1 }, { "delayWow", 70 }, { "mod", 20 } } },
    { "Crushed Lo-Fi",         "Lo-Fi & Indie",  { 30,  50,   40,   70,  40,  55,  30,  60,  4,   30, 25,  2,   40,  0,  40,  -2,   0,   0   }, {}, {} },
    { "Lo-Fi Filtered",        "Lo-Fi & Indie",  { 20,  50,   40,   65,  50,  50,  30,  40,  0,   20, 25,  2,   35,  0,  40,   0,   0,   0   }, { 0, 0, 0, 1, 0, 25, 0, 0, 2, -55, 0 }, {} },
    { "Acoustic / Folk",       "Lo-Fi & Indie",  { 15,  50,   50,   50,  55,  55,  62,  5,   0,   0,  0,   3,   30,  1,  50,   0,   0,   0   }, {}, {} },
    { "Telephone / Radio",     "Creative",       { 0,   50,   40,   70,  30,  55,  30,  75,  5,   0,  15,  1,   12,  0,  50,   0,   0,   0   }, {}, {} },
    { "Walkie-Talkie",         "Creative",       { 0,   55,   40,   75,  30,  60,  30,  40,  5,   0,  10,  0,   10,  0,  50,   0,   0,   0   }, { 0, 0, 0, 1, 0, 0, 0, 0, 2, 80, 0 }, {} },
    { "Chipmunk",              "Creative",       { 40,  55,   60,   65,  35,  60,  65,  0,   0,   10, 10,  1,   20,  1,  60,   0,   0,   0   }, { 7, 5, 0, 1, 0, 0, 0, 0, 2, 0, 0 }, {} },
    { "Demon Voice",           "Creative",       { 30,  55,   40,   75,  75,  50,  35,  35,  1,   20, 15,  3,   40,  2,  40,   0,   0,  -2   }, { -7, -5, 0, 1, 0, 0, 0, 0, 2, 0, 0 }, {} },
    { "Robot",                 "Creative",       { 100, 60,   55,   75,  45,  60,  55,  25,  4,   20, 20,  1,   25,  0,  50,   0,   0,   0   }, { 0, 0, 0, 1, 1, 0, 0, 0, 2, 0, 0 }, {} },
    { "Choir Harmonies",       "Creative",       { 60,  60,   65,   65,  50,  50,  70,  0,   0,   20, 15,  3,   55,  2,  40,   0,   0,   0   }, { 0, 0, 65, 3, 0, 10, 0, 0, 2, 0, 0 },
      { { "harmonyType", 10 }, { "stereoize", 30 } } },
    { "Whisper Layers",        "Creative",       { 30,  55,   65,   60,  45,  50,  70,  0,   0,   0,  15,  3,   40,  2,  45,   0,   0,   0   }, { 0, 0, 60, 3, 0, 0, 0, 0, 2, 0, 0 },
      { { "harmonyType", 11 } } },
    { "Octave Stack",          "Hip-Hop & Trap", { 90,  60,   55,   75,  45,  60,  60,  15,  1,   20, 20,  2,   25,  1,  60,   0,   0,   0   }, { 0, 0, 60, 3, 0, 0, 0, 0, 2, 0, 0 },
      { { "harmonyType", 9 } } },
    { "Wide Stereo Pop",       "Pop",            { 40,  55,   55,   62,  50,  62,  70,  8,   0,   30, 15,  2,   30,  1,  60,   0,   0,   0   }, {},
      { { "stereoize", 55 }, { "imgHighWidth", 150 }, { "imgMidWidth", 120 }, { "modVoices", 3 }, { "mod", 15 } } },
    { "Rhythm Echo",           "Creative",       { 30,  55,   55,   62,  50,  58,  60,  0,   0,   10, 45,  2,   25,  1,  60,   0,   0,   0   }, {},
      { { "delayMode", 4 }, { "delayPattern", 1 }, { "delayFeedback", 30 } } },
    { "Doubled Rock",          "Rock & Alt",     { 10,  60,   50,   72,  55,  66,  55,  30,  1,   70, 12,  0,   20,  1,  60,   0,   0,   0   }, {},
      { { "doubleVoices", 1 }, { "doubleSpread", 90 }, { "doubleTight", 70 } } },
    { "Stutter Chop",          "Creative",       { 50,  55,   55,   70,  45,  60,  60,  10,  0,   20, 20,  1,   25,  1,  60,   0,   0,   0   }, { 0, 0, 0, 1, 0, 0, 0, 50, 2, 0, 0 }, {} },
    { "Ethereal Reverse",      "Creative",       { 30,  55,   60,   55,  45,  55,  75,  0,   0,   30, 25,  3,   50,  2,  60,   0,   0,   0   }, { 0, 0, 0, 1, 0, 15, 0, 0, 2, 0, 60 }, {} },
    { "Psych Flanger",         "Creative",       { 10,  55,   50,   65,  50,  55,  55,  20,  1,   0,  25,  2,   35,  1,  50,   0,   0,   0   }, { 0, 0, 0, 1, 0, 60, 1, 0, 2, 0, 0 }, {} },
    { "Fan Voice",             "Creative",       { 0,   55,   50,   65,  50,  55,  55,  0,   0,   0,  10,  3,   25,  1,  50,   0,   0,   0   }, {},
      { { "fan", 80 }, { "fanSpeed", 11 }, { "fanShape", 55 }, { "fanWobble", 50 }, { "fanStereo", 30 } } },
    { "Helicopter Chop",       "Creative",       { 20,  55,   50,   70,  45,  60,  50,  20,  0,   0,  20,  2,   25,  1,  50,   0,   0,   0   }, {},
      { { "fan", 100 }, { "fanSync", 1 }, { "fanDiv", 2 }, { "fanShape", 95 }, { "fanWobble", 20 }, { "fanStereo", 50 } } },
    { "Shimmer Dream",         "Creative",       { 30,  55,   60,   55,  45,  55,  75,  0,   0,   30, 20,  3,   55,  2,  60,   0,   0,   0   }, {},
      { { "revAlgo", 5 }, { "revDecay", 5.0 }, { "revShimmer", 12 }, { "revPreDelay", 80 } } },
    { "Slapback Rockabilly",   "Rock & Alt",     { 0,   55,   50,   70,  55,  65,  50,  25,  0,   0,  35,  0,   12,  0,  30,   0,   0,   0   }, {},
      { { "gritMode", 0 }, { "gritDrive", 16 } } },
    { "Dub Tape Echo",         "Creative",       { 10,  55,   50,   65,  55,  50,  45,  20,  0,   0,  55,  4,   30,  1,  30,   0,   0,  -2   }, {},
      { { "delayStyle", 1 }, { "delayFeedback", 70 }, { "delayWow", 60 }, { "delayDrive", 40 }, { "delayLp", 3500 } } },
    { "Backing Vocals",        "Utility",        { 50,  65,   70,   70,  35,  45,  65,  0,   0,   60, 10,  3,   45,  2,  30,  -3,   0,   0   }, {}, {} },
    { "Podcast / Spoken",      "Utility",        { 0,   60,   55,   65,  55,  60,  50,  0,   0,   0,  0,   0,   0,   0,  0,    0,   0,   0   }, {}, {} },
};

double valueIn (const ParamValues& v, const juce::String& id, double def)
{
    for (const auto& [k, x] : v) if (k == id) return x;
    return def;
}

void setIn (ParamValues& v, const juce::String& id, double value)
{
    for (auto& [k, x] : v) if (k == id) { x = value; return; }
    v.push_back ({ id, value });
}

juce::String idOf (int param) { return paramTable()[(size_t) param].id; }

// The usual order of a vocal chain.
int rankOf (MType t)
{
    switch (t)
    {
        case MType::cleanEq:    return 0;
        case MType::declick:    return 1;
        case MType::denoise:    return 2;
        case MType::gate:       return 3;
        case MType::plosive:    return 4;
        case MType::tune:       return 5;
        case MType::breath:     return 6;
        case MType::ride:       return 7;
        case MType::eq:         return 8;
        case MType::comp:       return 9;
        case MType::multiband:  return 10;
        case MType::deesser:    return 11;
        case MType::saturation: return 12;
        case MType::air:        return 13;
        case MType::sit:        return 14;
        case MType::modulation: return 15;
        case MType::doubler:    return 16;
        case MType::fan:        return 17;
        case MType::delay:      return 18;
        case MType::reverb:     return 19;
        case MType::reverse:    return 20;
        case MType::stutter:    return 21;
        case MType::filter:     return 22;
        case MType::imager:     return 23;
        case MType::limiter:    return 24;
        default:                return 25;
    }
}

// A preset recipe with a professional chain: repair and tune, a surgical EQ in front of the compressors,
// a fast peak compressor and a smooth levelling one, a tone EQ after them and the de-esser behind its boost
// (the AI fits all of these to the voice), then character, movement, space, stereo and a safety limiter.
FactoryPreset build (const Row& r)
{
    FactoryPreset p { r.name, r.category, expand (r), {} };
    auto& v = p.values;
    const juce::String cat (r.category), name (r.name);
    if (name == "Default") { p.chain = standardChain(); return p; }

    const auto& m = r.mix;
    const auto& fx = r.fx;
    auto& c = p.chain;
    auto add = [&c] (MType t, int inst = 0) { c.add ({ t, inst }); };
    const bool hiphop = cat == "Hip-Hop & Trap", rock = cat == "Rock & Alt", dist = cat == "Distortion";
    const bool spoken = name.startsWith ("Podcast");

    add (MType::cleanEq);
    add (MType::plosive);
    if (m.tune > 0 || fx.pitch != 0 || fx.formant != 0 || fx.harmony > 0 || fx.robot > 0) add (MType::tune);

    if (spoken)   // speech: one EQ doing everything, two compressors, de-esser, limiter; no effects
    {
        add (MType::eq);
        setIn (v, "eq1Role", eqAiFull);
        add (MType::comp, 0);
        add (MType::comp, 1);
        add (MType::deesser);
        add (MType::limiter);
        return p;
    }

    add (MType::eq, 0);
    setIn (v, "eq1Role", eqAiCleanUp);
    add (MType::comp, 0);
    if ((rock || dist) && m.grit > 0) add (MType::saturation);   // drive into the levelling compressor
    if (hiphop)
    {
        add (MType::comp, 1);
        // New York compression: a hard FET compressor blended in for density and presence.
        add (MType::comp, 2);
        for (const auto& [id, value] : { std::pair<const char*, double> { "comp3Style", 1 }, { "comp3Role", compAiTarget },
                                         { "comp3Target", 10 }, { "comp3Ratio", 8 }, { "comp3Attack", 1 }, { "comp3Release", 60 },
                                         { "comp3Knee", 2 }, { "comp3Mix", 35 } })
            setIn (v, id, value);
    }
    else
        add (MType::comp, 1);
    add (MType::eq, 1);
    setIn (v, "eq2Role", eqAiTone);
    add (MType::deesser);   // after the tone EQ: it also catches the S its high boost adds (so the boost can stay)
    if (! (rock || dist) && m.grit > 0) add (MType::saturation);   // character on top of the fitted voice

    // Shine on top for the modern styles.
    if (cat == "Pop" || cat == "R&B" || hiphop)
    {
        add (MType::air);
        setIn (v, "exciter", cat == "R&B" ? 24 : 30);
        setIn (v, "exciterMode", cat == "R&B" ? 1 : 2);
        setIn (v, "exciterFreq", 5000);
    }

    if (fx.mod > 0 || valueIn (v, "mod", 0) > 0) add (MType::modulation);
    if (m.dbl > 0 || valueIn (v, "microshift", 0) > 0) add (MType::doubler);
    if (valueIn (v, "fan", 0) > 0) add (MType::fan);
    if (m.echo > 0) add (MType::delay);
    if (m.space > 0) add (MType::reverb);
    if (fx.reverse > 0) add (MType::reverse);
    if (fx.stutter > 0) add (MType::stutter);
    if (fx.filter != 0) add (MType::filter);
    if (valueIn (v, "stereoize", 0) > 0 || valueIn (v, "imgHighWidth", 100) != 100 || valueIn (v, "imgMidWidth", 100) != 100) add (MType::imager);
    add (MType::limiter);

    // The mid bell of the recipe belongs to the tone EQ.
    for (auto& [id, value] : v)
        if (id.startsWith ("eq4")) id = "eq2b4" + id.substring (3);
    return p;
}
}

bool isSingerModule (MType t)
{
    switch (t)
    {
        case MType::cleanEq: case MType::declick: case MType::denoise: case MType::gate: case MType::plosive:
        case MType::breath: case MType::ride: case MType::sit:
            return true;
        default:
            return false;
    }
}

bool isStyleParam (int i)
{
    const auto& p = paramTable()[(size_t) i];
    if (p.type == MType::none) return i >= pMClean && i <= pMAir;   // of the globals only the macros
    if (isSingerModule (p.type)) return false;
    switch (p.type)
    {
        case MType::tune:    return ! (i == pKey || i == pScale || i == pTuneRef || (i >= pNote0 && i <= pNote11));   // the song's
        case MType::eq:      return ! (i >= pMatchLow && i <= pMatchHigh);   // tone match belongs to the singer
        case MType::deesser: return i != pDeessFreq;                         // so does the sibilance frequency
        default:             return true;
    }
}

int smartInsertIndex (const Chain& c, MType t)
{
    auto lastOf = [&c] (std::initializer_list<MType> types)
    {
        int last = -1;
        for (int i = 0; i < c.size; ++i)
            for (auto x : types) if (c[i].type == x) last = i;
        return last;
    };
    if (c.countOf (t) > 0)
    {
        // Another of a kind: a second EQ is the tone EQ after the dynamics, a further compressor follows the
        // last one, a second de-esser goes after the compressors.
        if (t == MType::eq) return std::max (lastOf ({ MType::eq }), lastOf ({ MType::comp, MType::multiband, MType::deesser })) + 1;
        if (t == MType::deesser) return std::max (lastOf ({ MType::deesser }), lastOf ({ MType::comp, MType::multiband })) + 1;
        return lastOf ({ t }) + 1;
    }
    const int rank = rankOf (t);
    for (int i = 0; i < c.size; ++i)
        if (rankOf (c[i].type) > rank) return i;
    return c.size;
}

ParamValues moduleStartValues (ModuleRef m)
{
    ParamValues v;
    auto set = [&v] (int param, double value) { v.push_back ({ idOf (param), value }); };
    if (const int on = onParamOf (m); on >= 0) set (on, 1);
    switch (m.type)
    {
        case MType::declick:    set (pDeclick, 40); break;
        case MType::denoise:    set (pDenoise, 40); break;
        case MType::gate:       set (modParam (m, gThr), -50); break;
        case MType::plosive:    set (modParam (m, plAmount), 40); break;
        case MType::breath:     set (pBreath, 50); break;
        case MType::ride:       set (pRide, 40); break;
        case MType::tune:       set (pTune, 50); break;
        case MType::saturation: set (modParam (m, sAmount), 25); break;
        case MType::air:        set (modParam (m, aAmount), 30); break;
        case MType::modulation: set (modParam (m, mAmount), 30); break;
        case MType::doubler:    set (modParam (m, dAmount), 50); break;
        case MType::fan:        set (pFan, 50); break;
        case MType::stutter:    set (pStutter, 50); break;
        case MType::filter:     set (modParam (m, fAmount), -35); break;
        case MType::imager:     set (modParam (m, iStereoize), 30); set (modParam (m, iLowWidth), 60); set (modParam (m, iHighWidth), 130); break;
        case MType::sit:        set (pSit, 50); break;
        case MType::delay:      set (modParam (m, dlLevel), 25); break;
        case MType::reverb:     set (modParam (m, rvLevel), 25); break;
        case MType::reverse:    set (pReverse, 40); break;
        default: break;
    }
    return v;
}

const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> presets = []
    {
        std::vector<FactoryPreset> list;
        for (const auto& r : rows) list.push_back (build (r));
        return list;
    }();
    return presets;
}

juce::StringArray presetCategories()
{
    return { "Pop", "Hip-Hop & Trap", "R&B", "Rock & Alt", "Lo-Fi & Indie", "Distortion", "Creative", "Utility" };
}

juce::File userPresetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("VocalSlayer").getChildFile ("Presets");
}

Chain mergePresetChain (const Chain& presetChain, const Chain& current, const std::vector<int>& lockedIds)
{
    Chain c = presetChain;
    for (const auto& m : current)
    {
        const bool locked = std::find (lockedIds.begin(), lockedIds.end(), m.id()) != lockedIds.end();
        if ((isSingerModule (m.type) || locked) && ! c.contains (m))
            c.insert (smartInsertIndex (c, m.type), m);
    }
    return c;
}

namespace
{
void setParam (juce::AudioProcessorValueTreeState& apvts, const ParamInfo& info, double value)
{
    if (auto* p = apvts.getParameter (info.id))
    {
        const float norm = p->convertTo0to1 ((float) value);
        if (std::abs (norm - p->getValue()) > 1.0e-6f)
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (norm);
            p->endChangeGesture();
        }
    }
}

juce::String chainToString (const Chain& c)
{
    juce::StringArray ids;
    for (const auto& m : c) ids.add (juce::String (m.id()));
    return ids.joinIntoString (",");
}

Chain chainFromString (const juce::String& s)
{
    Chain c;
    for (const auto& t : juce::StringArray::fromTokens (s, ",", "")) c.add (moduleOfId (t.getIntValue()));
    return c;
}
}

void applyPresetValues (juce::AudioProcessorValueTreeState& apvts, const ParamValues& values, const std::vector<int>& lockedIds)
{
    const auto& table = paramTable();
    for (size_t i = 0; i < table.size(); ++i)
    {
        if (! isStyleParam ((int) i)) continue;
        if (table[i].type != MType::none
            && std::find (lockedIds.begin(), lockedIds.end(), ModuleRef { table[i].type, table[i].inst }.id()) != lockedIds.end())
            continue;
        setParam (apvts, table[i], valueIn (values, table[i].id, table[i].def));
    }
}

bool saveUserPreset (juce::AudioProcessorValueTreeState& apvts, const juce::String& name, juce::String& error)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) { error = "Please enter a preset name."; return false; }

    juce::XmlElement xml ("VocalSlayerPreset");
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("version", 4);
    Values current {};
    const auto& table = paramTable();
    for (size_t i = 0; i < table.size(); ++i)
        if (auto* p = apvts.getParameter (table[i].id))
            current[i] = p->convertFrom0to1 (p->getValue());
    xml.createNewChildElement ("CHAIN")->setAttribute ("modules", chainToString (chainOf (current)));
    for (size_t i = 0; i < table.size(); ++i)
        if (isStyleParam ((int) i))
        {
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", table[i].id);
            e->setAttribute ("value", current[i]);
        }

    const auto folder = userPresetFolder();
    folder.createDirectory();
    if (! xml.writeTo (folder.getChildFile (clean + ".vspreset")))
    {
        error = "Could not write the preset to " + folder.getFullPathName();
        return false;
    }
    return true;
}

bool readUserPreset (const juce::File& file, UserPreset& out)
{
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("VocalSlayerPreset")) return false;
    out.values.clear();
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        out.values.push_back ({ e->getStringAttribute ("id"), e->getDoubleAttribute ("value") });
    if (auto* c = xml->getChildByName ("CHAIN"))
        out.chain = chainFromString (c->getStringAttribute ("modules"));
    else
        migrateLegacyValues (out.values, out.chain);
    return true;
}

juce::Array<juce::File> listUserPresets()
{
    auto files = userPresetFolder().findChildFiles (juce::File::findFiles, false, "*.vspreset");
    files.sort();
    return files;
}

// --- Chain templates --------------------------------------------------------------------------------------

const std::vector<ChainTemplate>& factoryChains()
{
    static const std::vector<ChainTemplate> chains = []
    {
        auto chainOfList = [] (std::initializer_list<ModuleRef> list) { Chain c; for (auto m : list) c.add (m); return c; };
        using M = MType;
        std::vector<ChainTemplate> t;
        t.push_back ({ "Standard", "clean, tune, EQ, de-ess, two compressors, reverb", standardChain(), {} });
        t.push_back ({ "Producer Chain", "two EQs, comp, multiband, saturation, tone EQ, air, de-ess, final EQ, delay, two reverbs",
                       chainOfList ({ { M::cleanEq, 0 }, { M::plosive, 0 }, { M::tune, 0 }, { M::eq, 0 }, { M::eq, 1 }, { M::comp, 0 },
                                      { M::multiband, 0 }, { M::saturation, 0 }, { M::eq, 2 }, { M::air, 0 }, { M::deesser, 0 },
                                      { M::eq, 3 }, { M::delay, 0 }, { M::reverb, 0 }, { M::reverb, 1 }, { M::limiter, 0 } }),
                       { { "eq1Role", eqAiCleanUp }, { "eq2Role", eqManual }, { "eq3Role", eqAiTone }, { "eq4Role", eqManual },
                         { "c1Role", compAiPeak }, { "mbOn", 1 }, { "grit", 12 }, { "gritMode", 3 }, { "exciter", 18 }, { "exciterMode", 2 },
                         { "echo", 15 }, { "space", 18 }, { "revAlgo", 3 }, { "revDecay", 1.2 }, { "reverb2Level", 14 }, { "reverb2Algo", 0 },
                         { "reverb2Decay", 2.4 }, { "reverb2PreDelay", 60 } } });
        t.push_back ({ "Parallel Punch", "the standard chain plus a hard FET compressor blended in (New York)",
                       chainOfList ({ { M::cleanEq, 0 }, { M::plosive, 0 }, { M::tune, 0 }, { M::ride, 0 }, { M::eq, 0 }, { M::deesser, 0 },
                                      { M::comp, 0 }, { M::comp, 1 }, { M::comp, 2 }, { M::reverb, 0 }, { M::limiter, 0 } }),
                       { { "comp3Style", 1 }, { "comp3Role", compAiTarget }, { "comp3Target", 10 }, { "comp3Ratio", 8 }, { "comp3Attack", 1 },
                         { "comp3Release", 60 }, { "comp3Mix", 40 } } });
        t.push_back ({ "Clean & Natural", "gentle repair, one EQ, one smooth compressor, de-ess",
                       chainOfList ({ { M::cleanEq, 0 }, { M::declick, 0 }, { M::plosive, 0 }, { M::breath, 0 }, { M::eq, 0 }, { M::comp, 0 },
                                      { M::deesser, 0 }, { M::limiter, 0 } }),
                       { { "c1Role", compAiLevel }, { "c1Style", 2 }, { "declick", 30 }, { "breath", 40 } } });
        t.push_back ({ "Broadcast", "speech and podcast: full repair, gate, EQ, two compressors, de-ess, limiter",
                       chainOfList ({ { M::cleanEq, 0 }, { M::declick, 0 }, { M::denoise, 0 }, { M::gate, 0 }, { M::plosive, 0 },
                                      { M::breath, 0 }, { M::eq, 0 }, { M::comp, 0 }, { M::comp, 1 }, { M::deesser, 0 }, { M::limiter, 0 } }),
                       { { "declick", 30 }, { "denoise", 40 }, { "gate", -52 }, { "breath", 45 } } });
        t.push_back ({ "Empty", "start from scratch: no modules", Chain(), {} });
        return t;
    }();
    return chains;
}

juce::File userChainFolder()
{
    return userPresetFolder().getParentDirectory().getChildFile ("Chains");
}

juce::Array<juce::File> listUserChains()
{
    auto files = userChainFolder().findChildFiles (juce::File::findFiles, false, "*.vschain");
    files.sort();
    return files;
}

bool saveUserChain (juce::AudioProcessorValueTreeState& apvts, const juce::String& name, juce::String& error)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) { error = "Please enter a chain name."; return false; }
    Values current {};
    const auto& table = paramTable();
    for (size_t i = 0; i < table.size(); ++i)
        if (auto* p = apvts.getParameter (table[i].id))
            current[i] = p->convertFrom0to1 (p->getValue());
    const auto c = chainOf (current);

    juce::XmlElement xml ("VocalSlayerChain");
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("version", 4);
    xml.createNewChildElement ("CHAIN")->setAttribute ("modules", chainToString (c));
    for (const auto& m : c)   // every setting of the modules in the chain
        for (int i : paramsOf (m))
        {
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", table[(size_t) i].id);
            e->setAttribute ("value", current[(size_t) i]);
        }
    const auto folder = userChainFolder();
    folder.createDirectory();
    if (! xml.writeTo (folder.getChildFile (clean + ".vschain")))
    {
        error = "Could not write the chain to " + folder.getFullPathName();
        return false;
    }
    return true;
}

bool readUserChain (const juce::File& file, ChainTemplate& out)
{
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("VocalSlayerChain")) return false;
    out.name = xml->getStringAttribute ("name", file.getFileNameWithoutExtension());
    out.description = "your chain";
    out.values.clear();
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        out.values.push_back ({ e->getStringAttribute ("id"), e->getDoubleAttribute ("value") });
    if (auto* c = xml->getChildByName ("CHAIN"))
        out.chain = chainFromString (c->getStringAttribute ("modules"));
    else
        migrateLegacyValues (out.values, out.chain);   // 3.3 chains: rack slots
    return true;
}

// --- VocalSlayer 3.x ----------------------------------------------------------------------------------------

bool migrateLegacyValues (ParamValues& values, Chain& chain)
{
    for (const auto& [id, value] : values)
        if (id.startsWith ("chain") && id.substring (5).containsOnly ("0123456789")) return false;   // already v4

    // Renamed ids (3.3 rack units and mixes).
    static const std::pair<const char*, const char*> renames[] = {
        { "onEq2", "eq2Power" }, { "onEq3", "eq3Power" }, { "onEq4", "eq4Power" }, { "mixEq1", "eq1Mix" }, { "mixEq2", "eq2Mix" },
        { "mixEq3", "eq3Mix" }, { "mixEq4", "eq4Mix" }, { "onDeess2", "deess2On" }, { "mixDeess1", "deess1Mix" }, { "mixDeess2", "deess2Mix" },
        { "mixGrit", "sat1Mix" }, { "mixAir", "air1Mix" }, { "onCompA", "comp3On" }, { "onCompB", "comp4On" },
        { "mixCompA", "comp3Mix" }, { "mixCompB", "comp4Mix" } };
    for (auto& [id, value] : values)
    {
        for (const auto& [from, to] : renames)
            if (id == from) { id = to; break; }
        if (id.startsWith ("compA")) id = "comp3" + id.substring (5);
        else if (id.startsWith ("compB")) id = "comp4" + id.substring (5);
    }
    auto get = [&values] (const char* id, double def) { return valueIn (values, id, def); };

    // The old rack order (3.3 slots; 3.2 chain order; before that EQ > De-Ess > Dynamics > Grit > Air).
    enum { uEq1 = 1, uEq2, uEq3, uEq4, uDeess1, uDeess2, uDyn, uCompA, uCompB, uGrit, uAir };
    std::vector<int> rack;
    for (int k = 1; k <= 12; ++k)
        if (const int u = juce::roundToInt (get (("slot" + juce::String (k)).toRawUTF8(), k <= 5 ? std::array<int, 5> { uEq1, uDeess1, uDyn, uGrit, uAir }[(size_t) k - 1] : 0));
            u > 0 && std::find (rack.begin(), rack.end(), u) == rack.end())
            rack.push_back (u);
    bool hasSlots = false;
    for (const auto& [id, value] : values) hasSlots |= id.startsWith ("slot");
    if (! hasSlots)
    {
        std::array<int, 4> order { 0, 1, 2, 3 };
        for (int i = juce::jlimit (0, 23, juce::roundToInt (get ("chainOrder", 0))); i > 0; --i)
            std::next_permutation (order.begin(), order.end());
        static constexpr int blockUnit[] = { uEq1, uDeess1, uDyn, uGrit };
        rack.clear();
        for (int b : order)
        {
            rack.push_back (blockUnit[b]);
            if (b == 3) rack.push_back (uAir);
        }
    }

    // The old fixed signal path, with only the modules that were doing something.
    const bool cleanupOn = get ("onCleanup", 1) > 0.5, dynOn = get ("onDyn", 1) > 0.5, motionOn = get ("onMotion", 1) > 0.5;
    chain = Chain();
    auto add = [&chain] (MType t, int inst = 0) { chain.add ({ t, inst }); };
    add (MType::cleanEq);
    if (get ("declick", 0) > 0) add (MType::declick);
    if (get ("denoise", 0) > 0 || get ("deroom", 0) > 0 || get ("smooth", 0) > 0) add (MType::denoise);
    if (get ("gate", -80) > -79.5) add (MType::gate);
    if (get ("deplosive", 40) > 0) add (MType::plosive);
    if (get ("tune", 0) > 0 || get ("pitch", 0) != 0 || get ("formant", 0) != 0 || get ("robot", 0) > 0.5 || get ("harmony", 0) > 0.05)
        add (MType::tune);
    if (get ("breath", 0) > 0) add (MType::breath);
    if (get ("ride", 40) > 0) add (MType::ride);
    for (int u : rack)
        switch (u)
        {
            case uEq1: add (MType::eq, 0); break;
            case uEq2: add (MType::eq, 1); break;
            case uEq3: add (MType::eq, 2); break;
            case uEq4: add (MType::eq, 3); break;
            case uDeess1: add (MType::deesser, 0); break;
            case uDeess2: add (MType::deesser, 1); break;
            case uDyn:
                if (get ("c1On", 1) > 0.5) add (MType::comp, 0);
                if (get ("c2On", 1) > 0.5) add (MType::comp, 1);
                if (get ("mbOn", 0) > 0.5) add (MType::multiband, 0);
                break;
            case uCompA: add (MType::comp, 2); break;
            case uCompB: add (MType::comp, 3); break;
            case uGrit: if (get ("grit", 0) > 0) add (MType::saturation); break;
            case uAir: if (get ("exciter", 0) > 0) add (MType::air); break;
            default: break;
        }
    if (get ("sit", 0) > 0) add (MType::sit);
    if (get ("mod", 0) > 0) add (MType::modulation);
    if (get ("double", 0) > 0 || get ("microshift", 0) > 0 || get ("haas", 0) > 0) add (MType::doubler);
    if (get ("fan", 0) > 0) add (MType::fan);
    if (get ("echo", 0) > 0) add (MType::delay);
    if (get ("space", 20) > 0) add (MType::reverb);
    if (get ("reverse", 0) > 0) add (MType::reverse);
    if (get ("stutter", 0) > 0) add (MType::stutter);
    if (get ("filter", 0) != 0 || get ("filterLfo", 0) > 0 || get ("filterEnv", 0) > 0) add (MType::filter);
    if (get ("onImager", 1) > 0.5 && (get ("stereoize", 0) > 0 || get ("imgLowWidth", 100) != 100 || get ("imgMidWidth", 100) != 100
                                      || get ("imgHighWidth", 100) != 100 || get ("imgPan", 0) != 0 || get ("width", 100) != 100))
        add (MType::imager);
    if (get ("onOutput", 1) > 0.5) add (MType::limiter);

    // The old module switches become the switches of their modules.
    for (const auto& m : chain)
    {
        const bool off = (! cleanupOn && isSingerModule (m.type))
                      || (! dynOn && (m == ModuleRef { MType::comp, 0 } || m == ModuleRef { MType::comp, 1 } || m.type == MType::multiband))
                      || (! motionOn && (m.type == MType::modulation || m.type == MType::doubler || m.type == MType::fan
                                         || m.type == MType::stutter || m.type == MType::filter));
        if (off) setIn (values, idOf (onParamOf (m)), 0);
    }
    for (int k = 3; k <= 4; ++k) setIn (values, "comp" + juce::String (k) + "Role", compManual);   // 3.3 Comp A/B were the user's
    return true;
}
} // namespace vs
