#include "ai/StyleTargets.h"
#include <algorithm>

namespace vs::ai
{
namespace
{
// Neutral finished-vocal curve: full body, a gentle fall through the mids and a steeper
// roll-off in the top octaves (1/24-octave band power, pink = flat).
constexpr double anchors[][2] = {
    { 150.0, 0.0 }, { 300.0, 0.0 }, { 500.0, -0.5 }, { 800.0, -1.5 }, { 1250.0, -3.0 }, { 2000.0, -5.0 },
    { 3150.0, -6.5 }, { 5000.0, -9.0 }, { 8000.0, -12.5 }, { 12500.0, -17.0 }, { 16000.0, -21.0 }, { 20000.0, -26.0 },
};

double interpolateAnchors (double f)
{
    constexpr int n = (int) (sizeof (anchors) / sizeof (anchors[0]));
    if (f <= anchors[0][0]) return anchors[0][1];
    for (int i = 1; i < n; ++i)
        if (f <= anchors[i][0])
        {
            const double t = std::log2 (f / anchors[i - 1][0]) / std::log2 (anchors[i][0] / anchors[i - 1][0]);
            return anchors[i - 1][1] + t * (anchors[i][1] - anchors[i - 1][1]);
        }
    return anchors[n - 1][1];
}

StyleTarget make (const char* id, const char* name, std::array<float, 7> tone, float strength,
                  float c1Gr, float c2Gr, int c1Style, int c2Style, float c1Ratio, float c2Ratio,
                  float c1Attack, float c1Release, float c2Attack, float c2Release,
                  float sibTarget, float deessMax, float breathTarget, bool naturalTune, float rideScale = 1.0f)
{
    StyleTarget t;
    t.id = id;
    t.name = name;
    t.body = tone[0]; t.warmth = tone[1]; t.box = tone[2]; t.mid = tone[3]; t.presence = tone[4]; t.brilliance = tone[5]; t.air = tone[6];
    t.tonalStrength = strength;
    t.c1GrDb = c1Gr; t.c2GrDb = c2Gr; t.c1Style = c1Style; t.c2Style = c2Style; t.c1Ratio = c1Ratio; t.c2Ratio = c2Ratio;
    t.c1Knee = c1Style == 1 ? 3.0f : 6.0f;
    t.c2Knee = 6.0f;
    t.c1AttackMs = c1Attack; t.c1ReleaseMs = c1Release; t.c2AttackMs = c2Attack; t.c2ReleaseMs = c2Release;
    t.sibTargetDb = sibTarget; t.deessMaxDb = deessMax; t.breathTargetDb = breathTarget; t.naturalTune = naturalTune;
    t.rideScale = rideScale;
    return t;
}

enum { clean = 0, fet, opto, variMu };
} // namespace

float neutralCurveDb (double freq, float lowF0)
{
    // Flat down to just below the lowest sung notes, then the natural roll-off of a voice.
    const double corner = std::max (70.0, 0.85 * (lowF0 > 0.0f ? lowF0 : 110.0));
    const double base = interpolateAnchors (std::max (freq, corner));
    return (float) (freq < corner ? base - 12.0 * std::log2 (corner / freq) : base);
}

float targetCurveDb (const StyleTarget& t, double freq, float lowF0)
{
    static constexpr double centres[7] = { 180.0, 350.0, 700.0, 1400.0, 3200.0, 7000.0, 13000.0 };
    const float gains[7] = { t.body, t.warmth, t.box, t.mid, t.presence, t.brilliance, t.air };
    double db = neutralCurveDb (freq, lowF0);
    for (int i = 0; i < 7; ++i)
    {
        const double d = std::log2 (freq / centres[i]) / 0.55;   // Gaussian bumps, sigma 0.55 octave
        db += gains[i] * std::exp (-0.5 * d * d);
    }
    return (float) db;
}

const std::vector<StyleTarget>& allTargets()
{
    //                                                 body  warm  box   mid  pres  bril  air   strength
    static const std::vector<StyleTarget> targets {
        // Air and S levels calibrated on finished commercial vocal stems: they keep a lot of top end and
        // S sounds only a few dB under the vowels (K-weighted); de-essing further makes a vocal dull and flat.
        make ("natural",    "Natural",     { 0.0f,  0.0f, -0.5f, 0.0f, 0.5f,  1.0f, 2.0f }, 0.85f, 3, 2,   clean,  opto,   3, 2.5f, 10, 90, 20, 220, -3.5f, 14, -24, true),
        make ("pop",        "Pop",         { -0.5f, -1.5f, -1.5f, 0.0f, 1.5f, 2.0f, 5.0f }, 1.00f, 5, 3,   fet,    opto,   4, 3,     6, 70, 15, 180, -1.5f, 16, -30, true),
        make ("ballad",     "Ballad",      { 0.5f, -0.5f, -1.0f, 0.0f, 0.5f,  1.5f, 3.5f }, 0.90f, 3, 3,   clean,  opto,   3, 2.5f, 12, 100, 25, 250, -3.5f, 15, -24, true),
        make ("hyperpop",   "Hyperpop",    { -2.0f, -2.0f, -1.5f, 0.5f, 2.5f, 3.5f, 6.0f }, 1.00f, 7, 4,   fet,    variMu, 6, 4,     2, 50, 10, 120, -0.5f, 18, -36, false),
        make ("trap",       "Trap / Rap",  { 0.5f, -2.0f, -2.0f, 0.5f, 2.0f,  2.0f, 4.5f }, 1.00f, 6, 3,   fet,    opto,   5, 3,     4, 55, 12, 150, -1.0f, 17, -32, false),
        make ("rnb",        "R&B",         { 1.0f, -1.0f, -1.5f, -0.5f, 0.5f, 1.5f, 4.5f }, 0.95f, 4, 3,   clean,  opto,   3.5f, 3,  8, 80, 20, 220, -2.5f, 16, -26, true),
        make ("rock",       "Rock",        { 0.0f, -1.0f, -1.0f, 1.5f, 2.5f,  1.0f, 1.5f }, 0.95f, 6, 3,   fet,    variMu, 5, 3,    10, 60, 15, 150, -2.0f, 16, -28, true),
        make ("lofi",       "Lo-Fi",       { 1.0f,  0.5f, 0.0f, 0.0f, -1.0f, -3.0f, -5.0f }, 0.85f, 4, 3,  fet,    opto,   4, 3,     8, 80, 20, 200, -5.0f, 14, -24, true),
        make ("distortion", "Distortion",  { -1.0f, -1.5f, -1.0f, 2.0f, 1.5f, -1.0f, -2.0f }, 0.90f, 7, 3,  fet,    opto,   8, 3,     3, 50, 15, 150, -4.0f, 18, -34, true),
        make ("spoken",     "Spoken",      { 1.0f,  0.0f, -1.5f, 0.0f, 1.5f,  1.0f, 1.5f }, 0.95f, 4, 3,   clean,  opto,   3, 3,     8, 80, 20, 200, -3.0f, 16, -28, true, 1.3f),
    };
    return targets;
}

const StyleTarget& targetFor (const juce::String& presetName, const juce::String& category)
{
    auto byId = [] (const char* id) -> const StyleTarget&
    {
        for (const auto& t : allTargets()) if (t.id == id) return t;
        return allTargets().front();
    };
    const auto n = presetName.toLowerCase();
    if (n.contains ("ballad") || n.contains ("shimmer") || n.contains ("ethereal")) return byId ("ballad");
    if (n.contains ("hyperpop") || n.contains ("chipmunk")) return byId ("hyperpop");
    if (n.contains ("podcast") || n.contains ("spoken")) return byId ("spoken");
    if (n.contains ("acoustic") || n.contains ("folk") || n.contains ("backing") || n == "default") return byId ("natural");
    if (n.contains ("telephone") || n.contains ("walkie") || n.contains ("megaphone")) return byId ("distortion");
    if (n.contains ("r&b")) return byId ("rnb");
    if (category == "Pop") return byId ("pop");
    if (category == "Hip-Hop & Trap") return byId ("trap");
    if (category == "R&B") return byId ("rnb");
    if (category == "Rock & Alt") return byId ("rock");
    if (category == "Lo-Fi & Indie") return byId ("lofi");
    if (category == "Distortion") return byId ("distortion");
    if (category == "Creative") return byId ("pop");
    return byId ("natural");
}

StyleSuggestion suggestStyle (const Features& f)
{
    if (f.speechLike)
        return { "Rap Dry", "Rhythmic, speech-like delivery with few held notes." };
    if (f.vibratoShare >= 0.4f && f.rangeSemis >= 9.0f)
        return { "Pop Ballad", "Long held notes with natural vibrato and a wide range." };
    if (f.harshDynDb >= 4.0f && f.loudDb - f.softDb >= 12.0f)
        return { "Rock Lead", "Powerful delivery that gets much brighter when loud." };
    return { "Pop Lead", "Melodic singing: a clear, modern pop vocal suits it." };
}
} // namespace vs::ai
