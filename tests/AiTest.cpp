// VocalSlayer AI: offline checks of the take analysis and the AI fit.
// Synthetic singers (male, female, rap) are recorded "badly" in many ways (resonant mic, proximity,
// dark mic, hum, room, noise, harsh S, clipping, detuned band) and the AI has to find and fix it.
// The core promise: whatever the recording, the result converges on the same style target.

#include <juce_events/juce_events.h>
#include <juce_dsp/juce_dsp.h>
#include "VocalEngine.h"
#include "VocalPresets.h"
#include "ai/Optimizer.h"
#include <chrono>
#include <cstdio>
#include <random>

using namespace vs;

namespace
{
constexpr double fs = 48000.0;
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what);
    if (! ok) ++failures;
}

// --- Synthetic singer ----------------------------------------------------------------------------
struct Vowel { double f1, f2, f3; };
constexpr Vowel vowels[] = { { 800, 1200, 2600 }, { 450, 1900, 2600 }, { 320, 2300, 3000 }, { 500, 900, 2500 }, { 370, 850, 2400 } };

struct SingerSpec
{
    std::vector<int> notes;          // MIDI notes, sung in order
    double noteSeconds = 0.55;
    double a4 = 440.0;               // the singer's pitch grid
    double centsSpread = 10.0;       // random intonation error per note
    double vibratoCents = 25.0;
    bool rap = false;                // short syllables, gliding speech-like pitch
    double sibilanceDb = 0.0;        // extra S level
    unsigned seed = 1;
    double seconds = 18.0;
};

std::vector<float> sing (const SingerSpec& spec)
{
    std::mt19937 rng (spec.seed);
    std::normal_distribution<double> gauss (0.0, 1.0);
    std::uniform_real_distribution<double> uni (0.0, 1.0);
    std::vector<float> out;
    out.reserve ((size_t) (spec.seconds * fs) + 48000);
    // Glottal source: band-limited saw, glottal tilt, formants, singer's formant, aspiration.
    gs::Biquad tilt, f1, f2, f3, singers, asp, sib1, sib2, breathF, plosF;
    tilt.setLowPass (fs, 7000.0, 0.5);
    singers.setPeak (fs, 3000.0, 1.2, 5.0);
    asp.setHighPass (fs, 2000.0, 0.7071);
    sib1.setBandPass (fs, 6800.0, 1.6);
    sib2.setBandPass (fs, 7400.0, 1.6);
    breathF.setBandPass (fs, 1800.0, 0.5);
    plosF.setLowPass (fs, 120.0, 0.7071);
    double phase = 0.0, lastF = 0.0;
    size_t noteIndex = 0;
    int count = 0;
    auto pushNoise = [&] (size_t len, double level, gs::Biquad& fa, gs::Biquad* fb, double attack)
    {
        for (size_t i = 0; i < len; ++i)
        {
            const double env = std::min (1.0, i / (attack * fs)) * std::min (1.0, (double) (len - i) / (0.02 * fs));
            double v = fa.process ((float) gauss (rng));
            if (fb != nullptr) v = fb->process ((float) v);
            out.push_back ((float) (level * env * v));
        }
    };
    while ((double) out.size() < spec.seconds * fs)
    {
        const int phraseLen = spec.rap ? 8 : 4;
        const double phraseGain = std::pow (10.0, (uni (rng) * 8.0 - 4.0) / 20.0);
        for (int n = 0; n < phraseLen; ++n, ++count)
        {
            const int midi = spec.notes[noteIndex++ % spec.notes.size()];
            const double cents = gauss (rng) * spec.centsSpread;
            const double target = spec.a4 * std::pow (2.0, (midi - 69 + cents / 100.0) / 12.0);
            const double len = spec.rap ? 0.16 + 0.12 * uni (rng) : spec.noteSeconds * (0.7 + 0.8 * uni (rng));
            const auto& vw = vowels[(size_t) (count % 5)];
            f1.setPeak (fs, vw.f1, 5.0, 14.0);
            f2.setPeak (fs, vw.f2, 7.0, 11.0);
            f3.setPeak (fs, vw.f3, 8.0, 9.0);
            // Consonants before some syllables.
            if (count % 3 == 1) pushNoise ((size_t) ((spec.rap ? 0.07 : 0.11) * fs), 0.035 * std::pow (10.0, spec.sibilanceDb / 20.0) * phraseGain, sib1, &sib2, 0.01);
            if (count % 5 == 3) { for (size_t i = 0; i < (size_t) (0.025 * fs); ++i) out.push_back ((float) (0.25 * phraseGain * std::exp (-(double) i / (0.005 * fs)) * plosF.process ((float) gauss (rng)) * 6.0)); }
            const size_t samples = (size_t) (len * fs);
            const double loud = phraseGain * (0.8 + 0.4 * uni (rng));
            for (size_t i = 0; i < samples; ++i)
            {
                const double t = (double) i / fs;
                // Pitch: glide into the note, vibrato on longer notes, speech-like drift for rap.
                double f = lastF > 0.0 && t < 0.04 ? lastF + (target - lastF) * t / 0.04 : target;
                if (spec.rap) f *= std::pow (2.0, (-1.5 * t / len) / 12.0);
                else if (t > 0.2) f *= std::pow (2.0, spec.vibratoCents / 1200.0 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * t));
                phase += f / fs;
                const double dt = f / fs;
                double saw = 2.0 * (phase - std::floor (phase)) - 1.0;
                // PolyBLEP
                const double p = phase - std::floor (phase);
                if (p < dt) { const double x = p / dt; saw -= x + x - x * x - 1.0; }
                else if (p > 1.0 - dt) { const double x = (p - 1.0) / dt; saw -= x * x + x + x + 1.0; }
                const double env = std::min (1.0, t / 0.03) * std::min (1.0, (len - t) / 0.05);
                double v = tilt.process ((float) saw);
                v = f3.process (f2.process (f1.process ((float) v)));
                v = singers.process ((float) v);
                v += 0.02 * asp.process ((float) gauss (rng)) * (0.5 + 0.5 * saw);
                out.push_back ((float) (0.05 * loud * env * v));
            }
            lastF = target;
            out.insert (out.end(), (size_t) ((spec.rap ? 0.03 : 0.06) * fs), 0.0f);
        }
        // Breath and a pause between phrases.
        pushNoise ((size_t) (0.25 * fs), 0.004, breathF, nullptr, 0.08);
        out.insert (out.end(), (size_t) ((0.35 + 0.3 * uni (rng)) * fs), 0.0f);
    }
    for (auto& x : out) x += (float) (0.00015 * gauss (rng));   // quiet studio noise, about -76 dBFS
    return out;
}

