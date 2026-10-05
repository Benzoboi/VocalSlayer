// Offline checks for the GuitarSlayer engine. Renders a synthetic plucked-string
// signal through every mode, exercises Learn and the IR builder against known
// answers, and measures CPU use. Exit code 0 = all checks passed.

#include <juce_events/juce_events.h>
#include "Engine.h"
#include "analysis/Fft.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>

using namespace gs;

namespace
{
constexpr double fs = 48000.0;
constexpr int block = 256;
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what);
    if (! ok) ++failures;
}

// Karplus-Strong chords, roughly like strummed nylon strings.
std::vector<float> makeGuitar (double seconds, unsigned seed = 1)
{
    std::vector<float> out ((size_t) (fs * seconds), 0.0f);
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
    const double chords[3][6] = { { 82.4, 110.0, 146.8, 196.0, 246.9, 329.6 },
                                  { 110.0, 164.8, 220.0, 261.6, 329.6, 440.0 },
                                  { 98.0, 123.5, 146.8, 196.0, 293.7, 392.0 } };
    int c = 0;
    for (double t = 0.0; t < seconds - 1.0; t += 0.5, c = (c + 1) % 3)
        for (int s = 0; s < 6; ++s)
        {
            const int period = (int) (fs / chords[c][s]);
            std::vector<float> line ((size_t) period);
            for (auto& v : line) v = noise (rng);
            const size_t start = (size_t) ((t + s * 0.012) * fs);
            for (size_t i = 0; i < (size_t) fs && start + i < out.size(); ++i)
            {
                const size_t k = i % (size_t) period, k1 = (k + 1) % (size_t) period;
                line[k] = 0.4985f * (line[k] + line[k1]);
                out[start + i] += 0.05f * line[k];
            }
        }
    return out;
}

double rmsDb (const std::vector<float>& x)
{
    double sum = 0.0;
    for (auto v : x) sum += (double) v * v;
    return 10.0 * std::log10 (sum / (double) x.size() + 1.0e-20);
}

void scaleToRms (std::vector<float>& x, double targetDb)
{
    const float g = (float) std::pow (10.0, (targetDb - rmsDb (x)) / 20.0);
    for (auto& v : x) v *= g;
}

std::vector<float> filtered (const std::vector<float>& x, Biquad f)
{
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = f.process (x[i]);
    return y;
}

struct Render { std::vector<float> l, r; float grMax = 0.0f; bool finite = true; };

Render render (Engine& e, const std::vector<float>& a, const std::vector<float>* b, const Settings& s)
{
    Render out;
    out.l.resize (a.size());
    out.r.resize (a.size());
    for (size_t pos = 0; pos < a.size(); pos += block)
    {
        const int n = (int) std::min<size_t> (block, a.size() - pos);
        e.process (a.data() + pos, b ? b->data() + pos : nullptr, n, out.l.data() + pos, out.r.data() + pos, s);
        out.grMax = std::max (out.grMax, e.takeGainReduction());
    }
    for (size_t i = 0; i < a.size(); ++i)
        out.finite &= std::isfinite (out.l[i]) && std::isfinite (out.r[i]) && std::abs (out.l[i]) < 1.0f && std::abs (out.r[i]) < 1.0f;
    return out;
}

double peakDb (const Render& r)
{
    float p = 0.0f;
    for (size_t i = 0; i < r.l.size(); ++i) p = std::max (p, std::max (std::abs (r.l[i]), std::abs (r.r[i])));
    return 20.0 * std::log10 (p + 1.0e-20);
}

LearnResult runLearn (Engine& e, const std::vector<float>& a, const std::vector<float>* b, Settings s)
{
    e.startLearn();
    std::vector<float> l (block), r (block);
    for (int pass = 0; pass < 4 && ! e.learnFinished(); ++pass)
        for (size_t pos = 0; pos + block <= a.size() && ! e.learnFinished(); pos += block)
            e.process (a.data() + pos, b ? b->data() + pos : nullptr, block, l.data(), r.data(), s);
    const auto result = analyseLearn (e.getLearnCapture(), (int) s.source, fs);
    e.acknowledgeLearn();
    return result;
}

void writeWav (const juce::File& f, const std::vector<float>& x)
{
    f.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (f);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), fs, 1, 24, {}, 0));
    stream.release();
    const float* ch[] = { x.data() };
    w->writeFromFloatArrays (ch, 1, (int) x.size());
}

