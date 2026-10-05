#include "ai/Optimizer.h"
#include "VocalEngine.h"
#include "dsp/ChainProcessor.h"
#include "VocalPresets.h"
#include <algorithm>
#include <functional>
#include <future>
#include <numeric>
#include <optional>
#include <thread>

namespace vs::ai
{
namespace
{
constexpr int chunk = VocalEngine::chunkSize;
inline double dbOf (double lin) { return 20.0 * std::log10 (lin + 1.0e-12); }

float percentile (std::vector<float> v, double q)
{
    if (v.empty()) return 0.0f;
    const auto k = (size_t) std::clamp (q * (double) (v.size() - 1), 0.0, (double) (v.size() - 1));
    std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) k, v.end());
    return v[k];
}

juce::String hz (double f)
{
    if (f >= 10000.0) return juce::String (juce::roundToInt (f / 1000.0)) + " kHz";
    return f >= 1000.0 ? juce::String (f / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
}
juce::String db (double v, int decimals = 1) { return (v > 0.0 ? "+" : "") + juce::String (v, decimals) + " dB"; }

// --- Parameter access with locks and ranges --------------------------------------------------
class Settings
{
public:
    Settings (const Values& start, const std::vector<int>& lockedIn) : v (start), locked (lockedIn) {}

    bool isLocked (ModuleRef m) const { return m.valid() && std::find (locked.begin(), locked.end(), m.id()) != locked.end(); }
    bool canSet (int p) const
    {
        const auto& info = paramTable()[(size_t) p];
        return info.type == MType::none || ! isLocked ({ info.type, info.inst });
    }
    void setChain (const Chain& c) { for (int k = 0; k < numChainSlots; ++k) set (pChain1 + k, k < c.size ? c[k].id() : 0); }

    void set (int p, double value)
    {
        if (! canSet (p)) return;
        const auto& info = paramTable()[(size_t) p];
        v[(size_t) p] = (float) std::clamp (value, (double) info.min, (double) info.max);
        changed[(size_t) p] = true;
    }
    float get (int p) const { return v[(size_t) p]; }
    const Values& values() const { return v; }

    std::vector<std::pair<int, float>> changes() const
    {
        std::vector<std::pair<int, float>> out;
        for (int p = 0; p < numParams; ++p) if (changed[(size_t) p]) out.push_back ({ p, v[(size_t) p] });
        return out;
    }

private:
    Values v;
    std::vector<int> locked;
    std::array<bool, numParams> changed {};
};

// --- Roles: which modules the AI fits ----------------------------------------------------------------
// EQs: Clean-Up (the corrective cuts, in front of the compressors), Tone (the tonal curve, the tone stage
// and the match; usually after them) or Full (both). Compressors: Peak (fast, on the peaks), Level (smooth,
// the average), Target (hits its own gain reduction on this voice). De-essers: the first AI de-esser gets
// the full sibilance fit, further ones a gentle share.
struct CompP { int on = -1, style = -1, thr = -1, ratio = -1, knee = -1, attack = -1, release = -1, makeup = -1, autoMakeup = -1, mix = -1, scHpf = -1, target = -1; };
CompP compParams (ModuleRef m)
{
    if (! m.valid()) return {};
    return { modParam (m, cOn), modParam (m, cStyle), modParam (m, cThr), modParam (m, cRatio), modParam (m, cKnee), modParam (m, cAttack),
             modParam (m, cRelease), modParam (m, cMakeup), modParam (m, cAutoMakeup), modParam (m, cMix), modParam (m, cScHpf), modParam (m, cTarget) };
}
struct DeessP { int on = -1, freq = -1, mode = -1, thr = -1, range = -1, air = -1, mix = -1; };
DeessP deessParams (ModuleRef m)
{
    if (! m.valid()) return {};
    return { modParam (m, dsOn), modParam (m, dsFreq), modParam (m, dsMode), modParam (m, dsThr), modParam (m, dsRange), modParam (m, dsAir), modParam (m, dsMix) };
}

struct Roles
{
    ModuleRef cleanUpEq, toneEq, peak, level, deess;
    std::vector<ModuleRef> targets, extraDeess;
};

Roles rolesOf (const Chain& c, const Values& v)
{
    Roles r;
    for (const auto& m : c)
    {
        const int rp = roleParamOf (m);
        const int role = rp >= 0 ? juce::roundToInt (v[(size_t) rp]) : 0;
        if (m.type == MType::eq)
        {
            if ((role == eqAiCleanUp || role == eqAiFull) && ! r.cleanUpEq.valid()) r.cleanUpEq = m;
            if ((role == eqAiTone || role == eqAiFull) && ! r.toneEq.valid()) r.toneEq = m;
        }
        else if (m.type == MType::comp)
        {
            if (role == compAiPeak && ! r.peak.valid()) r.peak = m;
            else if (role == compAiLevel && ! r.level.valid()) r.level = m;
            else if (role != compManual) r.targets.push_back (m);
        }
        else if (m.type == MType::deesser && role != 0)
        {
            if (! r.deess.valid()) r.deess = m;
            else r.extraDeess.push_back (m);
        }
    }
    // One AI EQ does both jobs.
    if (! r.toneEq.valid()) r.toneEq = r.cleanUpEq;
    if (! r.cleanUpEq.valid()) r.cleanUpEq = r.toneEq;
    return r;
}

// The AI's section: from the first module it fits to the last one, in chain order.
bool isFitted (ModuleRef m, const Values& v)
{
    if (m.type == MType::ride) return true;
    const int rp = roleParamOf (m);
    return rp >= 0 && juce::roundToInt (v[(size_t) rp]) != 0;
}

struct Section { int first = -1, last = -1; };
Section sectionOf (const Chain& c, const Values& v)
{
    Section sec;
    for (int i = 0; i < c.size; ++i)
        if (isFitted (c[i], v)) { if (sec.first < 0) sec.first = i; sec.last = i; }
    return sec;
}

// What a run of the section contains: Clean EQ (measured first: its low cut and cuts shape what the EQ
// sees), then the section's modules of the chosen groups in chain order. Effects never take part.
// from / until (optional): only the part from that module on / in front of that module (a searched module
// runs on a cached render of everything in front of it).
enum Group { gCleanup = 1, gEq = 2, gDeess = 4, gDyn = 8, gCharacter = 16, gAll = 31 };
Values sectionValues (Values v, int groups, ModuleRef from = {}, ModuleRef until = {})
{
    const Chain c = chainOf (v);
    const auto sec = sectionOf (c, v);
    const int start = from.valid() ? c.indexOf (from) : -1, stop = until.valid() ? c.indexOf (until) : -1;
    Chain out;
    if ((groups & gCleanup) && c.contains ({ MType::cleanEq, 0 }) && ! from.valid()) out.add ({ MType::cleanEq, 0 });
    if (sec.first >= 0)
        for (int i = sec.first; i <= sec.last; ++i)
        {
            if (from.valid() && i < start) continue;
            if (until.valid() && i >= stop) break;
            int g = 0;
            switch (c[i].type)
            {
                case MType::ride:       g = gCleanup; break;
                case MType::eq:         g = gEq; break;
                case MType::comp:
                case MType::multiband:  g = gDyn; break;
                case MType::deesser:    g = gDeess; break;
                case MType::saturation:
                case MType::air:        g = gCharacter; break;
                default:                break;
            }
            if ((g & groups) != 0) out.add (c[i]);
        }
    setChain (v, out);
    return v;
}

struct SectionRun
{
    std::vector<float> out;
    std::vector<float> c1, c2, deess;          // gain reduction per 32-sample chunk: AI Peak, AI Level, the AI de-esser
    std::vector<std::vector<float>> modules;   // per module of the run
    Chain chain;                               // the modules of the run, in order

    std::vector<float> grOf (ModuleRef m) const
    {
        const int k = chain.indexOf (m);
        if (k >= 0) return modules[(size_t) k];
        return std::vector<float> (modules.empty() ? 0 : modules[0].size(), 0.0f);
    }
};

SectionRun runSection (const Values& full, int groups, const std::vector<float>& in, double fs, const std::array<gs::Resonance, 3>& res,
                       ModuleRef from = {}, ModuleRef until = {})
{
    SectionRun r;
    const Values v = sectionValues (full, groups, from, until);
    r.chain = chainOf (v);
    r.out.resize (in.size());
    auto proc = std::make_unique<ChainProcessor>();
    proc->prepare (fs, &r.chain);
    proc->setToneEq (toneEqOf (chainOf (full), full));
    Context ctx;
    ctx.resonances = res;
    const Macros neutral;
    r.modules.assign ((size_t) r.chain.size, {});
    int64_t t = 0;
    for (size_t pos = 0; pos < in.size(); pos += chunk)
    {
        proc->configure (v, ctx, neutral, false, nullptr, t);
        const size_t n = std::min<size_t> (chunk, in.size() - pos);
        for (size_t i = 0; i < n; ++i)
        {
            float l = in[pos + i], rr = l;
            proc->process (l, rr, 0.0f, t++);
            r.out[pos + i] = l;
        }
        proc->updateMeters();
        for (int k = 0; k < r.chain.size; ++k) r.modules[(size_t) k].push_back (proc->getModuleGr (k));
    }
    const auto roles = rolesOf (chainOf (full), full);
    r.c1 = r.grOf (roles.peak);
    r.c2 = r.grOf (roles.level);
    r.deess = r.grOf (roles.deess);
    return r;
}

// Chunks (of the section signal) that belong to voiced frames of the take.
std::vector<bool> voicedChunks (const Features& f, size_t samples, int latency)
{
    std::vector<bool> m ((samples + chunk - 1) / chunk, false);
    for (size_t k = 0; k < m.size(); ++k)
    {
        const int64_t centre = (int64_t) (k * chunk + chunk / 2) - latency;
        const int64_t frame = centre / f.hop;
        m[k] = centre >= 0 && frame < (int64_t) f.classes.size() && f.classes[(size_t) frame] == FrameClass::voiced;
    }
    return m;
}

float grStat (const std::vector<float>& gr, const std::vector<bool>& mask, bool peak)
{
    std::vector<float> v;
    for (size_t k = 0; k < gr.size() && k < mask.size(); ++k) if (mask[k]) v.push_back (gr[k]);
    if (v.empty()) return 0.0f;
    if (peak) return percentile (v, 0.95);
    return (float) (std::accumulate (v.begin(), v.end(), 0.0) / (double) v.size());
}

// Monotonic search in parallel: evaluates a grid of candidates on several cores, then a finer grid
// inside the bracket, then interpolates. fn must be thread-safe (it renders its own copies).
template <typename Fn>
double parallelSearch (double lo, double hi, double target, bool increasing, Fn fn, int passes = 2, int maxPoints = 8)
{
    const int points = std::clamp ((int) std::thread::hardware_concurrency() - 1, 2, maxPoints);
    for (int pass = 0; pass < passes; ++pass)
    {
        const bool last = pass == passes - 1;
        std::vector<double> xs ((size_t) points), ys ((size_t) points);
        for (int i = 0; i < points; ++i) xs[(size_t) i] = lo + (hi - lo) * (i + 0.5) / points;
        std::vector<std::future<double>> jobs;
        for (int i = 0; i < points; ++i) jobs.push_back (std::async (std::launch::async, fn, xs[(size_t) i]));
        for (int i = 0; i < points; ++i) ys[(size_t) i] = jobs[(size_t) i].get();
        // Bracket: the first grid point on the far side of the target.
        int k = 0;
        while (k < points && (ys[(size_t) k] < target) == increasing) ++k;
        if (k == 0) { hi = xs[0]; if (last) return xs[0]; continue; }
        if (k == points) { lo = xs[(size_t) points - 1]; if (last) return xs[(size_t) points - 1]; continue; }
        const double x0 = xs[(size_t) k - 1], x1 = xs[(size_t) k], y0 = ys[(size_t) k - 1], y1 = ys[(size_t) k];
        if (last)
            return std::abs (y1 - y0) > 1.0e-9 ? x0 + (target - y0) * (x1 - x0) / (y1 - y0) : 0.5 * (x0 + x1);
        lo = x0;
        hi = x1;
    }
    return 0.5 * (lo + hi);
}

// Monotonic search: finds x in [lo, hi] where fn(x) crosses `target` (fn decreasing or increasing).
template <typename Fn>
double bisect (double lo, double hi, double target, bool increasing, int steps, Fn fn)
{
    for (int i = 0; i < steps; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        const double v = fn (mid);
        if ((v < target) == increasing) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

// Highs (4-10 kHz) relative to the mids (500-2000 Hz) of the voiced frames, for stage diagnostics.
double highBalance (const Features& f, const std::vector<float>& x, int latency)
{
    const auto sp = measureSpectrum (f, x, latency);
    return bandLevel (sp, 4000.0, 10000.0) - bandLevel (sp, 500.0, 2000.0);
}

// --- Tonal fit ---------------------------------------------------------------------------------
// How far the EQ may go in total. Home recordings are often 10-15 dB darker in the presence range than a
// finished vocal, and engineers boost that much there (the de-esser and the dynamic bands keep it smooth).
constexpr double maxEqBoostDb = 12.0, maxEqCutDb = -12.0, maxBellBoostDb = 8.0;
// The most the de-esser may take from the vowels' own highs (above its split): more would dull the voice.
constexpr double maxVowelLossDb = 1.5;

struct Control
{
    enum Kind { toneBody, tonePresence, toneAir, bell, fixedBand } kind = bell;
    double freq = 1000.0, q = 1.0, gain = 0.0, minGain = -9.0, maxGain = maxBellBoostDb;
    EqBandSettings band;   // for fixed bands (resonances, hum)
};

double responseDb (const Control& c, double fs, double f, double gain)
{
    gs::Biquad b;
    switch (c.kind)
    {
        case Control::toneBody:     b.setLowShelf (fs, 200.0, gain); return dbOf (EqDesign::magnitude (b, fs, f));
        case Control::tonePresence: b.setPeak (fs, 4000.0, 0.8, gain); return dbOf (EqDesign::magnitude (b, fs, f));
        case Control::toneAir:      b.setHighShelf (fs, std::min (11000.0, 0.4 * fs), gain); return dbOf (EqDesign::magnitude (b, fs, f));
        case Control::bell:         b.setPeak (fs, c.freq, c.q, gain); return dbOf (EqDesign::magnitude (b, fs, f));
        case Control::fixedBand:
        default:
        {
            if (gain < 0.5) return 0.0;   // fixed bands: gain 1 = on, 0 = off (as when the spectrum was measured without EQ)
            std::array<gs::Biquad, 4> st;
            auto s = c.band;
            // A dynamic band is modelled at half of its range (it moves while singing).
            const double g = s.gain + (s.dynamic ? 0.5 * s.range : 0.0);
            const int n = EqDesign::design (s, fs, g, st);
            double d = 0.0;
            for (int i = 0; i < n; ++i) d += dbOf (EqDesign::magnitude (st[(size_t) i], fs, f));
            return d;
        }
    }
}

// How far the spectra are smoothed around each band (half width in bands): 1/6 octave, or wider where the
// voice's harmonics lie further apart (the window spans at least two harmonics). A long-term spectrum of a high
// voice still shows the gaps between its harmonics; the fit must follow the envelope, never fill those gaps.
// The window never reaches below the lowest sung notes: there is no voice down there to average in.
struct Smoothing { std::vector<int> lo, hi; };   // first and last band of the window around each band
Smoothing smoothingFor (double f0, double lowF0)
{
    Smoothing w { std::vector<int> ((size_t) Bands::count), std::vector<int> ((size_t) Bands::count) };
    const int floorBand = lowF0 > 0.0 ? std::max (0, (int) std::ceil (Bands::position (0.85 * lowF0))) : 0;
    for (int b = 0; b < Bands::count; ++b)
    {
        int half = 4;
        if (f0 > 0.0)
        {
            const double a = 2.0 * f0 / Bands::freq (b);   // the window's width relative to its centre
            half = std::clamp ((int) std::lround (std::log2 (0.5 * (a + std::sqrt (a * a + 4.0))) * Bands::perOctave), 4, 36);
        }
        w.lo[(size_t) b] = std::max (0, std::max (b - half, std::min (b - 4, floorBand)));
        w.hi[(size_t) b] = std::min (Bands::count - 1, b + half);
    }
    return w;
}

// Response on the analysis bands, smoothed like the measured spectra.
std::vector<double> smoothedResponse (const Control& c, double fs, double gain, const Smoothing& w)
{
    std::vector<double> raw ((size_t) Bands::count), out ((size_t) Bands::count);
    for (int b = 0; b < Bands::count; ++b) raw[(size_t) b] = Bands::freq (b) < 0.47 * fs ? responseDb (c, fs, Bands::freq (b), gain) : 0.0;
    for (int b = 0; b < Bands::count; ++b)
    {
        double s = 0.0;
        for (int k = w.lo[(size_t) b]; k <= w.hi[(size_t) b]; ++k) s += raw[(size_t) k];
        out[(size_t) b] = s / (w.hi[(size_t) b] - w.lo[(size_t) b] + 1);
    }
    return out;
}

bool solveLinear (std::vector<std::vector<double>> a, std::vector<double> b, std::vector<double>& x)
{
    const int n = (int) b.size();
    for (int col = 0; col < n; ++col)
    {
        int piv = col;
        for (int r = col + 1; r < n; ++r) if (std::abs (a[(size_t) r][(size_t) col]) > std::abs (a[(size_t) piv][(size_t) col])) piv = r;
        if (std::abs (a[(size_t) piv][(size_t) col]) < 1.0e-12) return false;
        std::swap (a[(size_t) col], a[(size_t) piv]);
        std::swap (b[(size_t) col], b[(size_t) piv]);
        for (int r = col + 1; r < n; ++r)
        {
            const double k = a[(size_t) r][(size_t) col] / a[(size_t) col][(size_t) col];
            for (int c = col; c < n; ++c) a[(size_t) r][(size_t) c] -= k * a[(size_t) col][(size_t) c];
            b[(size_t) r] -= k * b[(size_t) col];
        }
    }
    x.assign ((size_t) n, 0.0);
    for (int r = n - 1; r >= 0; --r)
    {
        double s = b[(size_t) r];
        for (int c = r + 1; c < n; ++c) s -= a[(size_t) r][(size_t) c] * x[(size_t) c];
        x[(size_t) r] = s / a[(size_t) r][(size_t) r];
    }
    return true;
}

struct TonalFit
{
    double fs = 48000.0;
    Smoothing half = smoothingFor (0.0, 0.0);
    std::vector<int> grid;              // analysis bands used
    std::vector<double> weight;         // per grid point
    std::vector<double> target;         // target curve (dB) per grid point, already scaled by the strength
    std::vector<double> measured;       // smoothed measured spectrum (dB) with the controls at `measuredGains`
    std::vector<Control> controls;
    std::vector<double> measuredGains;  // control gains when `measured` was taken

    // Error of the model at the current gains (dB, with the best level offset removed).
    std::vector<double> error (double* offsetOut = nullptr) const
    {
        std::vector<double> e (grid.size());
        std::vector<std::vector<double>> now, then;
        for (size_t j = 0; j < controls.size(); ++j)
        {
            now.push_back (smoothedResponse (controls[j], fs, controls[j].gain, half));
            then.push_back (smoothedResponse (controls[j], fs, measuredGains[j], half));
        }
        double sw = 0.0, se = 0.0;
        for (size_t i = 0; i < grid.size(); ++i)
        {
            double model = measured[i];
            for (size_t j = 0; j < controls.size(); ++j) model += now[j][(size_t) grid[i]] - then[j][(size_t) grid[i]];
            e[i] = target[i] - model;
            sw += weight[i];
            se += weight[i] * e[i];
        }
        const double offset = sw > 0.0 ? se / sw : 0.0;
        for (auto& v : e) v -= offset;
        if (offsetOut != nullptr) *offsetOut = offset;
        return e;
    }

    double rms (const std::vector<double>& e) const
    {
        double sw = 0.0, s = 0.0;
        for (size_t i = 0; i < e.size(); ++i) { sw += weight[i]; s += weight[i] * e[i] * e[i]; }
        return sw > 0.0 ? std::sqrt (s / sw) : 0.0;
    }

    // Gauss-Newton on the free control gains (fixed bands stay as they are).
    void solve (int iterations)
    {
        std::vector<size_t> free;
        for (size_t j = 0; j < controls.size(); ++j) if (controls[j].kind != Control::fixedBand) free.push_back (j);
        if (free.empty()) return;
        double sw = 0.0;
        for (double w : weight) sw += w;
        for (int it = 0; it < iterations; ++it)
        {
            double offset = 0.0;
            const auto e = error (&offset);
            const size_t n = free.size() + 1;   // + level offset
            std::vector<std::vector<double>> jac;
            for (size_t j : free)
            {
                const auto up = smoothedResponse (controls[j], fs, controls[j].gain + 0.25, half);
                const auto dn = smoothedResponse (controls[j], fs, controls[j].gain - 0.25, half);
                std::vector<double> col (grid.size());
                for (size_t i = 0; i < grid.size(); ++i) col[i] = (up[(size_t) grid[i]] - dn[(size_t) grid[i]]) / 0.5;
                jac.push_back (col);
            }
            jac.push_back (std::vector<double> (grid.size(), 1.0));
            std::vector<std::vector<double>> a (n, std::vector<double> (n, 0.0));
            std::vector<double> b (n, 0.0);
            for (size_t r = 0; r < n; ++r)
            {
                for (size_t c = 0; c < n; ++c)
                    for (size_t i = 0; i < grid.size(); ++i) a[r][c] += weight[i] * jac[r][i] * jac[c][i];
                for (size_t i = 0; i < grid.size(); ++i) b[r] += weight[i] * jac[r][i] * e[i];
            }
            // Ridge: prefer small EQ moves, and cuts over boosts (gently: a dark take needs its boost).
            for (size_t k = 0; k < free.size(); ++k)
            {
                const auto& c = controls[free[k]];
                const double lambda = sw * (c.gain > 0.0 ? 0.012 : 0.008);
                a[k][k] += lambda;
                b[k] -= lambda * c.gain;
            }
            std::vector<double> x;
            if (! solveLinear (a, b, x)) return;
            for (size_t k = 0; k < free.size(); ++k)
            {
                auto& c = controls[free[k]];
                c.gain = std::clamp (c.gain + std::clamp (x[k], -4.0, 4.0), c.minGain, c.maxGain);
            }
        }
    }

    // Combined response of every control (dB) on the analysis bands, unsmoothed.
    std::vector<double> totalResponse() const
    {
        std::vector<double> t ((size_t) Bands::count, 0.0);
        for (const auto& c : controls)
            for (int b = 0; b < Bands::count; ++b)
                if (Bands::freq (b) < 0.47 * fs) t[(size_t) b] += responseDb (c, fs, Bands::freq (b), c.gain);
        return t;
    }

    // Guardrail: the whole EQ may never boost more than `maxBoost` or cut more than `maxCut` anywhere.
    // The control that contributes most where the limit is broken is pulled back, then the rest re-fits.
    void enforceLimits (double maxBoost, double maxCut)
    {
        for (int pass = 0; pass < 12; ++pass)
        {
            const auto t = totalResponse();
            int worst = -1;
            double excess = 0.0;
            for (int b = 0; b < Bands::count; ++b)
            {
                const double e = std::max (t[(size_t) b] - maxBoost, maxCut - t[(size_t) b]);
                if (e > excess + 1.0e-3) { excess = e; worst = b; }
            }
            if (worst < 0) return;
            const bool boosting = t[(size_t) worst] > 0.0;
            size_t culprit = controls.size();
            double most = 0.0;
            for (size_t j = 0; j < controls.size(); ++j)
            {
                if (controls[j].kind == Control::fixedBand) continue;
                const double r = responseDb (controls[j], fs, Bands::freq (worst), controls[j].gain);
                if ((boosting ? r : -r) > most) { most = boosting ? r : -r; culprit = j; }
            }
            if (culprit == controls.size()) return;
            auto& c = controls[culprit];
            const double pulled = c.gain * std::max (0.0, 1.0 - (excess + 0.05) / most);
            if (boosting) c.maxGain = std::min (c.maxGain, pulled);
            else          c.minGain = std::max (c.minGain, pulled);
            c.gain = pulled;
            solve (2);
        }
    }

    // Bells for the remaining lobes of the error, biggest lobe first (empty when nothing worth a band is left).
    std::vector<Control> proposeBells() const
    {
        const auto e = error();
        // Every lobe of the error, largest first.
        struct Lobe { double area; size_t a, b; };
        std::vector<Lobe> lobes;
        size_t i = 0;
        while (i < e.size())
        {
            if (std::abs (e[i]) < 0.7) { ++i; continue; }
            const bool positive = e[i] > 0.0;
            size_t j = i;
            double area = 0.0;
            while (j < e.size() && std::abs (e[j]) >= 0.7 && (e[j] > 0.0) == positive) { area += weight[j] * std::abs (e[j]) / Bands::perOctave * 2.0; ++j; }
            const double f0 = Bands::freq (grid[i]), f1 = Bands::freq (grid[j - 1]);
            if (area >= 0.35 && f1 >= 150.0 && f0 <= 10000.0) lobes.push_back ({ area, i, j });
            i = j;
        }
        std::sort (lobes.begin(), lobes.end(), [] (const Lobe& x, const Lobe& y) { return x.area > y.area; });
        std::vector<Control> bells;
        for (const auto& lobe : lobes)
        {
            double sw = 0.0, sl = 0.0, se = 0.0;
            for (size_t k = lobe.a; k < lobe.b; ++k)
            {
                const double w = std::abs (e[k]);
                sw += w;
                sl += w * std::log2 (Bands::freq (grid[k]));
                se += e[k];
            }
            const double centre = std::clamp (std::pow (2.0, sl / sw), 150.0, 10000.0);
            // Never stack a bell on another one: that lobe is already as far as the limits allow. The next
            // lobe (for example the low mids after the presence) still gets its band.
            bool taken = false;
            for (const auto& c : controls)
                if (c.kind == Control::bell && std::abs (std::log2 (c.freq / centre)) < 0.25) taken = true;
            // In the lows the long-term spectrum still shows the gaps between the sung harmonics: no narrow
            // bands there, and no boosts (the body shelf does that).
            if (taken || (se > 0.0 && centre < 250.0)) continue;
            bells.push_back (makeBell (lobe.a, lobe.b, centre, se));
        }
        return bells;
    }

    Control makeBell (size_t bestA, size_t bestB, double centre, double se) const
    {
        const double width = std::clamp (std::log2 (Bands::freq (grid[bestB - 1]) / Bands::freq (grid[bestA])) + 1.0 / 12.0, 1.0 / 3.0, 2.5);
        const double r = std::pow (2.0, width);
        Control bell;
        bell.kind = Control::bell;
        bell.freq = centre;
        bell.q = std::clamp (std::sqrt (r) / (r - 1.0), 0.5, centre < 500.0 ? 1.5 : 4.0);
        bell.gain = std::clamp (1.1 * se / (double) (bestB - bestA), -9.0, maxBellBoostDb);
        bell.minGain = -9.0;
        bell.maxGain = maxBellBoostDb;
        return bell;
    }
};

// Smoothed spectrum (power average) on the fit grid.
std::vector<double> onGrid (const Spectrum& s, const TonalFit& tf)
{
    std::vector<double> out;
    for (int b : tf.grid)
    {
        double sum = 0.0;
        int n = 0;
        for (int k = tf.half.lo[(size_t) b]; k <= tf.half.hi[(size_t) b]; ++k)
            if (s[(size_t) k] > emptyDb + 1.0f) { sum += std::pow (10.0, s[(size_t) k] / 10.0); ++n; }
        out.push_back (n > 0 ? 10.0 * std::log10 (sum / n + 1.0e-30) : (double) emptyDb);
    }
    return out;
}

// Band-pass level of `x` (dB) during voiced frames, with the ProEq side-chain envelope (5 ms / 120 ms).
float bandEnvelopeMedian (const Features& f, const std::vector<float>& x, int latency, double freq, double q)
{
    gs::Biquad bp;
    bp.setBandPass (f.fs, std::clamp (freq, 20.0, 0.45 * f.fs), std::clamp (q, 0.3, 8.0));
    const double att = gs::timeCoef (0.005, f.fs), rel = gs::timeCoef (0.120, f.fs);
    double env = 0.0;
    std::vector<float> levels;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double s = bp.process (x[i]);
        const double p = s * s;
        env = (p > env ? att : rel) * (env - p) + p;
        if (i % (size_t) f.hop != 0) continue;
        const int64_t frame = ((int64_t) i - latency) / f.hop;
        if (frame >= 0 && frame < (int64_t) f.classes.size() && f.classes[(size_t) frame] == FrameClass::voiced)
            levels.push_back ((float) (10.0 * std::log10 (env + 1.0e-14)));
    }
    return percentile (levels, 0.5);
}

// The silent parts of the take, joined with short crossfades (for learning the noise print).
std::vector<float> pausesOf (const Features& f, const std::vector<float>& x)
{
    std::vector<float> out;
    const int n = (int) f.classes.size();
    const int fade = std::max (8, (int) (0.003 * f.fs));
    int i = 0;
    while (i < n)
    {
        if (f.classes[(size_t) i] != FrameClass::silence) { ++i; continue; }
        int j = i;
        while (j < n && f.classes[(size_t) j] == FrameClass::silence) ++j;
        if (j - i >= 8)   // 80 ms or longer; keep a frame of margin on both sides
        {
            const size_t a = (size_t) (i + 1) * (size_t) f.hop, b = std::min (x.size(), (size_t) (j - 1) * (size_t) f.hop);
            for (size_t k = a; k < b; ++k)
            {
                const size_t pos = k - a, len = b - a;
                float g = 1.0f;
                if (pos < (size_t) fade) g = (float) pos / (float) fade;
                if (len - pos <= (size_t) fade) g = std::min (g, (float) (len - pos) / (float) fade);
                out.push_back (x[k] * g);
            }
        }
        i = j;
    }
    return out;
}
} // namespace

Result optimise (const Recording& rec, const Features& f, const Request& req, const std::atomic<bool>* cancel)
{
    const double started = juce::Time::getMillisecondCounterHiRes();
    Result result;
    if (! f.valid)
    {
        result.problem = f.problem.isNotEmpty() ? f.problem : juce::String ("The take could not be analysed.");
        return result;
    }
    auto stop = [cancel] { return cancel != nullptr && cancel->load(); };
    double lastMark = started;
    auto debug = [&result, &req] (const juce::String& line) { if (req.diagnostics) result.debug.add (line); };
    auto mark = [&result, &lastMark] (const char* stage)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        result.timings.push_back ({ stage, (now - lastMark) * 0.001 });
        lastMark = now;
    };
    const double fs = f.fs;
    // The style, scaled by the intensity: tonal character and compression grow or shrink together.
    StyleTarget style = targetFor (req.presetName, req.presetCategory);
    {
        const float k = std::clamp (req.intensity, 0.0f, 2.0f);
        for (float* v : { &style.body, &style.warmth, &style.box, &style.mid, &style.presence, &style.brilliance, &style.air }) *v *= k;
        style.c1GrDb = std::max (1.0f, style.c1GrDb * (0.5f + 0.5f * k));
        style.c2GrDb = std::max (1.0f, style.c2GrDb * (0.5f + 0.5f * k));
    }
    // The tonal target: the style's curve, or a reference song / a cappella.
    std::vector<float> referenceCurve;
    if (req.hasReference)
    {
        // Band values of the reference (1/6 octave), smoothed: 1 octave for a full mix (only the
        // broad balance survives a mix), 1/3 octave for a vocal stem.
        const int half = req.referenceIsMix ? 3 : 1;
        for (int b = 0; b < gs::learnBands; ++b)
        {
            double sum = 0.0;
            int n = 0;
            for (int k = std::max (0, b - half); k <= std::min (gs::learnBands - 1, b + half); ++k) { sum += req.reference[(size_t) k]; ++n; }
            referenceCurve.push_back ((float) (sum / n));
        }
    }
    auto targetAt = [&] (double freq) -> double
    {
        const double own = targetCurveDb (style, freq, f.lowF0);
        if (referenceCurve.empty()) return own;
        const double pos = std::clamp (6.0 * std::log2 (freq / gs::learnBandFreq (0)), 0.0, (double) gs::learnBands - 1.001);
        const int i = (int) pos;
        const double ref = referenceCurve[(size_t) i] + (pos - i) * (referenceCurve[(size_t) i + 1] - referenceCurve[(size_t) i]);
        // Below the voice the reference says nothing about the singer: keep the voice's own roll-off there.
        const double rollOff = own - targetCurveDb (style, std::max (freq, 0.85 * std::max (110.0f, f.lowF0)), f.lowF0);
        return (req.referenceIsMix ? 0.5 * own + 0.5 * ref : ref) + rollOff;
    };
    result.styleName = style.name;
    result.suggestion = suggestStyle (f);
    Settings s (req.current, req.locked);
    auto& report = result.report;
    auto add = [&report] (ReportLine::Kind k, const juce::String& found, const juce::String& action) { report.push_back ({ found, action, k }); };

    // --- The take ------------------------------------------------------------------------------
    {
        juce::String range;
        if (f.lowF0 > 0.0f)
            range = noteName ((float) (69.0 + 12.0 * std::log2 (f.lowF0 / 440.0))) + " - " + noteName ((float) (69.0 + 12.0 * std::log2 (f.highF0 / 440.0)));
        const juce::String type = f.medianF0 <= 0.0f ? juce::String ("Voice") : f.medianF0 < 130.0f ? juce::String ("Low voice")
                                : f.medianF0 < 200.0f ? juce::String ("Mid-low voice") : f.medianF0 < 300.0f ? juce::String ("Mid-high voice") : juce::String ("High voice");
        add (ReportLine::info, type + (range.isNotEmpty() ? " (" + range + ")" : juce::String()) + ", " + juce::String (juce::roundToInt (f.voicedSec)) + " s of singing",
             "Style target: " + style.name);
    }
    if (f.clippedSamples > 20)
        add (ReportLine::warning, "The recording clips (" + juce::String (f.clippedSamples) + " samples)",
             "Lower the gain on your audio interface and record again: clipping cannot be undone.");
    if (f.voicedDb < -45.0f)
        add (ReportLine::warning, "Very quiet recording (" + db (f.voicedDb) + "FS)", "Raise the interface gain for less noise. The input level was raised for you.");

    // --- Input level ---------------------------------------------------------------------------
    const double inputDb = std::clamp (-20.0 - (double) f.voicedPowerDb, -24.0, 24.0);
    s.set (pInput, inputDb);
    const double gainDb = s.get (pInput);

    // --- Cleanup (the repair modules; locked ones keep their settings) ------------------------------
    std::vector<float> noisePrint = req.noisePrint;
    const bool cleanupFree = ! s.isLocked ({ MType::cleanEq, 0 });
    {
        // Low cut just below the lowest notes, firmer when there is rumble or strong proximity bass.
        double hpf = f.lowF0 > 0.0f ? std::clamp (0.75 * f.lowF0, 60.0, 160.0) : 90.0;
        if (f.bassExcessDb > 6.0f) hpf = std::min (160.0, hpf * 1.15);
        const bool rumble = f.rumbleDb > -3.0f;
        s.set (pHpf, hpf);
        s.set (pHpfSlope, rumble ? 2 : 1);
        if (rumble) add (ReportLine::fix, "Low rumble in the pauses (" + db (f.rumbleDb) + ")", "Low cut " + hz (hpf) + ", 24 dB/oct");

        // Noise.
        if (f.silenceSec >= 0.3f)
        {
            // Gentle: the singing masks the noise, and a strong denoise also takes the quiet top of the voice
            // (its air) with it. 44 dB+ is a clean studio take.
            double amount = std::clamp ((44.0 - f.snrDb) / 40.0, 0.0, 0.5) * style.denoiseScale;
            if (amount < 0.08) amount = 0.0;
            bool learned = false;
            if (amount > 0.0 && f.silenceSec >= 1.0f && ! s.isLocked ({ MType::denoise, 0 }))
            {
                // Learn the exact noise print from the pauses, through the real cleaner.
                auto pauses = pausesOf (f, rec.voice);
                if (pauses.size() >= (size_t) (0.8 * fs))
                {
                    auto engine = std::make_unique<VocalEngine>();
                    engine->prepare (fs);
                    Values v = s.values();
                    Chain only;
                    only.add ({ MType::denoise, 0 });
                    setChain (v, only);
                    v[pDenoiseOn] = 1;
                    v[pTracking] = 0;
                    const double learnSeconds = (double) pauses.size() / fs - 0.1;
                    engine->getSpectral().startLearning (learnSeconds);
                    pauses.resize (pauses.size() + (size_t) (0.2 * fs), 0.0f);
                    std::vector<float> outL (512), outR (512);
                    for (size_t pos = 0; pos < pauses.size(); pos += 512)
                    {
                        const int n = (int) std::min<size_t> (512, pauses.size() - pos);
                        engine->process (pauses.data() + pos, nullptr, nullptr, nullptr, n, outL.data(), outR.data(), v, Context {});
                    }
                    if (engine->getSpectral().hasProfile())
                    {
                        noisePrint = engine->getSpectral().getProfile();
                        result.noisePrint = noisePrint;
                        learned = true;
                    }
                }
            }
            s.set (pDenoise, amount * 100.0);
            s.set (pDenoiseMode, learned ? 1 : 0);
            if (amount > 0.0)
                add (ReportLine::fix, "Background noise " + db (f.floorDb) + "FS (" + juce::String (juce::roundToInt (f.snrDb)) + " dB below the voice)",
                     "Denoise " + juce::String (juce::roundToInt (amount * 100.0)) + "%" + (learned ? ", with a noise print learned from your pauses" : ""));
            else
                add (ReportLine::info, "Clean recording: noise " + juce::String (juce::roundToInt (f.snrDb)) + " dB below the voice", "No denoise needed");

            // Gate: only when noise and singing are far apart; it turns down, never mutes.
            // The gate follows peaks: its threshold has to clear the noise's peaks (floorDb is the quietest 5 % of the
            // take; the noise peaks reach about 14 dB above it) so it does not chatter in the pauses, and stay clearly
            // below the soft singing. No room between: no gate.
            const double gateLow = (double) f.floorDb + 14.0, gateHigh = (double) f.softDb - 6.0;
            if (f.snrDb >= 20.0f && gateHigh >= gateLow)
            {
                const double thr = std::clamp (std::min ((double) f.floorDb + 0.4 * (f.softDb - f.floorDb), (double) f.softDb - 15.0),
                                               gateLow, gateHigh) + gainDb;
                s.set (pGate, thr);
                s.set (pGateRange, style.id == "natural" || style.id == "ballad" ? 12.0 : 18.0);
            }
            else
                s.set (pGate, -80.0);
        }
        else
        {
            s.set (pDenoise, 0.0);
            s.set (pGate, -80.0);
            add (ReportLine::info, "No pauses in the take", "Noise could not be measured. Tip: leave 2 seconds of silence when you analyse.");
        }

        // Room.
        if (f.roomDecaySec > 0.35f)
        {
            const double amount = std::clamp ((f.roomDecaySec - 0.3) / 0.9, 0.1, 0.6);
            s.set (pDeroom, amount * 100.0);
            s.set (pDeroomTime, std::clamp ((double) f.roomDecaySec, 0.2, 3.0));
            add (ReportLine::fix, "Room reverb about " + juce::String (f.roomDecaySec, 1) + " s", "De-Room " + juce::String (juce::roundToInt (amount * 100.0)) + "%");
        }
        else
            s.set (pDeroom, 0.0);

        // Mouth noises, plosives, breaths.
        const double declick = f.clicksPerMin > 20.0f ? 45.0 : f.clicksPerMin > 6.0f ? 25.0 : 0.0;
        s.set (pDeclick, declick);
        if (declick > 0.0) add (ReportLine::fix, "Mouth clicks (" + juce::String (juce::roundToInt (f.clicksPerMin)) + " per minute)", "De-Click " + juce::String (juce::roundToInt (declick)) + "%");
        const double plosive = f.plosivesPerMin > 2.0f ? std::clamp (40.0 + 2.0 * f.plosiveDb, 40.0, 80.0) : 25.0;
        s.set (pDeplosive, plosive);
        s.set (pDeplosiveFreq, f.lowF0 > 0.0f && f.lowF0 < 100.0f ? 70.0 : 90.0);
        if (f.plosivesPerMin > 2.0f) add (ReportLine::fix, "P and B pops (" + juce::String (juce::roundToInt (f.plosivesPerMin)) + " per minute)", "De-Plosive " + juce::String (juce::roundToInt (plosive)) + "%");
        if (f.breathRelDb > -90.0f)
        {
            const double needed = f.breathRelDb - style.breathTargetDb;
            const double amount = std::clamp (needed / 30.0, 0.0, 0.8);
            s.set (pBreath, amount * 100.0);
            if (amount > 0.05)
                add (ReportLine::fix, "Breaths " + juce::String (juce::roundToInt (-f.breathRelDb)) + " dB below the voice", "Turned down " + juce::String (juce::roundToInt (needed)) + " dB (breaths stay natural)");
        }
        else
            s.set (pBreath, 15.0);

        // Harsh resonances that come and go: the spectral smoother.
        const double smooth = f.harshDynDb >= 3.0f ? std::clamp (20.0 + 5.0 * f.harshDynDb, 25.0, 45.0) : 12.0;
        s.set (pSmooth, smooth);
        s.set (pSmoothMode, 0);
        if (f.harshDynDb >= 3.0f) add (ReportLine::fix, "Gets harsh when loud (" + db (f.harshDynDb) + " around " + hz (f.harshFreq) + ")", "Smooth " + juce::String (juce::roundToInt (smooth)) + "% and a dynamic EQ band");

        // Ride: evens out loud and quiet phrases before the compressors.
        const double target = std::clamp ((double) f.voicedPowerDb + gainDb, -30.0, -10.0);
        s.set (pRideTarget, target);
        s.set (pRideSpeed, 400.0);
        const double ride = f.phraseSdDb > 2.5f ? std::clamp ((f.phraseSdDb - 1.5) / 5.0, 0.15, 0.7) * style.rideScale : 0.15;
        s.set (pRide, ride * 100.0);
        s.set (pTame, 0.0);   // resonances are handled precisely by the EQ below
    }

    // --- Tune ------------------------------------------------------------------------------------
    if (! s.isLocked ({ MType::tune, 0 }))
    {
        if (f.key >= 0)
        {
            s.set (pKey, f.key);
            const int scale = juce::roundToInt (s.get (pScale));
            if (scale <= 2) s.set (pScale, f.minor ? 2 : 1);
        }
        s.set (pTuneRef, f.refHz);
        const float tune0 = s.get (pTune);
        if (style.naturalTune && tune0 > 0.0f && tune0 <= 60.0f && f.intonationCents > 0.0f)
        {
            s.set (pTune, std::clamp ((double) tune0 * std::clamp (f.intonationCents / 18.0, 0.6, 1.8), 10.0, 70.0));
            s.set (pHumanize, f.vibratoShare >= 0.3f ? 40.0 : 20.0);
            s.set (pFlex, f.speechLike ? 60.0 : 15.0);
            s.set (pVibrato, 100.0);
        }
        static const char* keys[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        juce::String found = f.key >= 0 ? juce::String ("Key ") + keys[f.key] + (f.minor ? " minor" : " major") : juce::String ("Key not clear from the take");
        if (f.intonationCents > 0.0f)
        {
            const int cents = juce::roundToInt (f.intonationCents);
            found << ", held notes " << cents << (cents == 1 ? " cent" : " cents") << " off on average";
        }
        juce::String action = "Tune " + juce::String (juce::roundToInt (s.get (pTune))) + "%";
        if (std::abs (f.refHz - 440.0f) > 0.5f) action << ", reference A4 = " << juce::String (f.refHz, 1) << " Hz";
        add (ReportLine::fix, found, action);
    }

    // --- The chain: the repair modules this take needs --------------------------------------------------
    // Added where they usually go; a chain built by hand is never changed (the report says what would help).
    {
        Chain c = chainOf (s.values());
        const auto before = c;
        auto need = [&] (MType t, bool needed, const juce::String& what)
        {
            const ModuleRef m { t, 0 };
            if (! needed || c.contains (m)) return;
            if (req.orderManual)
            {
                add (ReportLine::info, what + " would help this take", juce::String ("Add ") + typeInfo (t).name + " to your chain");
                return;
            }
            c.insert (smartInsertIndex (c, t), m);
            s.set (onParamOf (m), 1);
            s.set (mixParamOf (m), 100);
        };
        need (MType::cleanEq, true, "The low cut and the tone clean-up");
        need (MType::declick, s.get (pDeclick) > 0.0f, "Removing the mouth clicks");
        need (MType::denoise, s.get (pDenoise) > 0.0f || s.get (pDeroom) > 0.0f || f.harshDynDb >= 3.0f, "Removing the noise, room or harshness");
        need (MType::gate, s.get (pGate) > -79.5f, "A gate between the phrases");
        need (MType::plosive, f.plosivesPerMin > 2.0f, "Catching the P and B pops");
        need (MType::breath, s.get (pBreath) > 5.0f, "Turning the breaths down");
        need (MType::ride, f.phraseSdDb > 2.5f, "Riding the level of the phrases");
        if (c != before) s.setChain (c);
    }
    const Chain chainNow = chainOf (s.values());
    const auto roles = rolesOf (chainNow, s.values());
    const auto c1 = compParams (roles.peak), c2 = compParams (roles.level);
    const auto ds = deessParams (roles.deess);
    const bool hasC1 = roles.peak.valid() && ! s.isLocked (roles.peak), hasC2 = roles.level.valid() && ! s.isLocked (roles.level);

    mark ("cleanup and tune decisions");
    // --- Pre-render: the take through the real chain up to the tone/dynamics section ------------
    std::vector<float> tap;
    int latency = 0;
    // The take runs through the chain up to the section; Clean EQ is measured in the section.
    const auto section = sectionOf (chainNow, s.values());
    const int tapIndex = section.first >= 0 ? section.first : chainNow.size;
    auto preValues = [&] (Values v)
    {
        v[pCleanEqOn] = 0;
        v[pTracking] = 0;
        return v;
    };
    {
        auto engine = std::make_unique<VocalEngine>();
        engine->prepare (fs);
        if (! noisePrint.empty()) engine->setNoiseProfile (noisePrint);
        tap.reserve (rec.voice.size());
        engine->setSectionTap (&tap, true, tapIndex);
        Context ctx;
        ctx.bpm = req.bpm;
        std::vector<float> outL (512), outR (512);
        const Values v = preValues (s.values());
        for (size_t pos = 0; pos < rec.voice.size(); pos += 512)
        {
            const int n = (int) std::min<size_t> (512, rec.voice.size() - pos);
            const float* beat = rec.beat.size() == rec.voice.size() ? rec.beat.data() + pos : nullptr;
            engine->process (rec.voice.data() + pos, nullptr, beat, nullptr, n, outL.data(), outR.data(), v, ctx);
            if ((pos & 0xffff) == 0 && stop()) return result;
        }
        latency = engine->getSectionTapLatency();
    }
    mark ("pre-render");
    const auto chunksVoiced = voicedChunks (f, tap.size(), latency);
    if (req.diagnostics)
    {
        debug ("high balance: raw " + juce::String (highBalance (f, rec.voice, 0), 1) + " dB, section input " + juce::String (highBalance (f, tap, latency), 1) + " dB");
        // Which cleaner costs the highs? Render the pre-chain with each one off.
        for (auto [param, name] : { std::pair<int, const char*> { pDeclick, "de-click" }, { pDenoise, "denoise" }, { pBreath, "breath" },
                                    { pSmooth, "smooth" }, { pDeroom, "de-room" }, { pGate, "gate" }, { pDeplosive, "de-plosive" } })
        {
            Values v = preValues (s.values());
            v[(size_t) param] = param == pGate ? -80.0f : 0.0f;
            auto engine = std::make_unique<VocalEngine>();
            engine->prepare (fs);
            if (! noisePrint.empty()) engine->setNoiseProfile (noisePrint);
            std::vector<float> t2;
            engine->setSectionTap (&t2, true, tapIndex);
            std::vector<float> oL (512), oR (512);
            for (size_t pos = 0; pos < rec.voice.size(); pos += 512)
            {
                const int n = (int) std::min<size_t> (512, rec.voice.size() - pos);
                engine->process (rec.voice.data() + pos, nullptr, nullptr, nullptr, n, oL.data(), oR.data(), v, Context {});
            }
            debug (juce::String ("  without ") + name + ": " + juce::String (highBalance (f, t2, latency), 1) + " dB");
        }
    }
    debug ("sibilance: raw " + juce::String (f.sibRatioDb, 1) + ", section input " + juce::String (measureSibilance (f, tap, latency), 1));

    // Resonances for the tamers (only used when the user keeps Tame on).
    std::array<gs::Resonance, 3> tamerRes {};
    {
        const float full = bandLevel (f.voiced, 60.0, 16000.0) + 10.0f * std::log10 ((float) Bands::count);
        for (size_t i = 0; i < std::min<size_t> (3, f.resonances.size()); ++i)
        {
            const auto& r = f.resonances[i];
            tamerRes[i] = { r.freq, spectrumAt (f.voiced, r.freq) - full - r.excessDb, r.excessDb };
        }
    }

    // --- Clean tone: dynamic mud / boxy / nasal cuts where the voice has too much -----------------
    const double fitLow = std::max ({ 90.0, f.lowF0 > 0.0f ? 0.9 * f.lowF0 : 100.0, 1.3 * s.get (pHpf) });
    const double fitHigh = std::min (14000.0, 0.42 * fs);
    TonalFit fit;
    fit.fs = fs;
    fit.half = smoothingFor (f.medianF0, f.lowF0);
    for (int b = 0; b < Bands::count; b += 2)
    {
        const double hzb = Bands::freq (b);
        if (hzb < fitLow || hzb > fitHigh || f.voiced[(size_t) b] <= emptyDb + 1.0f) continue;
        fit.grid.push_back (b);
        fit.weight.push_back (hzb >= 200.0 && hzb <= 5000.0 ? 1.0 : hzb <= 10000.0 ? 0.6 : 0.35);
    }
    const double strength = style.tonalStrength * std::clamp ((double) f.confidence, 0.8, 1.0);
    auto targetOnGrid = [&] (const std::vector<double>& measured)
    {
        // Follow the target by `strength`: aim part of the way from the measured shape to the target shape.
        std::vector<double> t;
        double sw = 0.0, off = 0.0;
        for (size_t i = 0; i < fit.grid.size(); ++i)
        {
            sw += fit.weight[i];
            off += fit.weight[i] * (targetAt (Bands::freq (fit.grid[i])) - measured[i]);
        }
        off /= std::max (1.0e-9, sw);
        for (size_t i = 0; i < fit.grid.size(); ++i)
        {
            const double full = targetAt (Bands::freq (fit.grid[i])) - off;
            t.push_back (measured[i] + strength * (full - measured[i]));
        }
        return t;
    };
    if (fit.grid.size() < 20)
    {
        result.problem = "The take has too little usable singing for the tone analysis.";
        return result;
    }

    const bool eqFree = roles.toneEq.valid() && ! s.isLocked (roles.toneEq) && ! s.isLocked (roles.cleanUpEq);
    const bool eqSplit = roles.cleanUpEq != roles.toneEq;
    const auto tapSpectrum = onGrid (measureSpectrum (f, tap, latency), fit);
    const double errorBefore = [&]
    {
        TonalFit probe = fit;
        probe.measured = tapSpectrum;
        std::vector<double> full;
        for (size_t i = 0; i < fit.grid.size(); ++i) full.push_back (targetAt (Bands::freq (fit.grid[i])));
        probe.target = full;
        return probe.rms (probe.error());
    }();

    if (cleanupFree)
    {
        // Where does the take exceed the target most in the low mids? Put the dynamic cleaners there.
        const auto target = targetOnGrid (tapSpectrum);
        auto lobe = [&] (double lo, double hi, double& freqOut) -> double
        {
            double best = 0.0;
            for (size_t i = 0; i < fit.grid.size(); ++i)
            {
                const double hzb = Bands::freq (fit.grid[i]);
                if (hzb < lo || hzb > hi) continue;
                const double excess = tapSpectrum[i] - target[i];
                if (excess > best) { best = excess; freqOut = hzb; }
            }
            return best;
        };
        double mudF = std::clamp (f.medianF0 > 0.0f ? 1.6 * f.medianF0 : 250.0, 180.0, 400.0), boxF = 550.0, nasF = 1000.0;
        const double mud = lobe (150.0, 450.0, mudF), box = lobe (350.0, 900.0, boxF), nas = lobe (800.0, 2000.0, nasF);
        s.set (pMudFreq, mudF);
        s.set (pMudAmt, std::clamp (0.5 * mud, 1.0, 4.0));
        s.set (pBoxyFreq, boxF);
        s.set (pBoxyAmt, std::clamp (0.4 * box, 0.5, 3.0));
        s.set (pNasalFreq, nasF);
        s.set (pNasalAmt, std::clamp (0.4 * nas, 0.5, 3.0));
    }

    // --- EQ: fixed bands for hum and resonances, then the tonal fit ---------------------------------
    std::vector<Control> fixedBands;
    if (eqFree)
    {
        s.set (pEqSolo, 0);
        for (const auto eq : { roles.cleanUpEq, roles.toneEq })
        {
            s.set (onParamOf (eq), 1);
            for (int b = 0; b < numEqBands; ++b)
            {
                s.set (eqParamOf (eq.inst, b, eqOn), 0);
                s.set (eqParamOf (eq.inst, b, eqFollow), 0);
                s.set (eqParamOf (eq.inst, b, eqDyn), 0);
            }
        }
        for (int p : { (int) pMatchLow, (int) pMatchLowMid, (int) pMatchMid, (int) pMatchHigh }) s.set (p, 0.0);

        // Mains hum: narrow notches on the strongest harmonics above the low cut.
        if (f.humHz > 0.0f)
        {
            std::vector<std::pair<float, int>> harmonics;
            for (int h = 1; h <= 4; ++h)
                if (f.humProminence[(size_t) h - 1] >= 10.0f && f.humHz * h > 0.8 * s.get (pHpf)) harmonics.push_back ({ f.humProminence[(size_t) h - 1], h });
            std::sort (harmonics.rbegin(), harmonics.rend());
            juce::StringArray notched;
            for (size_t k = 0; k < std::min<size_t> (2, harmonics.size()); ++k)
            {
                Control c;
                c.kind = Control::fixedBand;
                c.band.on = true;
                c.band.type = notch;
                c.band.freq = f.humHz * (float) harmonics[k].second;
                c.band.q = 10.0f;
                fixedBands.push_back (c);
                notched.add (hz (c.band.freq));
            }
            add (ReportLine::fix, "Mains hum at " + juce::String (juce::roundToInt (f.humHz)) + " Hz",
                 notched.isEmpty() ? juce::String ("Removed by the low cut") : "Notch filters at " + notched.joinIntoString (", "));
        }

        // Resonances: narrow cuts, dynamic when they only ring out on loud notes.
        std::vector<float> eqInput;
        {
            const auto run = runSection (s.values(), gCleanup, tap, fs, tamerRes);
            eqInput = run.out;
        }
        for (const auto& r : f.resonances)
        {
            if (fixedBands.size() >= 5) break;
            const double cut = std::min (0.9 * r.excessDb, 9.0);
            if (cut < 2.5) continue;
            Control c;
            c.kind = Control::fixedBand;
            c.band.on = true;
            c.band.type = bell;
            c.band.freq = r.freq;
            c.band.q = r.q;
            if (r.levelDependent)
            {
                c.band.dynamic = true;
                c.band.gain = (float) (-0.35 * cut);
                c.band.range = (float) (-0.65 * cut);
                c.band.threshold = bandEnvelopeMedian (f, eqInput, latency, r.freq, r.q);
            }
            else
                c.band.gain = (float) -cut;
            fixedBands.push_back (c);
            add (ReportLine::fix, "Resonance at " + hz (r.freq) + " (" + db (r.excessDb) + (r.levelDependent ? ", on loud notes" : "") + ")",
                 "EQ cut " + db (-cut) + ", Q " + juce::String (r.q, 1) + (r.levelDependent ? ", dynamic" : ""));
        }
        // Harshness that only comes with loud singing: a dynamic band on top of the smoother.
        if (f.harshDynDb >= 3.0f && fixedBands.size() < 5)
        {
            Control c;
            c.kind = Control::fixedBand;
            c.band.on = true;
            c.band.type = bell;
            c.band.freq = f.harshFreq;
            c.band.q = 1.4f;
            c.band.dynamic = true;
            c.band.gain = 0.0f;
            c.band.range = (float) -std::min (6.0, (double) f.harshDynDb);
            c.band.threshold = bandEnvelopeMedian (f, eqInput, latency, f.harshFreq, 1.4);
            fixedBands.push_back (c);
        }
    }
    if (stop()) return result;

    // Tone controls + free bells, fitted to the measured spectrum of what enters the EQ. With two AI EQs the
    // corrective bands go to the Clean-Up EQ and the tonal bells to the Tone EQ.
    const int freeBands = eqSplit ? numEqBands : numEqBands - (int) fixedBands.size();
    auto writeEq = [&roles, eqSplit] (Settings& st, const TonalFit& tf)
    {
        int slotC = 0, slotT = 0;
        for (const auto& c : tf.controls)
        {
            if (c.kind == Control::toneBody) st.set (pToneBody, c.gain);
            else if (c.kind == Control::tonePresence) st.set (pTonePresence, c.gain);
            else if (c.kind == Control::toneAir) st.set (pToneAir, c.gain);
            else
            {
                const bool corrective = eqSplit && c.kind == Control::fixedBand;
                const int inst = corrective ? roles.cleanUpEq.inst : roles.toneEq.inst;
                int& slot = corrective ? slotC : slotT;
                if (slot >= numEqBands) continue;
                const auto band = c.kind == Control::fixedBand ? c.band : EqBandSettings { true, false, bell, 1, (float) c.freq, (float) c.gain, (float) c.q, -24.0f, -4.0f };
                st.set (eqParamOf (inst, slot, eqOn), 1);
                st.set (eqParamOf (inst, slot, eqType), band.type);
                st.set (eqParamOf (inst, slot, eqFreq), band.freq);
                st.set (eqParamOf (inst, slot, eqGain), band.gain);
                st.set (eqParamOf (inst, slot, eqQ), band.q);
                st.set (eqParamOf (inst, slot, eqDyn), band.dynamic ? 1 : 0);
                st.set (eqParamOf (inst, slot, eqThr), band.threshold);
                st.set (eqParamOf (inst, slot, eqRange), band.range);
                ++slot;
            }
        }
    };
    auto applyEq = [&] (const TonalFit& tf) { writeEq (s, tf); };

    std::vector<float> eqOut;
    if (eqFree)
    {
        // Spectrum at the EQ input (after the clean tone stage).
        const auto run = runSection (s.values(), gCleanup, tap, fs, tamerRes);
        fit.measured = onGrid (measureSpectrum (f, run.out, latency), fit);
        fit.target = targetOnGrid (fit.measured);
        fit.controls.clear();
        for (auto k : { Control::toneBody, Control::tonePresence, Control::toneAir })
        {
            Control c;
            c.kind = k;
            // Within the knob's own range (the model must never assume more than the knob can do).
            const auto& knob = paramTable()[(size_t) (k == Control::toneBody ? pToneBody : k == Control::tonePresence ? pTonePresence : pToneAir)];
            c.minGain = std::max (-6.0, (double) knob.min);
            c.maxGain = std::min (k == Control::toneBody ? 6.0 : 10.0, (double) knob.max);
            fit.controls.push_back (c);
        }
        for (auto c : fixedBands)
        {
            c.gain = 1.0;   // on in the model
            fit.controls.push_back (c);
        }
        fit.measuredGains.assign (fit.controls.size(), 0.0);   // the spectrum was measured without any EQ
        fit.solve (6);
        fit.enforceLimits (maxEqBoostDb, maxEqCutDb);
        // Free bells, one at a time: the bells for the three biggest lobes are each fitted together with
        // everything else (in parallel), and the one that helps most is kept. The biggest lobe is not always the
        // best band: a cut in the upper mids can free the presence shelf to lift the highs.
        for (int added = 0; added < std::min (4, freeBands); ++added)
        {
            auto bells = fit.proposeBells();
            if (bells.size() > 3) bells.resize (3);
            std::vector<std::future<TonalFit>> trials;
            for (const auto& bell : bells)
                trials.push_back (std::async (std::launch::async, [&fit, bell]
                {
                    TonalFit trial = fit;
                    trial.controls.push_back (bell);
                    trial.measuredGains.push_back (0.0);
                    trial.solve (6);
                    trial.enforceLimits (maxEqBoostDb, maxEqCutDb);
                    return trial;
                }));
            const double before = fit.rms (fit.error());
            double best = before - 0.1;   // a band has to be worth it
            std::optional<TonalFit> winner;
            for (auto& t : trials)
            {
                auto trial = t.get();
                const double e = trial.rms (trial.error());
                if (e < best) { best = e; winner = std::move (trial); }
            }
            if (! winner) break;
            fit = std::move (*winner);
        }
        applyEq (fit);
    }

    mark ("EQ fit");
    // --- Closed loop -------------------------------------------------------------------------------
    // First the de-esser and compressor thresholds are searched on the real stages; then the whole
    // section is rendered and measured, and EQ, de-esser and compressors are corrected from what was
    // measured (at most three rounds).
    const bool deessFree = roles.deess.valid() && ! s.isLocked (roles.deess), dynFree = hasC1 || hasC2;
    const bool deessActive = deessFree && f.sibilantSec >= 0.2f;
    double tonalError = errorBefore, intendedError = errorBefore, sibFinal = -100.0, c1Final = 0.0, c2Final = 0.0;
    double deessLowest = -30.0;   // the lowest threshold the vowels allow
    bool deessToTarget = false;   // false: the take was already smooth, the de-esser only guards
    int deessLowered = 0;         // how often the de-esser was moved down for S energy below its split
    if (stop()) return result;
    eqOut = runSection (s.values(), gCleanup | gEq, tap, fs, tamerRes).out;
    mark ("EQ render");

    // Compressors first: they lift the S sounds relative to the vowels (vowels are compressed, the
    // quieter S sounds are not), so the de-esser has to be judged after them.
    const double scHpf = std::clamp (f.lowF0 > 0.0f ? 0.9 * f.lowF0 : 90.0, 60.0, 150.0);
    if (dynFree)
    {
        // The AI Peak compressor catches the loud peaks fast; the AI Level compressor evens out the average.
        if (hasC1)
        {
            s.set (c1.on, 1);
            s.set (c1.style, style.c1Style);
            s.set (c1.ratio, style.c1Ratio);
            s.set (c1.knee, style.c1Knee);
            // Sharp consonant onsets keep a little more attack time, so words stay clear.
            s.set (c1.attack, f.attackMs > 0.0f && f.attackMs < 8.0f ? style.c1AttackMs * 1.5 : style.c1AttackMs);
            s.set (c1.release, f.syllablesPerSec > 4.0f ? style.c1ReleaseMs * 0.8 : style.c1ReleaseMs);
            s.set (c1.mix, 100);
            s.set (c1.autoMakeup, 1);
            s.set (c1.makeup, 0);
            s.set (c1.scHpf, scHpf);
        }
        if (hasC2)
        {
            s.set (c2.on, 1);
            s.set (c2.style, style.c2Style);
            s.set (c2.ratio, style.c2Ratio);
            s.set (c2.knee, style.c2Knee);
            s.set (c2.attack, style.c2AttackMs);
            s.set (c2.release, style.c2ReleaseMs);
            s.set (c2.mix, 100);
            s.set (c2.autoMakeup, 1);
            s.set (c2.makeup, 0);
            s.set (c2.scHpf, scHpf);
        }
        // Everything in front of the first AI compressor is rendered once.
        const auto nowChain = chainOf (s.values());
        ModuleRef firstComp = ! hasC1 ? roles.level : ! hasC2 ? roles.peak
                            : nowChain.indexOf (roles.peak) < nowChain.indexOf (roles.level) ? roles.peak : roles.level;
        const auto preComp = runSection (s.values(), gCleanup | gEq, tap, fs, tamerRes, {}, firstComp).out;
        // A try only needs the chain up to the compressor it measures.
        auto after = [&nowChain] (ModuleRef m) { const int i = nowChain.indexOf (m); return i >= 0 && i + 1 < nowChain.size ? nowChain[i + 1] : ModuleRef {}; };
        auto dynRun = [&] (double t1, double t2, bool withC2)
        {
            Values v = s.values();
            if (hasC1) v[(size_t) c1.thr] = (float) t1;
            if (hasC2)
            {
                v[(size_t) c2.thr] = (float) t2;
                v[(size_t) c2.on] = withC2 ? 1.0f : 0.0f;
            }
            return runSection (v, gEq | gDyn, preComp, fs, tamerRes, firstComp, after (withC2 ? roles.level : roles.peak));
        };
        if (hasC1)
            s.set (c1.thr, parallelSearch (-40.0, 0.0, style.c1GrDb, false, [&] (double t) { return (double) grStat (dynRun (t, 0.0, false).c1, chunksVoiced, true); }, 1, 12));
        if (hasC2)
            s.set (c2.thr, parallelSearch (-40.0, 0.0, style.c2GrDb, false, [&] (double t) { return (double) grStat (dynRun (hasC1 ? s.get (c1.thr) : 0.0, t, true).c2, chunksVoiced, false); }, 1, 12));
    }
    // AI Target compressors (for example a parallel "New York" compressor): the threshold that gives their
    // own gain reduction on this voice; style, ratio, times and MIX stay as set.
    for (const auto& tc : roles.targets)
    {
        if (s.isLocked (tc)) continue;
        const auto tp = compParams (tc);
        s.set (tp.on, 1);
        s.set (tp.scHpf, scHpf);
        const double wanted = s.get (tp.target);
        const auto preTarget = runSection (s.values(), gCleanup | gEq | gDyn, tap, fs, tamerRes, {}, tc).out;
        s.set (tp.thr, parallelSearch (-40.0, 0.0, wanted, false, [&] (double t)
        {
            Values v = s.values();
            v[(size_t) tp.thr] = (float) t;
            return (double) grStat (runSection (v, gDyn, preTarget, fs, tamerRes, tc).grOf (tc), chunksVoiced, false);
        }, 1, 8));
    }
    mark ("compressor search");

    // De-esser: S sounds to the style's level in the final sound (after the compressors), without
    // costing the vowels' highs more than maxVowelLossDb.
    std::vector<float> preDeess;   // everything in front of the AI de-esser, rendered once
    // The lowest threshold at which the de-esser (at the frequency and range in `at`) leaves the vowels bright.
    auto lowestFor = [&] (const Values& at)
    {
        const double split = 0.7 * at[(size_t) ds.freq];   // the split de-esser only works above this
        const double vowels0 = measureVowels (f, preDeess, latency, split);
        return parallelSearch (-30.0, 0.0, maxVowelLossDb, false, [&] (double t)
        {
            Values v = at;
            v[(size_t) ds.thr] = (float) t;
            const auto deessed = runSection (v, gDeess, preDeess, fs, tamerRes, roles.deess).out;
            return vowels0 - measureVowels (f, deessed, latency, split);
        }, 1, 6);
    };
    if (deessActive)
    {
        s.set (ds.on, 1);
        const auto sibSpec = smoothSpectrum (measureSpectrum (f, eqOut, latency, FrameClass::sibilant), 1.0 / 12.0);
        double best = -1000.0, freq = f.sibFreq > 0.0f ? f.sibFreq : 6500.0;
        for (int b = 0; b < Bands::count; ++b)
        {
            const double hzb = Bands::freq (b);
            if (hzb < 3500.0 || hzb > std::min (12000.0, 0.42 * fs) || sibSpec[(size_t) b] <= emptyDb + 1.0f) continue;
            if (sibSpec[(size_t) b] > best) { best = sibSpec[(size_t) b]; freq = hzb; }
        }
        s.set (ds.freq, freq);
        s.set (ds.mode, 0);
        s.set (ds.mix, 100);
        s.set (ds.air, std::clamp (25.0 + 6.0 * s.get (pToneAir), 20.0, 60.0));   // before the searches: they hear it
        const auto undeessed = runSection (s.values(), gCleanup | gEq | gDyn, tap, fs, tamerRes).out;
        const double ratio0 = measureSibilance (f, undeessed, latency);
        result.sibilanceBeforeDb = (float) ratio0;
        debug ("sibilance after EQ " + juce::String (measureSibilance (f, eqOut, latency), 1) + ", after compression " + juce::String (ratio0, 1)
               + ", de-ess at " + juce::String (juce::roundToInt (freq)) + " Hz");
        const double target = style.sibTargetDb;
        deessToTarget = ratio0 > target;
        s.set (ds.range, std::clamp (ratio0 - target + 4.0, 4.0, (double) style.deessMaxDb));
        // Everything in front of the de-esser is rendered once; each try runs the de-esser and what follows.
        preDeess = runSection (s.values(), gCleanup | gEq | gDyn, tap, fs, tamerRes, {}, roles.deess).out;
        auto sibilanceAt = [&] (double thr)
        {
            Values v = s.values();
            v[(size_t) ds.thr] = (float) thr;
            const auto final = runSection (v, gEq | gDeess | gDyn, preDeess, fs, tamerRes, roles.deess).out;   // in chain order
            return (double) measureSibilance (f, final, latency);
        };
        // Both searches at once (they are independent).
        const auto at = s.values();
        auto lowestJob = std::async (std::launch::async, [&lowestFor, &at] { return lowestFor (at); });
        double thr = parallelSearch (-30.0, 0.0, deessToTarget ? target : ratio0 - 1.0, true, sibilanceAt, 1, 6);
        deessLowest = lowestJob.get();
        if (thr < deessLowest) thr = deessLowest;
        s.set (ds.thr, thr);
        debug ("de-esser threshold " + juce::String (thr, 1) + " (lowest " + juce::String (deessLowest, 1) + "), range " + juce::String (s.get (ds.range), 1));
        // Further AI de-essers take a gentle share on the same S band (e.g. one before and one after the compressors).
        for (const auto& extra : roles.extraDeess)
        {
            if (s.isLocked (extra)) continue;
            const auto ep = deessParams (extra);
            s.set (ep.on, 1);
            s.set (ep.freq, freq);
            s.set (ep.mode, 0);
            s.set (ep.range, 4.0);
            s.set (ep.thr, std::min (0.0, thr + 3.0));
            s.set (ep.air, 0.0);
        }
    }
    mark ("de-esser search");

    // Refinement: from the measured result, several corrections are proposed (EQ, compressors, de-esser
    // threshold/range, de-esser frequency, less high boost). Each one is tried on its own copy of the
    // settings, in parallel; the one that lowers the combined error most (tone, S sounds, compression)
    // is kept. Nothing that makes the result worse is ever kept.
    auto combined = [&] (double toneErr, double sib, double g1, double g2)
    {
        double j = eqFree ? toneErr : 0.0;
        if (deessActive && sib > -90.0) j += 0.5 * std::max (0.0, sib - style.sibTargetDb);
        if (hasC1) j += 0.3 * std::abs (g1 - style.c1GrDb);
        if (hasC2) j += 0.3 * std::abs (g2 - style.c2GrDb);
        return j;
    };
    struct Measure { double tonal = 0, intended = 0, sib = -100, c1 = 0, c2 = 0, level = -100, score = 1.0e9; std::vector<double> outSpec, gains; };
    auto evaluate = [&] (const Settings& st, const TonalFit& tf)
    {
        Measure m;
        const auto full = runSection (st.values(), gAll, tap, fs, tamerRes);
        m.level = measureVowels (f, full.out, latency);
        m.c1 = grStat (full.c1, chunksVoiced, true);
        m.c2 = grStat (full.c2, chunksVoiced, false);
        m.sib = measureSibilance (f, full.out, latency);
        m.tonal = m.intended = errorBefore;
        if (eqFree)
        {
            m.outSpec = onGrid (measureSpectrum (f, full.out, latency), tf);
            TonalFit check = tf;
            check.measured = m.outSpec;
            check.measuredGains.clear();
            for (const auto& c : check.controls) check.measuredGains.push_back (c.gain);
            m.gains = check.measuredGains;
            std::vector<double> fullTarget;
            for (size_t i = 0; i < tf.grid.size(); ++i) fullTarget.push_back (targetAt (Bands::freq (tf.grid[i])));
            check.target = fullTarget;
            m.tonal = check.rms (check.error());
            check.target = tf.target;   // the intended (strength-scaled) target
            m.intended = check.rms (check.error());
        }
        m.score = combined (m.intended, m.sib, m.c1, m.c2);
        return m;
    };
    auto describe = [&] (const juce::String& what, const Measure& m)
    {
        debug (what + ": tone error " + juce::String (m.tonal, 2) + " (intended " + juce::String (m.intended, 2) + "), sibilance " + juce::String (m.sib, 1)
               + ", comp " + juce::String (m.c1, 1) + " / " + juce::String (m.c2, 1) + ", score " + juce::String (m.score, 2));
    };

    Measure current = evaluate (s, fit);
    mark ("full render and measure");
    describe ("start", current);
    if (req.diagnostics && eqFree)
    {
        std::vector<double> fullT;
        for (size_t i = 0; i < fit.grid.size(); ++i) fullT.push_back (targetAt (Bands::freq (fit.grid[i])));
        double off = 0.0, sw = 0.0;
        for (size_t i = 0; i < fit.grid.size(); ++i) { off += fit.weight[i] * (current.outSpec[i] - fullT[i]); sw += fit.weight[i]; }
        off /= sw;
        juce::String line = "  Hz / target / output:";
        for (size_t i = 0; i < fit.grid.size(); i += 4)
            line << "  " << juce::roundToInt (Bands::freq (fit.grid[i])) << " " << juce::String (fullT[i], 1) << " " << juce::String (current.outSpec[i] - off, 1);
        debug (line);
    }

    struct Candidate
    {
        juce::String name;
        Settings settings;
        TonalFit fit;
        int lowered = 0;
        double deessLowest = -30.0;
        Measure measure;
        std::function<void (Candidate&)> finish;   // last step before the try, run with the other tries (in parallel)
    };
    for (int step = 0; step < 3; ++step)
    {
        if (stop()) return result;
        std::vector<Candidate> candidates;
        auto propose = [&] (const juce::String& name) -> Candidate& { candidates.push_back ({ name, s, fit, deessLowered, deessLowest, {} }); return candidates.back(); };
        // EQ: correct from the real measurement (the intended target stays fixed).
        if (eqFree && current.intended >= 0.8)
        {
            auto& c = propose ("EQ correction");
            c.fit.measured = current.outSpec;
            c.fit.measuredGains = current.gains;
            c.fit.solve (4);
            c.fit.enforceLimits (maxEqBoostDb, maxEqCutDb);
        }
        // Compressors: one step along the compressor's own curve (reduction grows by 1 - 1/ratio per dB).
        if (dynFree)
        {
            const double e1 = hasC1 ? current.c1 - style.c1GrDb : 0.0, e2 = hasC2 ? current.c2 - style.c2GrDb : 0.0;
            if (std::abs (e1) > 0.5 || std::abs (e2) > 0.4)
            {
                auto& c = propose ("compressor correction");
                if (std::abs (e1) > 0.5) c.settings.set (c1.thr, s.get (c1.thr) + 0.9 * e1 / (1.0 - 1.0 / style.c1Ratio));
                if (std::abs (e2) > 0.4) c.settings.set (c2.thr, s.get (c2.thr) + 0.8 * e2 / (1.0 - 1.0 / style.c2Ratio));
            }
        }
        if (deessActive && current.sib > -90.0)
        {
            const double e = current.sib - style.sibTargetDb;
            // Threshold (DeEsser::ratio dB more reduction per dB), and more range when the vowels stop the threshold.
            if ((deessToTarget && std::abs (e) > 0.5) || (! deessToTarget && e > 0.5))
            {
                const double wanted = s.get (ds.thr) - e / DeEsser::ratio;
                const bool atLimit = wanted < deessLowest && e > 0.0;
                if (! atLimit || s.get (ds.range) < style.deessMaxDb - 0.1)
                {
                    auto& c = propose ("de-esser threshold / range");
                    c.settings.set (ds.thr, std::clamp (wanted, c.deessLowest, 0.0));
                    if (atLimit)   // a bigger range also reaches further into the vowels: check them again (with the tries)
                    {
                        c.settings.set (ds.range, std::min ((double) style.deessMaxDb, s.get (ds.range) + e));
                        c.finish = [&lowestFor, thr = ds.thr, wanted] (Candidate& x)
                        {
                            x.deessLowest = lowestFor (x.settings.values());
                            x.settings.set (thr, std::clamp (wanted, x.deessLowest, 0.0));
                        };
                    }
                }
            }
            // S energy below the split: move the de-esser down a third of an octave (twice at most).
            if (e > 0.5 && s.get (ds.thr) <= deessLowest + 0.1 && deessLowered < 2 && s.get (ds.freq) / 1.26 >= 4000.0)
            {
                auto& c = propose ("de-esser moved down");
                c.settings.set (ds.freq, s.get (ds.freq) / 1.26);
                c.settings.set (ds.range, style.deessMaxDb);
                // Lower down the vowels have more energy in the de-esser's band: the threshold they allow is found again.
                c.finish = [&lowestFor, thr = ds.thr, thrNow = (double) s.get (ds.thr)] (Candidate& x)
                {
                    x.deessLowest = lowestFor (x.settings.values());
                    x.settings.set (thr, std::max (thrNow, x.deessLowest));
                };
                ++c.lowered;
            }
            // The EQ's high boost drives the S sounds: give back some of it.
            if (e > 0.5 && eqFree)
            {
                auto& c = propose ("less high boost");
                bool reduced = false;
                for (auto& ctl : c.fit.controls)
                    if ((ctl.kind == Control::toneAir || (ctl.kind == Control::bell && ctl.freq >= 5000.0)) && ctl.gain > 0.5)
                    {
                        ctl.maxGain = std::max (0.0, ctl.gain - 0.7 * e);
                        ctl.gain = ctl.maxGain;
                        reduced = true;
                    }
                if (reduced) { c.fit.solve (3); c.fit.enforceLimits (maxEqBoostDb, maxEqCutDb); }
                else candidates.pop_back();
            }
        }
        // Where the AI's de-esser and EQ sit: the orders engineers actually use (the de-esser after the
        // compressors, which bring the S sounds back up; de-essing first; one EQ after the compression).
        // Everything else keeps its place; a chain arranged by hand is never reordered.
        if (! req.orderManual && step == 0)
        {
            const auto now = chainOf (s.values());
            int firstComp = -1, lastComp = -1;
            for (int i = 0; i < now.size; ++i)
                if (now[i] == roles.peak || now[i] == roles.level) { if (firstComp < 0) firstComp = i; lastComp = i; }
            auto tryOrder = [&] (Chain c, const juce::String& what)
            {
                if (c == now) return;
                auto& cand = propose ("chain: " + what);
                cand.settings.setChain (c);
            };
            if (firstComp >= 0 && roles.deess.valid() && now.contains (roles.deess))
            {
                const int d = now.indexOf (roles.deess);
                if (d < lastComp) { Chain c = now; c.move (roles.deess, lastComp); tryOrder (c, "de-esser after the compressors"); }
                if (d > firstComp) { Chain c = now; c.move (roles.deess, firstComp); tryOrder (c, "de-esser before the compressors"); }
            }
            if (firstComp >= 0 && ! eqSplit && roles.toneEq.valid() && now.indexOf (roles.toneEq) < firstComp)
            {
                Chain c = now;
                c.move (roles.toneEq, lastComp);
                tryOrder (c, "EQ after the compressors");
            }
        }
        if (candidates.empty()) break;

        // Apply each candidate's EQ to its own settings, then evaluate all of them at once.
        if (eqFree)
            for (auto& c : candidates) writeEq (c.settings, c.fit);
        std::vector<std::future<Measure>> jobs;
        for (auto& c : candidates)
            jobs.push_back (std::async (std::launch::async, [&evaluate, &c]
            {
                if (c.finish) c.finish (c);
                return evaluate (c.settings, c.fit);
            }));
        for (size_t i = 0; i < candidates.size(); ++i) candidates[i].measure = jobs[i].get();
        mark ("refinement step");

        Candidate* winner = nullptr;
        for (auto& c : candidates)
        {
            describe ("  try " + c.name, c.measure);
            if (c.measure.score < current.score - 0.02 && (winner == nullptr || c.measure.score < winner->measure.score)) winner = &c;
        }
        if (winner == nullptr) { debug ("nothing improves further"); break; }
        debug ("kept: " + winner->name);
        const double gained = current.score - winner->measure.score;
        s = winner->settings;
        fit = winner->fit;
        deessLowered = winner->lowered;
        deessLowest = winner->deessLowest;
        current = winner->measure;
        if (gained < 0.1) break;   // converged: another round would not be audible (and costs half a second)
    }
    tonalError = current.tonal;
    intendedError = current.intended;
    sibFinal = current.sib;
    c1Final = current.c1;
    c2Final = current.c2;
    double levelFinal = current.level;

    if (req.diagnostics)
    {
        juce::String line = "EQ: body " + juce::String (s.get (pToneBody), 1) + " presence " + juce::String (s.get (pTonePresence), 1) + " air " + juce::String (s.get (pToneAir), 1);
        for (const auto eq : { roles.cleanUpEq, roles.toneEq })
        {
            if (! eq.valid() || (eq == roles.toneEq && ! eqSplit && eq != roles.cleanUpEq)) continue;
            line << "  [EQ " << (eq.inst + 1) << "]";
            for (int b = 0; b < numEqBands; ++b)
                if (s.get (eqParamOf (eq.inst, b, eqOn)) > 0.5f)
                    line << " | " << juce::roundToInt (s.get (eqParamOf (eq.inst, b, eqType))) << "@" << juce::roundToInt (s.get (eqParamOf (eq.inst, b, eqFreq)))
                         << " " << juce::String (s.get (eqParamOf (eq.inst, b, eqGain)), 1) << " q" << juce::String (s.get (eqParamOf (eq.inst, b, eqQ)), 1)
                         << (s.get (eqParamOf (eq.inst, b, eqDyn)) > 0.5f ? " dyn" : "");
            if (! eqSplit) break;
        }
        debug (line);
    }
    if (eqFree && tonalError > errorBefore + 0.3)
    {
        for (const auto eq : { roles.cleanUpEq, roles.toneEq })
            for (int b = 0; b < numEqBands; ++b) s.set (eqParamOf (eq.inst, b, eqOn), 0);
        for (int p : { (int) pToneBody, (int) pTonePresence, (int) pToneAir }) s.set (p, 0.0);
        const auto flat = runSection (s.values(), gAll, tap, fs, tamerRes);
        sibFinal = measureSibilance (f, flat.out, latency);
        c1Final = grStat (flat.c1, chunksVoiced, true);
        c2Final = grStat (flat.c2, chunksVoiced, false);
        levelFinal = measureVowels (f, flat.out, latency);
        tonalError = intendedError = errorBefore;
        fit.controls.clear();
        add (ReportLine::info, "The take already sits close to the " + style.name + " tone", "EQ left flat");
    }

    // --- Output level: the vocal leaves the chain as loud as it went in -----------------------------
    // Compression, de-essing and the EQ's cuts take several dB. A quieter result sounds duller and smaller
    // (and loses every A/B against the bypass), so the output makes up for it.
    {
        const double levelIn = measureVowels (f, tap, latency);
        if (levelIn > -90.0 && levelFinal > -90.0)
        {
            const double makeup = std::clamp (levelIn - levelFinal, -12.0, 12.0);
            // The output gain comes after everything: with a limiter at the end, a boost goes in through its drive
            // instead, so the ceiling still holds.
            const auto finalChain = chainOf (s.values());
            const ModuleRef limiter { MType::limiter, 0 };
            const bool viaLimiter = makeup > 0.0 && finalChain.size > 0 && finalChain[finalChain.size - 1] == limiter
                                    && s.get (onParamOf (limiter)) > 0.5f && ! s.isLocked (limiter);
            s.set (pOutput, viaLimiter ? 0.0 : makeup);
            if (viaLimiter) s.set (pLimDrive, makeup);
            if (std::abs (makeup) >= 1.0)
                add (ReportLine::fix, "The chain changes the level by " + db (-makeup),
                     (viaLimiter ? "Limiter drive " : "Output ") + db (makeup) + ": the vocal comes out as loud as it went in");
        }
    }

    // --- Style macros go to neutral: the fit already carries the style --------------------------------
    for (int p : { (int) pMClean, (int) pMDeess, (int) pMCompress, (int) pMBody, (int) pMPresence, (int) pMAir }) s.set (p, 50.0);

    // --- Report: tone, sibilance, dynamics -----------------------------------------------------------
    if (eqFree)
    {
        int bells = 0;
        for (const auto& c : fit.controls) bells += c.kind == Control::bell;
        add (ReportLine::fix, "Tone vs the " + style.name + " target: " + juce::String (errorBefore, 1) + " dB off",
             "Body " + db (s.get (pToneBody)) + ", Presence " + db (s.get (pTonePresence)) + ", Air " + db (s.get (pToneAir))
                 + (bells > 0 ? ", " + juce::String (bells) + " EQ bell" + (bells > 1 ? "s" : "") : juce::String())
                 + " -> " + juce::String (tonalError, 1) + " dB off");
        {
            // Where the take is still far from the target after the EQ reached its limits, say so.
            std::vector<double> ft;
            for (size_t i = 0; i < fit.grid.size(); ++i) ft.push_back (targetAt (Bands::freq (fit.grid[i])));
            TonalFit last = fit;
            last.target = ft;
            const auto e = last.error();
            double high = 0.0, low = 0.0;
            int nh = 0, nl = 0;
            for (size_t i = 0; i < e.size(); ++i)
            {
                const double hzb = Bands::freq (fit.grid[i]);
                if (hzb >= 4000.0) { high += e[i]; ++nh; }
                if (hzb <= 250.0) { low += e[i]; ++nl; }
            }
            if (nh > 0 && high / nh > 3.0)
                add (ReportLine::warning, "The recording is much darker than the " + style.name + " target",
                     "Brightened as far as it sounds natural (EQ limit +12 dB). A brighter mic or singing more on-axis helps.");
            if (nl > 0 && low / nl < -3.0)
                add (ReportLine::warning, "The recording has much more low end than the " + style.name + " target",
                     "Reduced as far as it sounds natural. Moving 5-10 cm further from the mic helps.");
        }
        if (f.bassExcessDb > 5.0f)
            add (ReportLine::fix, "Heavy low end (" + db (f.bassExcessDb) + ", close to the mic)", "Low cut " + hz (s.get (pHpf)) + " and a lighter body");
    }
    result.sibilanceLimited = deessActive && sibFinal > style.sibTargetDb + 0.5 && s.get (ds.thr) <= deessLowest + 0.1;
    if (deessFree && f.sibilantSec >= 0.2f)
    {
        add (ReportLine::fix, "S sounds at " + hz (s.get (ds.freq)) + ", " + db (f.sibRatioDb) + " vs the vowels",
             "De-esser up to " + juce::String (juce::roundToInt (s.get (ds.range))) + " dB -> " + db (sibFinal) + " (target " + db (style.sibTargetDb) + ")");
        if (result.sibilanceLimited)
            add (ReportLine::info, "S sounds stay " + juce::String (sibFinal - style.sibTargetDb, 1) + " dB above the target",
                 "More de-essing would dull the vowels. Singing the S a little softer or slightly off-axis helps.");
    }
    add (ReportLine::info, "Chain: " + chainName (chainOf (s.values())),
         req.orderManual ? juce::String ("Your chain is kept as you built it (the AI only sets up its modules)")
                         : juce::String ("The AI added what this take needs and tried the orders engineers use"));
    if (dynFree)
    {
        static const char* styles[] = { "Clean", "FET", "Opto", "Vari-Mu" };
        juce::StringArray parts;
        if (hasC1) parts.add (juce::String ("Peak ") + styles[juce::jlimit (0, 3, style.c1Style)] + " " + juce::String (style.c1Ratio, 1) + ":1 (" + db (-c1Final) + " on peaks)");
        if (hasC2) parts.add (juce::String ("Level ") + styles[juce::jlimit (0, 3, style.c2Style)] + " " + juce::String (style.c2Ratio, 1) + ":1 (" + db (-c2Final) + " average)");
        for (const auto& tc : roles.targets)
            parts.add ("Target " + db (-s.get (compParams (tc).target)) + " at " + juce::String (juce::roundToInt (s.get (compParams (tc).mix))) + "% mix");
        add (ReportLine::fix, "Dynamics: " + juce::String (juce::roundToInt (f.spreadDb)) + " dB between quiet and loud words", parts.joinIntoString (", "));
    }

    // --- Scores ----------------------------------------------------------------------------------------
    // Up to 1 dB from the target is inaudible as a tonal difference; every dB beyond costs 15 points.
    result.scores.tone = eqFree ? (float) std::clamp (100.0 - 15.0 * std::max (0.0, intendedError - 1.0), 0.0, 100.0) : 0.0f;
    result.scores.sibilance = sibFinal > -90.0 ? (float) std::clamp (100.0 - 20.0 * std::max (0.0, sibFinal - style.sibTargetDb - 0.5), 0.0, 100.0) : 100.0f;
    result.scores.dynamics = dynFree ? (float) std::clamp (100.0 - 15.0 * ((hasC1 ? std::abs (c1Final - style.c1GrDb) : 0.0) + (hasC2 ? std::abs (c2Final - style.c2GrDb) : 0.0)), 0.0, 100.0) : 0.0f;
    {
        double rq = 100.0;
        if (f.silenceSec >= 0.3f) rq -= std::clamp ((50.0 - f.snrDb) * 1.5, 0.0, 40.0);
        if (f.clippedSamples > 20) rq -= 30.0;
        if (f.humHz > 0.0f) rq -= 10.0;
        if (f.roomDecaySec > 0.35f) rq -= std::min (25.0, (f.roomDecaySec - 0.35) * 40.0);
        result.scores.recording = (float) std::clamp (rq, 0.0, 100.0);
    }
    result.tonalErrorBeforeDb = (float) errorBefore;
    result.tonalErrorDb = (float) tonalError;
    result.sibilanceDb = (float) sibFinal;
    result.sibilanceTargetDb = style.sibTargetDb;
    result.comp1Gr = (float) c1Final;
    result.comp2Gr = (float) c2Final;
    result.confidence = f.confidence;

    // --- Profile (UI and the per-module AUTO buttons) ------------------------------------------------------
    auto& p = result.profile;
    p.valid = true;
    p.inputDb = (float) gainDb;
    p.medianF0 = f.medianF0;
    p.lowF0 = f.lowF0;
    p.highF0 = f.highF0;
    p.hpfHz = s.get (pHpf);
    p.mudHz = s.get (pMudFreq);
    p.deessHz = roles.deess.valid() ? s.get (ds.freq) : s.get (pDeessFreq);
    p.gateDb = s.get (pGate);
    p.deplosive = s.get (pDeplosive);
    p.ride = s.get (pRide);
    p.denoise = s.get (pDenoise);
    p.matchEq = {};
    for (size_t i = 0; i < 3; ++i) p.resonances[i] = tamerRes[i];
    p.key = f.key;
    p.minor = f.minor;
    p.levelDb = (float) (f.voicedPowerDb + gainDb);
    p.peakDb = (float) (f.loudDb + gainDb + 6.0);
    for (int b = 0; b < gs::learnBands; ++b) p.spectrumDb[(size_t) b] = spectrumAt (f.voiced, gs::learnBandFreq (b));
    p.voiceType = report.empty() ? juce::String() : report.front().found;
    p.summary = p.voiceType + " | " + style.name + " | tone " + juce::String (juce::roundToInt (result.scores.tone)) + "%";

    result.values = s.changes();
    result.valid = true;
    result.seconds = (juce::Time::getMillisecondCounterHiRes() - started) * 0.001;
    return result;
}
} // namespace vs::ai