// --- Bad recording chains --------------------------------------------------------------------------
std::vector<float> filtered (std::vector<float> x, std::initializer_list<gs::Biquad> chain)
{
    for (auto f : chain)
        for (auto& v : x) v = f.process (v);
    return x;
}
gs::Biquad peak (double f, double q, double g) { gs::Biquad b; b.setPeak (fs, f, q, g); return b; }
gs::Biquad lowShelfAt (double f, double g) { gs::Biquad b; b.setLowShelf (fs, f, g); return b; }
gs::Biquad highShelfAt (double f, double g) { gs::Biquad b; b.setHighShelf (fs, f, g); return b; }

std::vector<float> withHum (std::vector<float> x, double base, double levelDb)
{
    const double a = std::pow (10.0, levelDb / 20.0);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / fs;
        x[i] += (float) (a * (std::sin (2.0 * juce::MathConstants<double>::pi * base * t) + 0.6 * std::sin (2.0 * juce::MathConstants<double>::pi * 2.0 * base * t + 0.3)
                              + 0.35 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * base * t + 1.1)));
    }
    return x;
}

std::vector<float> withRoom (const std::vector<float>& x, double rt60, double wet)
{
    std::mt19937 rng (9);
    std::normal_distribution<double> g (0.0, 1.0);
    const size_t len = (size_t) (rt60 * fs);
    std::vector<float> ir (len);
    for (size_t i = 0; i < len; ++i) ir[i] = (float) (g (rng) * std::pow (10.0, -3.0 * (double) i / (double) len) * 0.02);
    // Partitioned by blocks via FFT would be faster; direct sparse convolution on 1 of 16 taps is enough here.
    std::vector<float> y (x);
    for (size_t k = 480; k < len; k += 16)
    {
        const float h = ir[k] * 16.0f * (float) wet;
        for (size_t i = k; i < x.size(); ++i) y[i] += h * x[i - k];
    }
    return y;
}

std::vector<float> withNoise (std::vector<float> x, double levelDb, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> g (0.0, std::pow (10.0, levelDb / 20.0));
    for (auto& v : x) v += (float) g (rng);
    return x;
}

// The take filtered (zero-phase, whole signal in one FFT) so that its voiced spectrum matches a style
// target exactly (1/3-octave smoothed).
std::vector<float> ontoTarget (const std::vector<float>& take, const ai::StyleTarget& style)
{
    ai::Recording rec;
    rec.voice = take;
    rec.sampleRate = fs;
    const auto f = ai::analyse (rec);
    const auto voiced = ai::smoothSpectrum (f.voiced, 1.0 / 6.0);
    ai::Spectrum want;
    double off = 0.0;
    int n = 0;
    for (int b = 0; b < ai::Bands::count; ++b)
    {
        const double hz = ai::Bands::freq (b);
        want[(size_t) b] = voiced[(size_t) b] > ai::emptyDb + 1.0f && hz >= 0.8 * f.lowF0 && hz <= 16000.0
                             ? ai::targetCurveDb (style, hz, f.lowF0) - voiced[(size_t) b] : 0.0f;
        if (hz >= 200.0 && hz <= 4000.0) { off += want[(size_t) b]; ++n; }
    }
    for (int b = 0; b < ai::Bands::count; ++b)
    {
        const double hz = ai::Bands::freq (b);
        want[(size_t) b] = hz >= 0.8 * f.lowF0 && hz <= 16000.0 ? (float) std::clamp (want[(size_t) b] - off / n, -12.0, 12.0) : 0.0f;
    }
    int order = 1;
    while ((size_t) 1 << order < take.size()) ++order;
    const size_t size = (size_t) 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> data (size * 2, 0.0f);
    std::copy (take.begin(), take.end(), data.begin());
    fft.performRealOnlyForwardTransform (data.data());
    for (size_t k = 0; k <= size / 2; ++k)
    {
        const double hz = std::max (40.0, (double) k * fs / (double) size);
        const float g = (float) std::pow (10.0, ai::spectrumAt (want, std::min (hz, 20000.0)) / 20.0);
        data[2 * k] *= g;
        data[2 * k + 1] *= g;
    }
    fft.performRealOnlyInverseTransform (data.data());
    std::vector<float> out (data.begin(), data.begin() + (std::ptrdiff_t) take.size());
    float peak = 0.0f;
    for (float v : out) peak = std::max (peak, std::abs (v));
    for (auto& v : out) v *= 0.35f / std::max (1.0e-6f, peak);   // -9 dBFS peaks, like the other takes
    return out;
}

// --- Running the AI ------------------------------------------------------------------------------------
struct Run
{
    ai::Features f;
    ai::Result r;
    Values current {};   // the settings the AI started from
    double analyseSeconds = 0.0;
};

const FactoryPreset& preset (const char* name)
{
    for (const auto& p : factoryPresets()) if (p.name == name) return p;
    return factoryPresets().front();
}

// A new plugin with the preset loaded (its chain plus the singer's modules of the standard chain).
Values presetValues (const FactoryPreset& p)
{
    auto v = defaultValues();
    const auto& t = paramTable();
    for (const auto& [id, value] : p.values)
        for (size_t i = 0; i < t.size(); ++i)
            if (t[i].id == id) { v[i] = (float) value; break; }
    setChain (v, mergePresetChain (p.chain, standardChain(), {}));
    return v;
}

Run runAi (const std::vector<float>& take, const char* presetName)
{
    Run run;
    ai::Recording rec;
    rec.voice = take;
    rec.sampleRate = fs;
    const auto t0 = std::chrono::steady_clock::now();
    run.f = ai::analyse (rec);
    run.analyseSeconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    const auto& p = preset (presetName);
    ai::Request req;
    req.current = presetValues (p);
    req.presetName = p.name;
    req.presetCategory = p.category;
    req.diagnostics = std::getenv ("VS_AI_VERBOSE") != nullptr;
    run.current = req.current;
    run.r = ai::optimise (rec, run.f, req);
    return run;
}

Values resultValues (const Run& run)
{
    auto v = run.current;
    for (const auto& [p, value] : run.r.values) v[(size_t) p] = value;
    return v;
}

// The processed voice (tone and dynamics only: no effects, no limiter) and its long-term spectrum.
ai::Spectrum processedSpectrum (const Run& run, const std::vector<float>& take)
{
    auto v = resultValues (run);
    Chain toneAndDynamics;
    for (const auto& m : chainOf (v))
        if (isSingerModule (m.type) || m.type == MType::eq || m.type == MType::comp || m.type == MType::multiband || m.type == MType::deesser)
            toneAndDynamics.add (m);
    setChain (v, toneAndDynamics);
    VocalEngine e;
    e.prepare (fs);
    if (! run.r.noisePrint.empty()) e.setNoiseProfile (run.r.noisePrint);
    std::vector<float> l (take.size()), r (take.size());
    for (size_t pos = 0; pos < take.size(); pos += 512)
    {
        const int n = (int) std::min<size_t> (512, take.size() - pos);
        e.process (take.data() + pos, nullptr, nullptr, nullptr, n, l.data() + pos, r.data() + pos, v, Context {});
    }
    for (size_t i = 0; i < l.size(); ++i) l[i] = 0.5f * (l[i] + r[i]);
    return ai::measureSpectrum (run.f, l, e.getLatency());
}