double magnitudeDbAt (const juce::AudioBuffer<float>& ir, double irRate, double freq)
{
    const size_t n = 16384;
    std::vector<std::complex<double>> spec (n);
    for (int i = 0; i < ir.getNumSamples() && (size_t) i < n; ++i) spec[(size_t) i] = ir.getSample (0, i);
    fft (spec, false);
    // Average a few bins around the frequency.
    const size_t k = (size_t) std::round (freq * (double) n / irRate);
    double sum = 0.0;
    for (size_t j = k - 2; j <= k + 2; ++j) sum += std::abs (spec[j]);
    return 20.0 * std::log10 (sum / 5.0);
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    auto guitar = makeGuitar (8.0);
    scaleToRms (guitar, -18.0);
    std::printf ("Input: synthetic nylon chords, %.1f dBFS RMS\n\n", rmsDb (guitar));

    // --- 1. All modes and extreme settings -------------------------------
    std::printf ("1. Modes and extreme settings\n");
    {
        Biquad micColour;   // a mic sees the body: more lows, fewer highs, arrives later
        micColour.setLowShelf (fs, 200.0, 4.0);
        auto mic = filtered (guitar, micColour);
        mic.insert (mic.begin(), 40, 0.0f);
        mic.resize (guitar.size());
        for (auto& v : mic) v = -v;   // flipped polarity

        struct Case { const char* name; Settings s; bool stereo; };
        std::vector<Case> cases;
        Settings base;
        cases.push_back ({ "DI / Fingers", base, false });
        { auto s = base; s.pick = true; cases.push_back ({ "DI / Pick", s, false }); }
        { auto s = base; s.source = Source::mic; cases.push_back ({ "Mic", s, false }); }
        { auto s = base; s.source = Source::diAndMic; s.alignMs = 40.0f / 48.0f; s.invertMic = true; cases.push_back ({ "DI + Mic", s, true }); }
        { auto s = base; s.bypass = true; cases.push_back ({ "Bypass", s, false }); }
        { auto s = base; s.body = s.warmth = s.sparkle = s.punch = s.clean = s.space = s.echo = s.noise = 1.0f;
          s.reverbType = 2; s.hum = 1; s.eqLow = s.eqMid = s.eqHigh = 6.0f; s.learnedEq = { 6, 6, 6, 6 };
          s.pick = true; s.inputDb = 12.0f; s.outputDb = 12.0f; cases.push_back ({ "All maximum", s, false }); }
        { auto s = base; s.body = s.warmth = s.sparkle = s.punch = s.clean = s.space = s.echo = s.noise = 0.0f;
          s.eqLow = s.eqMid = s.eqHigh = -6.0f; s.learnedEq = { -6, -6, -6, -6 };
          s.inputDb = -24.0f; s.outputDb = -24.0f; cases.push_back ({ "All minimum", s, false }); }

        for (const auto& c : cases)
        {
            Engine e;
            e.prepare (fs, block);
            const auto r = render (e, c.stereo ? mic : guitar, c.stereo ? &guitar : nullptr, c.s);
            std::printf ("  %-12s L %6.1f / R %6.1f dBFS RMS, peak %6.1f, max GR %4.1f dB\n",
                         c.name, rmsDb (r.l), rmsDb (r.r), peakDb (r), r.grMax);
            check (r.finite, "  finite and below 0 dBFS");
        }
    }

    // --- 2. Bypass is level matched --------------------------------------
    std::printf ("\n2. Level-matched bypass\n");
    {
        Engine e1, e2;
        e1.prepare (fs, block);
        e2.prepare (fs, block);
        Settings on, off;
        on.bypass = false;
        off.bypass = true;
        const auto a = render (e1, guitar, nullptr, on);
        const auto b = render (e2, guitar, nullptr, off);
        const double diff = std::abs (rmsDb (a.l) - rmsDb (b.l));
        std::printf ("  processed %.1f dB vs bypassed %.1f dB\n", rmsDb (a.l), rmsDb (b.l));
        check (diff < 1.5, "loudness within 1.5 dB");
    }

    // --- 3. Reverb decay ---------------------------------------------------
    std::printf ("\n3. Reverb decay (impulse, Space 100%%)\n");
    for (int type = 0; type < 3; ++type)
    {
        Engine e;
        e.prepare (fs, block);
        Settings s;
        s.space = 1.0f;
        s.reverbType = type;
        s.clean = 0.0f;
        std::vector<float> x ((size_t) (fs * 5.0), 0.0f);
        x[(size_t) (fs * 0.1)] = 0.5f;
        const auto r = render (e, x, nullptr, s);
        auto energyDb = [&] (double t0, double t1)
        {
            double sum = 0.0;
            for (size_t i = (size_t) (t0 * fs); i < (size_t) (t1 * fs); ++i) sum += (double) r.l[i] * r.l[i];
            return 10.0 * std::log10 (sum + 1.0e-30);
        };
        const double early = energyDb (0.15, 0.35), late = energyDb (1.0, 1.2);
        const char* names[] = { "Room", "Plate", "Hall" };
        std::printf ("  %-5s early %6.1f dB, after 1 s %6.1f dB (drop %.1f dB)\n", names[type], early, late, early - late);
        check (r.finite && early - late > 10.0, "  decays and stays stable");
    }

    // --- 4. Learn ------------------------------------------------------------
    std::printf ("\n4. Learn\n");
    {
        // Quiet recording with a strong 196 Hz body resonance.
        Biquad res;
        res.setPeak (fs, 196.0, 8.0, 12.0);
        auto quiet = filtered (guitar, res);
        scaleToRms (quiet, -30.0);

        Engine e;
        e.prepare (fs, block);
        Settings s;
        const auto r = runLearn (e, quiet, nullptr, s);
        std::printf ("  %s\n", r.summary.toRawUTF8());
        check (r.valid, "result valid");
        check (std::abs (r.inputDb - 12.0f) < 1.5f, "input gain about +12 dB for a -30 dBFS recording");
        bool found = false;
        for (const auto& x : r.resonances)
            found |= x.freq > 170.0f && x.freq < 225.0f;
        check (found, "resonance near 196 Hz found");

        // DI + Mic alignment.
        auto mic = filtered (guitar, res);
        mic.insert (mic.begin(), 40, 0.0f);
        mic.resize (guitar.size());
        for (auto& v : mic) v = -v;
        Engine e2;
        e2.prepare (fs, block);
        Settings s2;
        s2.source = Source::diAndMic;
        const auto r2 = runLearn (e2, mic, &guitar, s2);
        std::printf ("  %s\n", r2.summary.toRawUTF8());
        check (r2.hasAlignment && std::abs (r2.alignMs - 40.0f / 48.0f) < 0.05f, "mic delay of 0.83 ms found");
        check (r2.invertMic, "flipped mic polarity found");
    }

    // --- 5. Body IR builder -----------------------------------------------
    std::printf ("\n5. Body IR builder\n");
    {
        // "Mic" = DI through a known filter (+6 dB at 200 Hz, -6 dB at 2.5 kHz),
        // started 1.3 s later, as if recorded separately on a phone.
        auto di = makeGuitar (30.0, 7);
        scaleToRms (di, -20.0);
        Biquad f1, f2;
        f1.setPeak (fs, 200.0, 1.0, 6.0);
        f2.setPeak (fs, 2500.0, 1.0, -6.0);
        auto mic = filtered (filtered (di, f1), f2);
        mic.insert (mic.begin(), (size_t) (1.3 * fs), 0.0f);
        std::mt19937 rng (3);
        std::normal_distribution<float> hiss (0.0f, 0.0005f);
        for (auto& v : mic) v += hiss (rng);

        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("GuitarSlayerTest");
        dir.createDirectory();
        writeWav (dir.getChildFile ("di.wav"), di);
        writeWav (dir.getChildFile ("mic.wav"), mic);

        const auto t0 = std::chrono::steady_clock::now();
        const auto result = buildBodyIr (dir.getChildFile ("di.wav"), dir.getChildFile ("mic.wav"), dir.getChildFile ("body.wav"));
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  %s (%.1f s)\n", result.message.toRawUTF8(), secs);
        check (result.ok, "IR created");

        juce::AudioBuffer<float> ir;
        double irRate = 0.0;
        juce::String error;
        check (loadIrFile (dir.getChildFile ("body.wav"), ir, irRate, error), "IR loads");
        if (ir.getNumSamples() > 0)
        {
            const double m200 = magnitudeDbAt (ir, irRate, 200.0), m1k = magnitudeDbAt (ir, irRate, 1000.0),
                         m2k5 = magnitudeDbAt (ir, irRate, 2500.0);
            std::printf ("  IR response: 200 Hz %+.1f dB, 1 kHz %+.1f dB, 2.5 kHz %+.1f dB\n", m200, m1k, m2k5);
            check (std::abs ((m200 - m1k) - 6.0) < 1.5, "+6 dB at 200 Hz recovered (relative to 1 kHz)");
            check (std::abs ((m2k5 - m1k) + 6.0) < 1.5, "-6 dB at 2.5 kHz recovered (relative to 1 kHz)");

            // Run the engine with the IR to make sure the convolution path works.
            Engine e;
            e.prepare (fs, block);
            e.loadBodyIr (std::move (ir), irRate);
            std::this_thread::sleep_for (std::chrono::milliseconds (300));
            Settings s;
            s.useIr = true;
            s.body = 1.0f;
            const auto r = render (e, guitar, nullptr, s);
            std::printf ("  engine with IR: %.1f dBFS RMS\n", rmsDb (r.l));
            check (r.finite && rmsDb (r.l) > -40.0, "IR path produces sound");
        }
        dir.deleteRecursively();
    }

    // --- 6. CPU ----------------------------------------------------------------
    std::printf ("\n6. CPU (everything on, 60 s of audio)\n");
    {
        Engine e;
        e.prepare (fs, block);
        Settings s;
        s.space = 0.5f; s.echo = 0.4f; s.noise = 0.3f; s.tame = 0.8f; s.hum = 1;
        s.resonances[0] = { 196.0f, -10.0f, 8.0f };
        s.resonances[1] = { 520.0f, -15.0f, 5.0f };
        s.resonances[2] = { 1100.0f, -20.0f, 4.0f };
        std::vector<float> minute;
        while (minute.size() < (size_t) (fs * 60.0)) minute.insert (minute.end(), guitar.begin(), guitar.end());
        const auto t0 = std::chrono::steady_clock::now();
        const auto r = render (e, minute, nullptr, s);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  %.2f s for 60 s of audio = %.1f%% of one core\n", secs, secs / 60.0 * 100.0);
        check (r.finite && secs < 6.0, "under 10% of one core");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