// 1/3-octave-smoothed difference of two spectra (level-matched), weighted like the AI's fit.
double spectralDistance (const ai::Spectrum& a, const ai::Spectrum& b, double lo, double hi)
{
    const auto sa = ai::smoothSpectrum (a, 1.0 / 6.0), sb = ai::smoothSpectrum (b, 1.0 / 6.0);
    std::vector<double> d, w;
    for (int k = 0; k < ai::Bands::count; k += 2)
    {
        const double f = ai::Bands::freq (k);
        if (f < lo || f > hi || sa[(size_t) k] <= ai::emptyDb + 1.0f || sb[(size_t) k] <= ai::emptyDb + 1.0f) continue;
        d.push_back (sa[(size_t) k] - sb[(size_t) k]);
        w.push_back (f >= 200.0 && f <= 5000.0 ? 1.0 : 0.6);
    }
    double sw = 0.0, m = 0.0;
    for (size_t i = 0; i < d.size(); ++i) { sw += w[i]; m += w[i] * d[i]; }
    m /= sw;
    double e = 0.0;
    for (size_t i = 0; i < d.size(); ++i) e += w[i] * (d[i] - m) * (d[i] - m);
    return std::sqrt (e / sw);
}

void printRun (const char* name, const Run& run)
{
    const auto& r = run.r;
    std::printf ("  %-26s valid %d  tone %3.0f  sib %3.0f  dyn %3.0f  rec %3.0f  | tone err %.2f -> %.2f dB  sib %+.1f (target %+.1f)  c1 %.1f  c2 %.1f | %.2f + %.2f s\n",
                 name, (int) r.valid, r.scores.tone, r.scores.sibilance, r.scores.dynamics, r.scores.recording, r.tonalErrorBeforeDb, r.tonalErrorDb,
                 r.sibilanceDb, r.sibilanceTargetDb, r.comp1Gr, r.comp2Gr, run.analyseSeconds, r.seconds);
}

void printTimes (const Run& run)
{
    if (std::getenv ("VS_AI_TIMES") == nullptr) return;
    std::printf ("      analyse %.3f s\n", run.analyseSeconds);
    for (const auto& [stage, sec] : run.r.timings) std::printf ("      %-28s %.3f s\n", stage.toRawUTF8(), sec);
}

void printReport (const Run& run)
{
    for (const auto& line : run.f.debug) std::printf ("      ~ %s\n", line.toRawUTF8());
    for (const auto& line : run.r.debug) std::printf ("      # %s\n", line.toRawUTF8());
    for (const auto& [stage, sec] : run.r.timings) std::printf ("      # %-28s %.3f s\n", stage.toRawUTF8(), sec);
    for (const auto& line : run.r.report)
        std::printf ("      %s %-60s -> %s\n", line.kind == ai::ReportLine::warning ? "!" : line.kind == ai::ReportLine::fix ? "*" : " ",
                     line.found.toRawUTF8(), line.action.toRawUTF8());
}

float valueOf (const Run& run, int param)
{
    for (const auto& [p, v] : run.r.values) if (p == param) return v;
    return run.current[(size_t) param];
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const bool verbose = std::getenv ("VS_AI_VERBOSE") != nullptr;

    SingerSpec male;
    male.notes = { 45, 48, 50, 52, 55, 52, 50, 48, 47, 45, 52, 57, 55, 52 };   // A2 - A3 (A minor)
    male.seed = 3;
    SingerSpec female;
    female.notes = { 69, 72, 74, 76, 79, 77, 76, 74, 72, 71, 69, 76, 81, 79 };   // A4 - A5
    female.seed = 4;
    SingerSpec rapper = male;
    rapper.rap = true;
    rapper.notes = { 50, 50, 52, 50, 48, 50, 52, 53 };
    rapper.centsSpread = 40.0;
    rapper.seed = 5;

    if (std::getenv ("VS_DEESS_PROBE") != nullptr)
    {
        SingerSpec harsh = male;
        harsh.sibilanceDb = 10.0;
        const auto take = sing (harsh);
        ai::Recording rec;
        rec.voice = take;
        rec.sampleRate = fs;
        const auto f = ai::analyse (rec);
        std::printf ("raw ratio %.1f, sib freq %.0f\n", ai::measureSibilance (f, take, 0), f.sibFreq);
        for (double thr : { 0.0, -8.0, -15.0, -25.0 })
        {
            DeEsser d;
            d.prepare (fs);
            std::vector<float> y (take.size());
            for (size_t i = 0; i < take.size(); i += 32)
            {
                d.setParams (7400.0, thr, 15.0, false);
                d.update();
                for (size_t k = i; k < std::min (take.size(), i + 32); ++k) y[k] = d.process (take[k]);
            }
            const auto sp = ai::measureSpectrum (f, y, 0, ai::FrameClass::sibilant);
            const auto sp0 = ai::measureSpectrum (f, take, 0, ai::FrameClass::sibilant);
            std::printf ("thr %5.1f: ratio %.1f, vowels %.2f dB, S spectrum change 3k %.1f 5k %.1f 7k %.1f 9k %.1f\n", thr, ai::measureSibilance (f, y, 0),
                         ai::measureVowels (f, y, 0) - ai::measureVowels (f, take, 0),
                         ai::spectrumAt (sp, 3000) - ai::spectrumAt (sp0, 3000), ai::spectrumAt (sp, 5000) - ai::spectrumAt (sp0, 5000),
                         ai::spectrumAt (sp, 7000) - ai::spectrumAt (sp0, 7000), ai::spectrumAt (sp, 9000) - ai::spectrumAt (sp0, 9000));
        }
        return 0;
    }
    if (std::getenv ("VS_AI_HARSH") != nullptr)
    {
        SingerSpec harsh = male;
        harsh.sibilanceDb = 10.0;
        const auto run = runAi (sing (harsh), "Pop Lead");
        printRun ("harsh S", run);
        printReport (run);
        return 0;
    }
    const auto maleTake = sing (male);
    const auto femaleTake = sing (female);

    // --- 1. Clean takes -------------------------------------------------------------------------------
    std::printf ("1. Clean takes\n");
    const auto maleClean = runAi (maleTake, "Pop Lead");
    const auto femaleClean = runAi (femaleTake, "Pop Lead");
    printRun ("male, Pop Lead", maleClean);
    printTimes (maleClean);
    if (verbose) printReport (maleClean);
    printRun ("female, Pop Lead", femaleClean);
    if (verbose) printReport (femaleClean);
    check (maleClean.r.valid && femaleClean.r.valid, "both takes analysed");
    check (maleClean.f.key == 9 && maleClean.f.minor && femaleClean.f.key == 9 && femaleClean.f.minor, "key A minor for both");
    check (maleClean.f.lowF0 > 100.0f && maleClean.f.lowF0 < 125.0f && femaleClean.f.lowF0 > 400.0f && femaleClean.f.lowF0 < 480.0f, "voice ranges measured");
    check (std::abs (maleClean.f.refHz - 440.0f) < 0.01f, "A4 stays 440 Hz for a well-tuned singer");
    // The synthetic voices are much darker than a pop vocal: the EQ may brighten them only as far as it
    // sounds natural (+6 dB), so it must move clearly towards the target and say why it stopped.
    auto warnsDark = [] (const Run& r) { for (const auto& l : r.r.report) if (l.kind == ai::ReportLine::warning && l.found.contains ("darker")) return true; return false; };
    auto sibOk = [] (const Run& r)
    {
        return r.r.sibilanceDb <= r.r.sibilanceTargetDb + 1.0f || (r.r.sibilanceLimited && r.r.sibilanceDb <= r.r.sibilanceBeforeDb - 3.0f);
    };
    auto improves = [&warnsDark] (const Run& r)
    {
        return r.r.tonalErrorDb <= 2.0f || r.r.tonalErrorDb <= 0.65f * r.r.tonalErrorBeforeDb
               || (warnsDark (r) && r.r.tonalErrorDb < r.r.tonalErrorBeforeDb - 1.0f);
    };
    std::printf ("  tone error before -> after: male %.1f -> %.1f dB, female %.1f -> %.1f dB\n", maleClean.r.tonalErrorBeforeDb, maleClean.r.tonalErrorDb,
                 femaleClean.r.tonalErrorBeforeDb, femaleClean.r.tonalErrorDb);
    check (improves (maleClean) && improves (femaleClean), "tone moves clearly towards the Pop target");
    check (maleClean.r.tonalErrorDb <= 2.0f || warnsDark (maleClean), "a target out of natural reach is explained in the report");

    // A voice whose sound is within natural EQ reach of the target must land on it.
    {
        // On the Pop target, then recorded with a boomy, honky, dull mic (all within natural EQ reach).
        const auto near = filtered (ontoTarget (maleTake, ai::targetFor ("Pop Lead", "Pop")),
                                    { lowShelfAt (200, 4), peak (3000, 1.2, -3), highShelfAt (7000, -4), peak (700, 2.0, 3) });
        const auto run = runAi (near, "Pop Lead");
        printRun ("reachable voice", run);
        if (verbose) printReport (run);
        std::printf ("  reachable voice: %.1f -> %.1f dB from the Pop target\n", run.r.tonalErrorBeforeDb, run.r.tonalErrorDb);
        check (run.r.tonalErrorDb < 2.0f && run.r.scores.tone >= 80.0f, "reachable target: within 2 dB, tone score 80+");
        check (sibOk (run), "  S sounds on target or de-essed as far as the vowels allow");
    }
    if (std::getenv ("VS_AI_STOP1") != nullptr) return failures;
    check (std::abs (maleClean.r.comp1Gr - 5.0f) < 1.0f && std::abs (maleClean.r.comp2Gr - 3.0f) < 1.0f, "compression lands on the Pop amounts");
    // S on target, or the de-esser stopped at the limit that keeps the vowels bright after doing real work.
    check (sibOk (maleClean) && sibOk (femaleClean), "S sounds on the Pop target (or de-essed as far as the vowels allow)");
    // (diagnostic mode renders the pre-chain seven more times, so the time is only judged without it)
    check (verbose || maleClean.analyseSeconds + maleClean.r.seconds < 5.0, "analysis + fit in under 5 s");
    const auto maleRef = processedSpectrum (maleClean, maleTake);

    // --- 2. Bad recordings converge on the same result ------------------------------------------------
    std::printf ("\n2. Bad recordings of the same singer\n");
    struct Case { const char* name; std::vector<float> take; };
    std::vector<Case> cases;
    cases.push_back ({ "resonant mic 2.4 kHz", filtered (maleTake, { peak (2400, 8, 8) }) });
    cases.push_back ({ "proximity bass +8 dB", filtered (maleTake, { lowShelfAt (220, 8) }) });
    cases.push_back ({ "dark mic -7 dB highs", filtered (maleTake, { highShelfAt (4500, -7) }) });
    cases.push_back ({ "thin mic -6 dB lows", filtered (maleTake, { lowShelfAt (300, -6) }) });
    cases.push_back ({ "boxy room 500 Hz", filtered (maleTake, { peak (500, 2, 5) }) });
    cases.push_back ({ "nasal 1.1 kHz", filtered (maleTake, { peak (1100, 3, 5) }) });
    cases.push_back ({ "quiet take -18 dB", maleTake });
    for (auto& v : cases.back().take) v *= 0.126f;
    for (auto& c : cases)
    {
        const auto run = runAi (c.take, "Pop Lead");
        const double d = spectralDistance (processedSpectrum (run, c.take), maleRef, 150.0, 12000.0);
        printRun (c.name, run);
        if (verbose) printReport (run);
        std::printf ("      distance to the clean-take result: %.2f dB\n", d);
        check (run.r.valid && d < 2.0, "  converges on the clean result (within 2 dB)");
    }

    // --- 3. Recording problems are found ----------------------------------------------------------------
    std::printf ("\n3. Recording problems\n");
    {
        const auto run = runAi (filtered (maleTake, { peak (2400, 8, 8) }), "Pop Lead");
        bool found = false;
        for (const auto& r : run.f.resonances) found |= std::abs (std::log2 (r.freq / 2400.0)) < 1.0 / 12.0;
        std::printf ("  resonances:");
        for (const auto& r : run.f.resonances) std::printf (" %.0f Hz (+%.1f dB, Q %.1f, conf %.2f)", r.freq, r.excessDb, r.q, r.confidence);
        std::printf ("\n");
        check (found, "mic resonance at 2.4 kHz found within 1/12 octave");
    }
    {
        const auto clean = runAi (maleTake, "Pop Lead");
        std::printf ("  clean take resonances: %d\n", (int) clean.f.resonances.size());
        check (clean.f.resonances.size() <= 1, "no false resonances on a clean take");
    }
    for (double base : { 50.0, 60.0 })
    {
        const auto run = runAi (withHum (maleTake, base, -50.0), "Pop Lead");
        if (verbose) printReport (run);
        std::printf ("  hum %.0f Hz: found %.0f Hz, prominence %.1f / %.1f / %.1f dB\n", base, run.f.humHz, run.f.humProminence[0], run.f.humProminence[1], run.f.humProminence[2]);
        check (std::abs (run.f.humHz - base) < 0.5, "mains hum found (50 / 60 Hz)");
        bool notched = false;
        for (int b = 0; b < numEqBands; ++b)
            notched |= valueOf (run, eqParam (b, eqOn)) > 0.5f && juce::roundToInt (valueOf (run, eqParam (b, eqType))) == vs::notch
                     && std::abs (std::fmod (valueOf (run, eqParam (b, eqFreq)), (float) base)) < 1.0f;
        check (notched, "  notch filter placed on a hum harmonic");
    }
    {
        const auto run = runAi (withRoom (maleTake, 0.9, 0.6), "Pop Lead");
        if (verbose) printReport (run);
        std::printf ("  room: estimated %.2f s, De-Room %.0f%%\n", run.f.roomDecaySec, valueOf (run, pDeroom));
        check (run.f.roomDecaySec > 0.35f && valueOf (run, pDeroom) > 5.0f, "reverberant room found and De-Room set");
        const auto dry = runAi (maleTake, "Pop Lead");
        check (dry.f.roomDecaySec < 0.35f && valueOf (dry, pDeroom) < 1.0f, "dry take: no De-Room");
    }
    {
        const auto run = runAi (withNoise (maleTake, -52.0, 7), "Pop Lead");
        std::printf ("  noise: SNR %.1f dB, Denoise %.0f%% (mode %.0f), print %d bins\n", run.f.snrDb, valueOf (run, pDenoise), valueOf (run, pDenoiseMode), (int) run.r.noisePrint.size());
        check (valueOf (run, pDenoise) > 20.0f && ! run.r.noisePrint.empty() && valueOf (run, pDenoiseMode) > 0.5f, "noisy take: denoise with a learned noise print");
        const auto clean = runAi (maleTake, "Pop Lead");
        check (valueOf (clean, pDenoise) < 1.0f, "clean take: no denoise");
    }
    {
        SingerSpec harsh = male;
        harsh.sibilanceDb = 10.0;
        const auto run = runAi (sing (harsh), "Pop Lead");
        if (verbose) printReport (run);
        std::printf ("  harsh S: raw %+.1f dB, chain without de-esser %+.1f dB, after %+.1f dB (target %+.1f), range %.1f dB, limited %d\n", run.f.sibRatioDb,
                     run.r.sibilanceBeforeDb, run.r.sibilanceDb, run.r.sibilanceTargetDb, valueOf (run, pDeessRange), (int) run.r.sibilanceLimited);
        check (run.r.sibilanceBeforeDb - run.r.sibilanceDb >= 6.0f, "harsh S: at least 6 dB taken off");
        check (sibOk (run), "harsh S: on target or de-essed as far as the vowels allow");
    }
    {
        auto loud = maleTake;
        for (auto& v : loud) v = std::clamp (v * 14.0f, -1.0f, 1.0f);
        const auto run = runAi (loud, "Pop Lead");
        bool warned = false;
        for (const auto& l : run.r.report) warned |= l.kind == ai::ReportLine::warning && l.found.contains ("clips");
        std::printf ("  clipping: %d samples\n", run.f.clippedSamples);
        check (warned, "clipping reported with advice");
    }

    // --- 4. Pitch -----------------------------------------------------------------------------------------
    std::printf ("\n4. Pitch\n");
    {
        SingerSpec tuned = male;
        tuned.a4 = 432.0;
        tuned.centsSpread = 6.0;
        const auto run = runAi (sing (tuned), "Pop Lead");
        std::printf ("  band tuned to 432 Hz: offset %.1f cents (strength %.2f) -> A4 = %.1f Hz, key %d%s\n", run.f.tuningCents, run.f.tuningStrength, run.f.refHz, run.f.key, run.f.minor ? "m" : "");
        check (std::abs (run.f.refHz - 432.0f) < 1.0f && std::abs (valueOf (run, pTuneRef) - 432.0f) < 1.0f, "A4 = 432 Hz found and set");
        check (run.f.key == 9 && run.f.minor, "key still A minor on the 432 Hz grid");
    }
    {
        SingerSpec sloppy = male;
        sloppy.centsSpread = 30.0;
        const auto good = runAi (maleTake, "Pop Lead");
        const auto bad = runAi (sing (sloppy), "Pop Lead");
        std::printf ("  intonation: good singer %.1f cents -> tune %.0f%%, sloppy %.1f cents -> tune %.0f%%\n",
                     good.f.intonationCents, valueOf (good, pTune), bad.f.intonationCents, valueOf (bad, pTune));
        check (bad.f.intonationCents > good.f.intonationCents + 5.0f && valueOf (bad, pTune) > valueOf (good, pTune), "a sloppier singer gets more correction");
        check (std::abs (bad.f.refHz - 440.0f) < 0.01f, "sloppy intonation does not move the A4 reference");
    }
    {
        const auto run = runAi (sing (rapper), "Rap Dry");
        std::printf ("  rap: stability %.2f, speech-like %d, suggestion \"%s\"\n", run.f.stability, (int) run.f.speechLike, run.r.suggestion.presetName.toRawUTF8());
        check (run.f.speechLike && run.r.suggestion.presetName == "Rap Dry", "rap delivery recognised");
        const auto sung = runAi (maleTake, "Pop Lead");
        check (! sung.f.speechLike, "singing is not mistaken for rap");
    }

    // --- 5. Every style ---------------------------------------------------------------------------------------
    std::printf ("\n5. Every style target\n");
    for (const char* name : { "Default", "Pop Lead", "Pop Ballad", "Hyperpop", "Trap Lead (Hard Tune)", "Rap Dry", "R&B Smooth", "Rock Lead",
                              "Lo-Fi Tape", "Fuzz Scream", "Acoustic / Folk", "Podcast / Spoken" })
    {
        const auto run = runAi (femaleTake, name);
        printRun (name, run);
        if (verbose) printReport (run);
        const auto& t = ai::targetFor (preset (name).name, preset (name).category);
        bool inRange = true;
        for (const auto& [p, v] : run.r.values)
        {
            const auto& info = paramTable()[(size_t) p];
            inRange &= std::isfinite (v) && v >= info.min - 1.0e-3f && v <= info.max + 1.0e-3f;
        }
        bool eqSafe = true;
        for (int inst = 0; inst < 2; ++inst)
            for (int b = 0; b < numEqBands; ++b)
                if (valueOf (run, eqParamOf (inst, b, eqOn)) > 0.5f)
                    eqSafe &= valueOf (run, eqParamOf (inst, b, eqGain)) <= 8.01f && valueOf (run, eqParamOf (inst, b, eqGain)) >= -9.01f;
        check (run.r.valid && inRange && eqSafe, "  valid, every value in range, EQ bands within +8 / -9 dB");
        check (std::abs (run.r.comp1Gr - t.c1GrDb) < 1.0f && std::abs (run.r.comp2Gr - t.c2GrDb) < 1.0f, "  compression on target (within 1 dB)");
        check (improves (run), "  tone moves clearly towards the style target");
    }

    // --- 7. Cleaners do no harm ------------------------------------------------------------------------
    std::printf ("\n7. Cleaners do no harm\n");
    {
        // De-click on a bright voice: the glottal pulses are not clicks.
        const auto bright = filtered (maleTake, { highShelfAt (2500, 9) });
        auto highs = [] (const std::vector<float>& x, size_t from)
        {
            gs::Biquad hp;
            hp.setHighPass (fs, 4000.0, 0.7071);
            double p = 0.0;
            for (size_t i = from; i < x.size(); ++i) { const double h = hp.process (x[i]); p += h * h; }
            return 10.0 * std::log10 (p + 1.0e-20);
        };
        DeClicker dc;
        dc.prepare (fs);
        dc.setAmount (0.45);
        std::vector<float> y (bright.size());
        for (size_t i = 0; i < bright.size(); ++i) y[i] = dc.process (bright[i], false);
        const int lat = dc.getLatency();
        std::vector<float> aligned (y.begin() + lat, y.end());
        const double loss = highs (bright, 0) - highs (aligned, 0);
        std::printf ("  de-click 45%% on a bright voice: highs change %.2f dB\n", -loss);
        check (loss < 1.0, "de-click leaves a bright voice's highs alone (< 1 dB)");

        // Real clicks in a pause are removed.
        std::vector<float> clicks ((size_t) (3.0 * fs), 0.0f);
        std::mt19937 rng (4);
        std::normal_distribution<double> g (0.0, 0.0003);
        for (auto& v : clicks) v = (float) g (rng);
        std::vector<size_t> at;
        for (size_t k = (size_t) (0.25 * fs); k + 100 < clicks.size(); k += (size_t) (0.5 * fs))
        {
            at.push_back (k);
            for (int i = 0; i < 12; ++i) clicks[k + (size_t) i] += (float) (0.3 * std::sin (juce::MathConstants<double>::pi * i / 12.0) * (i % 2 ? -1.0 : 1.0));
        }
        DeClicker dc2;
        dc2.prepare (fs);
        dc2.setAmount (0.6);
        std::vector<float> z (clicks.size());
        for (size_t i = 0; i < clicks.size(); ++i) z[i] = dc2.process (clicks[i], false);
        double before = 0.0, after = 0.0;
        for (size_t k : at)
            for (size_t i = k; i < k + 24; ++i) { before += (double) clicks[i] * clicks[i]; after += (double) z[i + (size_t) lat] * z[i + (size_t) lat]; }
        const double reduction = 10.0 * std::log10 (before / (after + 1.0e-20));
        std::printf ("  de-click 60%% on clicks in a pause: %.1f dB less click energy\n", reduction);
        check (reduction >= 10.0, "real clicks are removed (10 dB or more)");
    }

    // --- 8. The chain ---------------------------------------------------------------------------------------
    std::printf ("\n8. The chain\n");
    {
        SingerSpec harsh = male;
        harsh.sibilanceDb = 10.0;
        const auto take = sing (harsh);
        auto render = [&take] (const Values& v)
        {
            VocalEngine e;
            e.prepare (fs);
            std::vector<float> l (take.size()), r (take.size());
            for (size_t pos = 0; pos < take.size(); pos += 512)
            {
                const int n = (int) std::min<size_t> (512, take.size() - pos);
                e.process (take.data() + pos, nullptr, nullptr, nullptr, n, l.data() + pos, r.data() + pos, v, Context {});
            }
            return l;
        };
        using M = MType;
        auto withChain = [] (Values v, std::initializer_list<ModuleRef> modules)
        {
            Chain c;
            for (auto m : modules) c.add (m);
            setChain (v, c);
            return v;
        };
        auto distance = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            double d = 0.0, e = 0.0;
            for (size_t k = 4096; k < x.size(); ++k) { d += ((double) x[k] - y[k]) * ((double) x[k] - y[k]); e += (double) y[k] * y[k]; }
            return std::sqrt (d / (e + 1.0e-20));
        };

        // Many modules, several of a kind, in two different orders.
        auto v = presetValues (preset ("Pop Lead"));
        v[pGrit] = 30.0f;
        v[pExciter] = 40.0f;
        for (int inst = 1; inst < 4; ++inst)
        {
            v[(size_t) eqParamOf (inst, 2, eqOn)] = 1.0f;
            v[(size_t) eqParamOf (inst, 2, eqType)] = (float) bell;
            v[(size_t) eqParamOf (inst, 2, eqFreq)] = 1000.0f * (float) inst;
            v[(size_t) eqParamOf (inst, 2, eqGain)] = 4.0f;
        }
        v[(size_t) modParam (M::comp, 2, cThr)] = -30.0f;
        v[(size_t) modParam (M::comp, 3, cThr)] = -26.0f;
        v[(size_t) modParam (M::comp, 3, cStyle)] = 2.0f;
        const std::initializer_list<ModuleRef> many { { M::eq, 0 }, { M::eq, 1 }, { M::eq, 2 }, { M::eq, 3 }, { M::deesser, 0 }, { M::deesser, 1 },
                                                      { M::comp, 0 }, { M::comp, 1 }, { M::comp, 2 }, { M::comp, 3 }, { M::saturation, 0 }, { M::air, 0 } };
        const auto all = withChain (v, many);
        const auto reversed = withChain (v, { { M::air, 0 }, { M::saturation, 0 }, { M::comp, 3 }, { M::comp, 2 }, { M::comp, 1 }, { M::comp, 0 },
                                              { M::deesser, 1 }, { M::deesser, 0 }, { M::eq, 3 }, { M::eq, 2 }, { M::eq, 1 }, { M::eq, 0 } });
        const auto a1 = render (all), a2 = render (reversed);
        bool clean = true;
        for (const auto* x : { &a1, &a2 })
            for (float smp : *x) clean &= std::isfinite (smp) && std::abs (smp) < 4.0f;
        const double orderDiff = distance (a1, a2);
        std::printf ("  12 modules: clean %d, the order changes the sound by %.1f dB\n", (int) clean, 20.0 * std::log10 (orderDiff + 1.0e-12));
        check (clean && orderDiff > 0.01, "many modules (four EQs, four compressors) render cleanly in any order and the order matters");

        // Every module type, after a stereo module too (EQ, compressor and de-esser after the reverb).
        {
            auto every = presetValues (preset ("Pop Lead"));
            every[pSpace] = 40.0f;
            every[pEcho] = 30.0f;
            every[pMod] = 30.0f;
            every[pDouble] = 40.0f;
            every[pStereoize] = 40.0f;
            every[pGrit] = 30.0f;
            every[pExciter] = 30.0f;
            every[pDenoise] = 30.0f;
            every[pDeclick] = 30.0f;
            every[pBreath] = 30.0f;
            every[pTune] = 60.0f;
            every[pHarmony] = 40.0f;
            const auto x = render (withChain (every, { { M::cleanEq, 0 }, { M::declick, 0 }, { M::denoise, 0 }, { M::gate, 0 }, { M::plosive, 0 },
                                                       { M::breath, 0 }, { M::ride, 0 }, { M::tune, 0 }, { M::reverb, 0 }, { M::eq, 0 }, { M::comp, 0 },
                                                       { M::multiband, 0 }, { M::deesser, 0 }, { M::saturation, 0 }, { M::air, 0 }, { M::modulation, 0 },
                                                       { M::doubler, 0 }, { M::fan, 0 }, { M::stutter, 0 }, { M::filter, 0 }, { M::imager, 0 },
                                                       { M::sit, 0 }, { M::delay, 0 }, { M::reverse, 0 } }));
            bool ok = true;
            double energy = 0.0;
            for (float smp : x) { ok &= std::isfinite (smp) && std::abs (smp) < 4.0f; energy += (double) smp * smp; }
            check (ok && energy > 1.0, "every module type together, dynamics after the reverb and harmonies: renders cleanly");
        }

        // A module at 50 % MIX is exactly half the module in parallel with the signal in front of it.
        auto lin = withChain (v, {});
        const auto cA = ModuleRef { M::comp, 2 };
        lin[(size_t) modParam (cA, cThr)] = -34.0f;
        lin[(size_t) modParam (cA, cRatio)] = 8.0f;
        const auto dry = render (lin), wet = render (withChain (lin, { cA }));
        auto half = withChain (lin, { cA });
        half[(size_t) mixParamOf (cA)] = 50.0f;
        const auto mixed = render (half);
        std::vector<float> expected (dry.size());
        for (size_t k = 0; k < dry.size(); ++k) expected[k] = 0.5f * (dry[k] + wet[k]);
        const double mixErr = distance (mixed, expected), compEffect = distance (wet, dry);
        std::printf ("  compressor at 50%% mix vs. half dry + half wet: %.1f dB (the compressor itself changes the signal by %.1f dB)\n",
                     20.0 * std::log10 (mixErr + 1.0e-12), 20.0 * std::log10 (compEffect + 1.0e-12));
        check (compEffect > 0.05 && mixErr < 1.0e-3, "MIX blends the module in parallel (50 % = half dry, half wet)");

        // A module id twice in the slots counts once.
        auto dup = lin;
        const int eq1 = ModuleRef { M::eq, 0 }.id(), ca = cA.id();
        for (int k = 0; k < 4; ++k) dup[(size_t) (pChain1 + k)] = (float) (k == 2 ? ca : eq1);
        const auto units = chainOf (dup);
        const bool dedup = units.size == 2 && units[0] == ModuleRef { M::eq, 0 } && units[1] == cA;
        const double dupDiff = distance (render (dup), render (withChain (lin, { { M::eq, 0 }, cA })));
        check (dedup && dupDiff < 1.0e-6, "a module placed twice is used once");

        // The AI fits its own modules the same way whatever the user adds after them.
        ai::Recording rec;
        rec.voice = take;
        rec.sampleRate = fs;
        const auto f = ai::analyse (rec);
        auto fit = [&] (const Values& current, bool manual, const char* name = "Pop Lead")
        {
            ai::Request req;
            req.current = current;
            req.presetName = name;
            req.presetCategory = preset (name).category;
            req.orderManual = manual;
            return ai::optimise (rec, f, req);
        };
        auto valueIn = [] (const ai::Result& r, const Values& current, int param)
        {
            for (const auto& [q, value] : r.values) if (q == param) return value;
            return current[(size_t) param];
        };
        const auto base = presetValues (preset ("Pop Lead"));
        auto extra = base;
        {
            auto c = chainOf (base);
            c.add ({ M::comp, 3 });
            c.add ({ M::eq, 2 });
            setChain (extra, c);
        }
        const auto mine = ModuleRef { M::comp, 3 };
        extra[(size_t) roleParamOf (mine)] = compManual;
        extra[(size_t) modParam (mine, cThr)] = -40.0f;
        extra[(size_t) modParam (mine, cRatio)] = 20.0f;
        extra[(size_t) eqParamOf (2, 0, eqOn)] = 1.0f;
        extra[(size_t) eqParamOf (2, 0, eqType)] = (float) highShelf;
        extra[(size_t) eqParamOf (2, 0, eqGain)] = 9.0f;
        const auto plain = fit (base, true), withExtra = fit (extra, true);
        float maxDiff = 0.0f;
        const auto roles = chainOf (base);
        for (size_t q = 0; q < paramTable().size(); ++q)
        {
            const auto& info = paramTable()[q];
            if (info.type == M::none || ! roles.contains ({ info.type, info.inst })) continue;
            if (info.type == M::eq || info.type == M::deesser || info.type == M::comp)
                maxDiff = std::max (maxDiff, std::abs (valueIn (plain, base, (int) q) - valueIn (withExtra, extra, (int) q)));
        }
        bool extraTouched = false;
        for (const auto& [q, value] : withExtra.values)
        {
            const auto& info = paramTable()[(size_t) q];
            extraTouched |= (ModuleRef { info.type, info.inst } == mine || (info.type == M::eq && info.inst == 2)) && std::abs (value - extra[(size_t) q]) > 1.0e-6f;
        }
        std::printf ("  AI with a manual compressor + EQ added after its modules: largest change of its own settings %.4f, yours touched %d\n",
                     maxDiff, (int) extraTouched);
        check (plain.valid && withExtra.valid && maxDiff < 1.0e-3f && ! extraTouched,
               "the AI fits its own modules the same and never touches the modules that are yours");

        // Two AI EQs: the corrective cuts go to the Clean-Up EQ in front of the compressors, the tonal curve
        // to the Tone EQ after them (the tone stage runs there too).
        {
            const auto hum = runAi (withHum (maleTake, 50.0, -50.0), "Pop Lead");
            const auto vals = resultValues (hum);
            int notches1 = 0, bells2 = 0, notches2 = 0;
            for (int b = 0; b < numEqBands; ++b)
            {
                if (vals[(size_t) eqParamOf (0, b, eqOn)] > 0.5f && juce::roundToInt (vals[(size_t) eqParamOf (0, b, eqType)]) == vs::notch) ++notches1;
                if (vals[(size_t) eqParamOf (1, b, eqOn)] > 0.5f && juce::roundToInt (vals[(size_t) eqParamOf (1, b, eqType)]) == vs::notch) ++notches2;
                if (vals[(size_t) eqParamOf (1, b, eqOn)] > 0.5f && juce::roundToInt (vals[(size_t) eqParamOf (1, b, eqType)]) == vs::bell) ++bells2;
            }
            const auto c = chainOf (vals);
            const bool toneAfter = c.indexOf ({ M::eq, 1 }) > c.indexOf ({ M::comp, 1 }) && c.indexOf ({ M::eq, 0 }) < c.indexOf ({ M::comp, 0 });
            std::printf ("  hum take, Pop Lead: Clean-Up EQ notches %d, Tone EQ notches %d / bells %d; tone EQ = EQ %d\n", notches1, notches2, bells2,
                         toneEqOf (c, vals).inst + 1);
            check (notches1 >= 1 && notches2 == 0 && toneAfter && toneEqOf (c, vals) == ModuleRef { M::eq, 1 },
                   "two AI EQs: cuts in the Clean-Up EQ before the compressors, the tone EQ after them");
        }

        // A Target compressor (the parallel New York compressor of the hip-hop presets) hits its own gain
        // reduction on this voice.
        {
            const auto trap = runAi (maleTake, "Trap Lead (Hard Tune)");
            const auto vals = resultValues (trap);
            const ModuleRef ny { M::comp, 2 };
            const bool present = chainOf (vals).contains (ny);
            // Measure it: the finished chain (tone and dynamics), the compressor's average reduction while singing.
            auto measured = vals;
            Chain td;
            for (const auto& m : chainOf (vals))
                if (m.type == M::eq || m.type == M::comp || m.type == M::deesser || m.type == M::cleanEq || m.type == M::ride) td.add (m);
            setChain (measured, td);
            measured[pInput] = vals[pInput];
            ChainProcessor chain;
            chain.prepare (fs, &td);
            const Macros neutral;
            double sum = 0.0;
            int n = 0;
            int64_t t = 0;
            const float g = (float) std::pow (10.0, vals[pInput] / 20.0);
            for (size_t pos = 0; pos + 32 <= maleTake.size(); pos += 32)
            {
                chain.configure (measured, Context {}, neutral, false, nullptr, t);
                double level = 0.0;
                for (size_t i = 0; i < 32; ++i)
                {
                    float l = maleTake[pos + i] * g, r = l;
                    level += (double) l * l;
                    chain.process (l, r, 0.0f, t++);
                }
                chain.updateMeters();
                if (10.0 * std::log10 (level / 32.0 + 1.0e-20) > -40.0) { sum += chain.getModuleGr (td.indexOf (ny)); ++n; }
            }
            const double avg = n > 0 ? sum / n : 0.0;
            std::printf ("  trap lead: New York compressor in the chain %d, target %.1f dB, measured %.1f dB average while singing\n", (int) present,
                         vals[(size_t) modParam (ny, cTarget)], avg);
            check (present && std::abs (avg - vals[(size_t) modParam (ny, cTarget)]) < 3.0, "an AI Target compressor is calibrated to its gain reduction");
        }

        // The AI builds the chain: a noisy, clicky take gets the repair modules it needs (not when built by hand).
        {
            auto noisy = withNoise (maleTake, -52.0, 7);
            const auto auto1 = runAi (noisy, "Pop Lead");
            const auto c = chainOf (resultValues (auto1));
            ai::Recording nrec;
            nrec.voice = noisy;
            nrec.sampleRate = fs;
            const auto nf = ai::analyse (nrec);
            ai::Request req;
            req.current = presetValues (preset ("Pop Lead"));
            req.presetName = "Pop Lead";
            req.presetCategory = "Pop";
            req.orderManual = true;
            const auto kept = ai::optimise (nrec, nf, req);
            Values kv = req.current;
            for (const auto& [q, value] : kept.values) kv[(size_t) q] = value;
            bool advised = false;
            for (const auto& l : kept.report) advised |= l.action.contains ("DENOISE");
            std::printf ("  noisy take: Denoise added %d at slot %d; hand-built chain unchanged %d, advice given %d\n", (int) c.contains ({ M::denoise, 0 }),
                         c.indexOf ({ M::denoise, 0 }) + 1, (int) (chainOf (kv) == chainOf (req.current)), (int) advised);
            check (c.contains ({ M::denoise, 0 }) && c.indexOf ({ M::denoise, 0 }) < c.indexOf ({ M::tune, 0 }),
                   "the AI adds Denoise where it belongs (before Tune) when the take needs it");
            check (chainOf (kv) == chainOf (req.current) && advised, "a chain built by hand keeps its modules; the report says what would help");
        }

        // The AI chooses where its de-esser goes; a chain set by hand is kept; modules not in the chain are left alone.
        const auto run = runAi (take, "Pop Lead");
        const auto chosen = chainOf (resultValues (run));
        std::printf ("  harsh S take: %s, S %+.1f dB (target %+.1f)\n", chainName (chosen).toRawUTF8(), run.r.sibilanceDb, run.r.sibilanceTargetDb);
        check (chosen.indexOf ({ M::deesser, 0 }) > chosen.indexOf ({ M::comp, 1 }), "harsh S: the de-esser stays after the compressors");

        auto manual = base;
        {
            Chain c;
            for (auto m : { ModuleRef { M::cleanEq, 0 }, ModuleRef { M::comp, 1 }, ModuleRef { M::deesser, 0 }, ModuleRef { M::eq, 0 },
                            ModuleRef { M::comp, 0 }, ModuleRef { M::eq, 1 } })
                c.add (m);
            setChain (manual, c);
        }
        const auto kept = fit (manual, true);
        bool moved = false;
        for (const auto& [q, value] : kept.values)
            moved |= q >= pChain1 && q < pChain1 + numChainSlots && juce::roundToInt (value) != juce::roundToInt (manual[(size_t) q]);
        check (kept.valid && ! moved, "a chain set by hand is kept by the AI");

        auto noDeess = base;
        {
            auto c = chainOf (base);
            c.remove ({ M::deesser, 0 });
            setChain (noDeess, c);
        }
        const auto without = fit (noDeess, false);
        bool deessTouched = false;
        for (const auto& [q, value] : without.values)
            deessTouched |= paramTable()[(size_t) q].type == M::deesser && std::abs (value - noDeess[(size_t) q]) > 1.0e-6f;
        check (without.valid && ! deessTouched, "a module that is not in the chain is left alone by the AI");
    }

    // --- 6. Unusable takes ------------------------------------------------------------------------------------
    std::printf ("\n6. Unusable takes\n");
    {
        std::vector<float> silence ((size_t) (16.0 * fs), 0.0f);
        const auto run = runAi (withNoise (silence, -60.0, 3), "Pop Lead");
        std::printf ("  noise only: \"%s\"\n", run.r.problem.toRawUTF8());
        check (! run.r.valid && run.r.problem.isNotEmpty(), "noise only: refused with a reason");
        std::vector<float> shortTake (maleTake.begin(), maleTake.begin() + (std::ptrdiff_t) (2.5 * fs));
        const auto run2 = runAi (shortTake, "Pop Lead");
        std::printf ("  2.5 s: \"%s\"\n", run2.r.problem.toRawUTF8());
        check (! run2.r.valid && run2.r.problem.isNotEmpty(), "too short: refused with a reason");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL AI CHECKS PASSED" : "SOME AI CHECKS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
