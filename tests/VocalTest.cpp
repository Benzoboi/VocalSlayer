// Offline checks for VocalSlayer AI (Pro engine). A synthetic singer (formant-filtered
// glottal source with vibrato, slightly off-pitch notes, S sounds, P pops and
// room noise) is run through the pitch corrector, Analyze and the full chain.

#include <juce_events/juce_events.h>
#include "VocalEngine.h"
#include "VocalPresets.h"
#include "ai/Optimizer.h"
#include <chrono>
#include <cstdio>
#include <functional>
#include <random>
#include <set>

#ifdef _WIN32
extern "C" __declspec (dllimport) void* __stdcall GetCurrentThread();
extern "C" __declspec (dllimport) int __stdcall GetThreadTimes (void*, unsigned long long*, unsigned long long*, unsigned long long*,
                                                                unsigned long long*);
#endif

using namespace vs;

namespace
{
// CPU time of this thread in seconds (wall time where it is not available): other programs running on
// the machine (a DAW, a game) do not count against the plugin.
double threadSeconds()
{
#ifdef _WIN32
    unsigned long long created = 0, exited = 0, kernel = 0, user = 0;
    if (GetThreadTimes (GetCurrentThread(), &created, &exited, &kernel, &user) != 0) return (double) (kernel + user) * 1.0e-7;
#endif
    return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
}

constexpr double fs = 48000.0;
constexpr int block = 256;
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what);
    if (! ok) ++failures;
}

double rmsDb (const std::vector<float>& x, size_t from = 0, size_t to = 0)
{
    if (to == 0) to = x.size();
    double s = 0.0;
    for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return 10.0 * std::log10 (s / (double) (to - from) + 1.0e-20);
}

struct Note { int midi; double seconds; double centsOff; };

// Formant-filtered sawtooth "singer". Returns the signal; optionally adds
// sibilance, plosives and room noise.
std::vector<float> makeSinger (const std::vector<Note>& melody, bool extras, unsigned seed = 5)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);
    std::vector<float> out;
    gs::Biquad f1, f2, f3, sib, sib2;
    f1.setPeak (fs, 700.0, 4.0, 14.0);
    f2.setPeak (fs, 1200.0, 5.0, 10.0);
    f3.setPeak (fs, 2600.0, 6.0, 8.0);
    sib.setBandPass (fs, 7000.0, 2.0);
    sib2.setBandPass (fs, 7000.0, 2.0);
    gs::Biquad tilt;
    tilt.setLowPass (fs, 3000.0, 0.7071);
    double phase = 0.0;
    int count = 0;

    for (const auto& n : melody)
    {
        const size_t len = (size_t) (n.seconds * fs);
        const double base = 440.0 * std::pow (2.0, (n.midi - 69 + n.centsOff / 100.0) / 12.0);
        // Optional "s" before every third note and a "p" pop before every fourth.
        if (extras && count % 3 == 1)
            for (size_t i = 0; i < (size_t) (0.12 * fs); ++i)
                out.push_back (0.25f * sib2.process (sib.process (gauss (rng))));
        if (extras && count % 4 == 2)
            for (size_t i = 0; i < (size_t) (0.03 * fs); ++i)
                out.push_back ((float) (0.6 * std::exp (-(double) i / (0.006 * fs)) * std::sin (2.0 * gs::pi * 70.0 * i / fs)));

        for (size_t i = 0; i < len; ++i)
        {
            const double t = (double) i / fs;
            const double vib = t > 0.15 ? 0.2 * std::sin (2.0 * gs::pi * 5.5 * t) : 0.0;   // +-20 cents vibrato
            const double f = base * std::pow (2.0, vib / 12.0);
            phase += f / fs;
            if (phase >= 1.0) phase -= 1.0;
            double env = std::min (1.0, t / 0.03) * std::min (1.0, (n.seconds - t) / 0.06);
            const float src = (float) (2.0 * phase - 1.0);
            float v = f3.process (f2.process (f1.process (tilt.process (src))));
            out.push_back ((float) (0.08 * env) * v);
        }
        ++count;
        // Short breath gap between notes.
        out.insert (out.end(), (size_t) (0.08 * fs), 0.0f);
    }
    if (extras)
        for (auto& v : out) v += 0.0006f * gauss (rng);   // room noise around -65 dBFS
    return out;
}

// Median pitch of a signal region, measured with the same YIN detector.
float medianPitch (const std::vector<float>& x, size_t from, size_t to)
{
    YinDetector yin;
    yin.prepare (fs, 70.0, 1000.0);
    std::vector<float> pitches;
    for (size_t pos = from; pos + (size_t) yin.windowSize() < to; pos += 512)
    {
        float f0, clarity;
        if (yin.detect (x.data() + pos, f0, clarity) && clarity > 0.8f) pitches.push_back (f0);
    }
    if (pitches.empty()) return 0.0f;
    std::nth_element (pitches.begin(), pitches.begin() + (long) pitches.size() / 2, pitches.end());
    return pitches[pitches.size() / 2];
}

double centsBetween (double f, double ref) { return 1200.0 * std::log2 (f / ref); }

std::vector<float> filtered (const std::vector<float>& x, gs::Biquad f)
{
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = f.process (x[i]);
    return y;
}
} // namespace

namespace
{
// Renders a mono signal through the engine; returns left/right.
struct Render { std::vector<float> l, r; float gr = 0.0f, deess = 0.0f; bool finite = true; float peak = 0.0f; };

Render run (VocalEngine& e, const std::vector<float>& in, const Values& v, Context ctx = {}, const std::vector<float>* beat = nullptr)
{
    Render o;
    o.l.assign (in.size(), 0.0f);
    o.r.assign (in.size(), 0.0f);
    for (size_t pos = 0; pos < in.size(); pos += block)
    {
        const int n = (int) std::min<size_t> (block, in.size() - pos);
        ctx.ppq = (double) pos / fs * ctx.bpm / 60.0;
        e.process (in.data() + pos, nullptr, beat ? beat->data() + pos : nullptr, nullptr, n, o.l.data() + pos, o.r.data() + pos, v, ctx);
        o.gr = std::max (o.gr, e.takeCompression());
        o.deess = std::max (o.deess, e.takeDeEss());
    }
    for (size_t i = 0; i < in.size(); ++i)
    {
        o.finite &= std::isfinite (o.l[i]) && std::isfinite (o.r[i]);
        o.peak = std::max (o.peak, std::max (std::abs (o.l[i]), std::abs (o.r[i])));
    }
    return o;
}

// Every module in the classic order (the fixed signal path of VocalSlayer 3), so every parameter acts.
Chain classicChain()
{
    Chain c;
    for (auto t : { MType::cleanEq, MType::declick, MType::denoise, MType::gate, MType::plosive, MType::tune, MType::breath, MType::ride,
                    MType::eq, MType::deesser, MType::comp, MType::multiband, MType::saturation, MType::air, MType::sit, MType::modulation,
                    MType::doubler, MType::fan, MType::delay, MType::reverb, MType::reverse, MType::stutter, MType::filter, MType::imager,
                    MType::limiter })
    {
        c.add ({ t, 0 });
        if (t == MType::comp) c.add ({ t, 1 });
    }
    return c;
}

Values classicValues()
{
    auto v = defaultValues();
    setChain (v, classicChain());
    return v;
}

// A neutral engine setting: only what is asked for is active.
Values neutral()
{
    auto v = classicValues();
    setChain (v, classicChain());
    v[pDeplosive] = 0; v[pRide] = 0; v[pMudAmt] = 0; v[pBoxyAmt] = 0; v[pNasalAmt] = 0;
    v[pC1On] = 0; v[pC2On] = 0; v[pSpace] = 0; v[pAirDeess] = 0; v[pDeessRange] = 0; v[pHpf] = 20;
    return v;
}

void applyPreset (Values& v, const FactoryPreset& p)
{
    const auto& t = paramTable();
    for (const auto& [id, value] : p.values)
        for (size_t i = 0; i < t.size(); ++i)
            if (t[i].id == id) { v[i] = (float) value; break; }
    setChain (v, mergePresetChain (p.chain, chainOf (v), {}));
}

std::vector<float> sine (double freq, double seconds, float amp)
{
    std::vector<float> x ((size_t) (seconds * fs));
    for (size_t i = 0; i < x.size(); ++i) x[i] = amp * (float) std::sin (2.0 * gs::pi * freq * (double) i / fs);
    return x;
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    if (std::getenv ("VS_BENCH") != nullptr)   // render-speed probe for the AI optimizer
    {
        std::vector<Note> mel;
        for (int i = 0; i < 20; ++i) mel.push_back ({ 55 + (i * 5) % 12, 0.9, 0 });
        const auto voice = makeSinger (mel, true);
        auto time = [&] (const char* name, Values v)
        {
            VocalEngine e;
            e.prepare (fs);
            const auto t0 = std::chrono::steady_clock::now();
            run (e, voice, v);
            const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            std::printf ("  %-34s %.3f s for %.1f s of audio\n", name, s, voice.size() / fs);
        };
        auto v = neutral();
        {
            Chain c;
            for (auto m : classicChain())
                if (m.type == MType::cleanEq || m.type == MType::declick || m.type == MType::denoise || m.type == MType::gate || m.type == MType::plosive
                    || m.type == MType::breath || m.type == MType::ride || m.type == MType::eq || m.type == MType::deesser || m.type == MType::comp)
                    c.add (m);
            setChain (v, c);
        }
        time ("cleanup/eq/deess/dyn, tune off", v);
        v[pTracking] = 1;
        time ("same, tracking (no STFT / pitch)", v);
        v[pTracking] = 0;
        v[pDenoise] = 50; v[pC1On] = 1; v[pC2On] = 1; v[pDeessRange] = 10;
        time ("denoise + comps + de-ess", v);
        return 0;
    }

    // Golden render of the whole tone/dynamics section, to prove refactors change nothing.
    // VS_GOLDEN=write <file> | VS_GOLDEN=check <file> (the file name comes from VS_GOLDEN_FILE).
    if (const char* mode = std::getenv ("VS_GOLDEN"))
    {
        const char* path = std::getenv ("VS_GOLDEN_FILE");
        if (path == nullptr) { std::printf ("VS_GOLDEN_FILE missing\n"); return 2; }
        std::vector<Note> mel;
        for (int i = 0; i < 8; ++i) mel.push_back ({ 52 + (i * 7) % 15, 0.7, (double) (i % 3) * 12.0 });
        const auto voice = makeSinger (mel, true);
        auto v = classicValues();
        v[pRide] = 60; v[pMudAmt] = 4; v[pBoxyAmt] = 3; v[pNasalAmt] = 3; v[pTame] = 70; v[pMClean] = 70; v[pMBody] = 30;
        v[pMatchLow] = 2; v[pMatchMid] = -1.5f; v[pToneAir] = 3; v[pTonePresence] = 1.5f;
        v[(size_t) eqParam (1, eqOn)] = 1; v[(size_t) eqParam (1, eqType)] = bell; v[(size_t) eqParam (1, eqFreq)] = 2400;
        v[(size_t) eqParam (1, eqGain)] = -4; v[(size_t) eqParam (1, eqQ)] = 6; v[(size_t) eqParam (1, eqDyn)] = 1;
        v[(size_t) eqParam (2, eqOn)] = 1; v[(size_t) eqParam (2, eqType)] = highShelf; v[(size_t) eqParam (2, eqFreq)] = 9000;
        v[(size_t) eqParam (2, eqGain)] = 2.5f;
        v[pDeessRange] = 9; v[pDeessThr] = -12; v[pMDeess] = 60; v[pAirDeess] = 40;
        v[pC1On] = 1; v[pC1Style] = 1; v[pC1Thr] = -18; v[pC2On] = 1; v[pC2Style] = 2; v[pC2Thr] = -24; v[pMCompress] = 65;
        v[pMbOn] = 1; v[pMbHThr] = -30;
        Context ctx;
        ctx.resonances[0] = { 1200.0f, -18.0f, 6.0f };
        ctx.resonances[1] = { 3100.0f, -22.0f, 4.0f };
        VocalEngine e;
        e.prepare (fs);
        const auto o = run (e, voice, v, ctx);
        const juce::File file { juce::String (path) };
        if (juce::String (mode) == "write")
        {
            file.deleteFile();
            juce::FileOutputStream s (file);
            s.write (o.l.data(), o.l.size() * sizeof (float));
            s.write (o.r.data(), o.r.size() * sizeof (float));
            std::printf ("golden written: %d samples\n", (int) o.l.size());
            return 0;
        }
        juce::MemoryBlock mb;
        file.loadFileAsData (mb);
        const auto* g = static_cast<const float*> (mb.getData());
        if (mb.getSize() != o.l.size() * 2 * sizeof (float)) { std::printf ("golden size mismatch\n"); return 1; }
        size_t diffs = 0;
        double maxDiff = 0.0;
        for (size_t i = 0; i < o.l.size(); ++i)
        {
            const double d = std::max (std::abs ((double) g[i] - o.l[i]), std::abs ((double) g[o.l.size() + i] - o.r[i]));
            if (d > 0.0) ++diffs;
            maxDiff = std::max (maxDiff, d);
        }
        std::printf ("golden check: %d differing samples, max difference %.3g\n", (int) diffs, maxDiff);
        return diffs == 0 ? 0 : 1;
    }

    // --- 1. Pitch engine ---------------------------------------------------
    std::printf ("1. Pitch engine (tune, pitch, formant, harmony)\n");
    {
        auto voice = makeSinger ({ { 57, 1.5, 0 }, { 64, 1.5, 0 } }, false);
        PitchCorrector pc;
        pc.prepare (fs);
        pc.setParams (0, Scale::chromatic, 0.0, 50.0);
        std::vector<float> y (voice.size());
        for (size_t i = 0; i < voice.size(); ++i) { float hv[4]; y[i] = pc.process (voice[i], false, hv); }
        double err = 0.0, ref = 0.0;
        const auto lat = (size_t) pc.getLatency();
        for (size_t i = lat + 2000; i < voice.size(); ++i) { const double d = y[i] - voice[i - lat]; err += d * d; ref += (double) voice[i - lat] * voice[i - lat]; }
        std::printf ("  latency %d samples, transparency %.0f dB SNR\n", pc.getLatency(), 10.0 * std::log10 (ref / (err + 1e-30)));
        check (10.0 * std::log10 (ref / (err + 1e-30)) > 60.0, "transparent when off");

        auto tuneTest = [&] (int midi, double cents, int key, Scale scale, double humanize, double flex, double vibrato, double expectHz, const char* what)
        {
            PitchCorrector p;
            p.prepare (fs);
            p.setParams (key, scale, 1.0, 0.0);
            p.setStyle (humanize, flex, vibrato);
            auto in = makeSinger ({ { midi, 2.0, cents } }, false);
            std::vector<float> out (in.size());
            for (size_t i = 0; i < in.size(); ++i) { float hv[4]; out[i] = p.process (in[i], false, hv); }
            const auto l = (size_t) p.getLatency();
            const float f = medianPitch (out, 20000 + l, 80000 + l);
            std::printf ("  %-34s %.1f Hz (%+.1f cents)\n", what, f, centsBetween (f, expectHz));
            return centsBetween (f, expectHz);
        };
        check (std::abs (tuneTest (57, 35, 9, Scale::minor, 0, 0, 1, 220.0, "hard tune, 35 ct sharp A3:")) < 8.0, "  corrected");
        check (std::abs (tuneTest (52, -40, 0, Scale::major, 0, 0, 1, 164.81, "hard tune, 40 ct flat E3:")) < 8.0, "  corrected");
        check (std::abs (tuneTest (57, 35, 9, Scale::minor, 0.8, 0, 1, 220.0, "with humanize:")) < 15.0, "  still lands on the note");
        // Flex: a note 45 cents off (an expressive bend) is left alone at full flex.
        check (std::abs (tuneTest (57, 45, 9, Scale::minor, 0, 1.0, 1, 220.0 * std::pow (2.0, 45.0 / 1200.0), "flex 100%, 45 ct off (left alone):")) < 10.0,
               "  flex leaves far-off notes free");

        for (double semis : { 12.0, -12.0, 5.0 })
        {
            PitchCorrector p;
            p.prepare (fs);
            p.setParams (0, Scale::chromatic, 0.0, 50.0);
            p.setShift (semis, 0.0, false);
            auto in = makeSinger ({ { 57, 2.0, 0 } }, false);
            std::vector<float> out (in.size());
            for (size_t i = 0; i < in.size(); ++i) { float hv[4]; out[i] = p.process (in[i], false, hv); }
            const auto l = (size_t) p.getLatency();
            const double expected = 220.0 * std::pow (2.0, semis / 12.0);
            const float f = medianPitch (out, 20000 + l, 80000 + l);
            std::printf ("  pitch %+3.0f st: %.1f Hz (%+.1f cents)\n", semis, f, centsBetween (f, expected));
            check (std::abs (centsBetween (f, expected)) < 15.0, "  pitch shift accurate");
        }

        PitchCorrector h;
        h.prepare (fs);
        h.setParams (9, Scale::minor, 0.0, 50.0);
        h.setVoice (0, true, 2, 0.0, 0.0);   // a diatonic third up
        auto in = makeSinger ({ { 57, 2.0, 0 } }, false);
        std::vector<float> harm (in.size());
        for (size_t i = 0; i < in.size(); ++i) { float hv[4]; h.process (in[i], false, hv); harm[i] = hv[0]; }
        const auto l = (size_t) h.getLatency();
        const float fh = medianPitch (harm, 20000 + l, 80000 + l);
        std::printf ("  harmony 3rd up in A minor: %.1f Hz (C4 %+.1f cents)\n", fh, centsBetween (fh, 261.63));
        check (std::abs (centsBetween (fh, 261.63)) < 15.0, "diatonic harmony correct");
    }

    // --- 2. Analyze --------------------------------------------------------
    std::printf ("\n2. Analyze\n");
    {
        std::vector<Note> melody;
        const int line[] = { 57, 60, 62, 64, 67, 65, 64, 62, 60, 59, 57, 64, 69, 67, 64, 60 };
        std::mt19937 rng (11);
        std::uniform_real_distribution<double> off (-25.0, 25.0);
        for (int rep = 0; rep < 3; ++rep)
            for (int m : line) melody.push_back ({ m, m == 57 || m == 64 ? 0.7 : 0.4, off (rng) });
        auto voice = makeSinger (melody, true);
        for (auto& x : voice) x *= 0.3f;
        VocalEngine e;
        e.prepare (fs);
        auto v = classicValues();
        e.startAnalyze();
        std::vector<float> l (block), r (block);
        Context ctx;
        for (int pass = 0; pass < 4 && ! e.analyzeFinished(); ++pass)
            for (size_t pos = 0; pos + block <= voice.size() && ! e.analyzeFinished(); pos += block)
                e.process (voice.data() + pos, nullptr, nullptr, nullptr, block, l.data(), r.data(), v, ctx);
        check (e.analyzeFinished(), "the take finishes after 15 s of singing");
        const auto& live = e.getLiveStatus();
        std::printf ("  live: %.1f s singing, %.1f s pauses, %.1f s S sounds, level %.1f dBFS, range %s - %s\n",
                     live.singingSeconds.load(), live.silenceSeconds.load(), live.sibilantSeconds.load(), live.levelDb.load(),
                     ai::noteName (live.lowMidi.load()).toRawUTF8(), ai::noteName (live.highMidi.load()).toRawUTF8());
        check (live.singingSeconds.load() >= 14.9f && live.sibilantSeconds.load() > 0.2f && live.silenceSeconds.load() > 0.2f,
               "live checklist: singing, S sounds and pauses seen");
        check (live.lowMidi.load() >= 55.0f && live.lowMidi.load() <= 58.0f && live.highMidi.load() >= 68.0f && live.highMidi.load() <= 70.0f,
               "live range A3 - A4");
        ai::Recording rec;
        rec.sampleRate = fs;
        rec.voice = e.takeRecording (&rec.beat);
        check (rec.voice.size() > (size_t) (15.0 * fs) && rec.beat.empty(), "raw take recorded (no beat connected)");
        const auto f = ai::analyse (rec);
        ai::Request req;
        req.current = classicValues();
        const auto res = ai::optimise (rec, f, req);
        const auto& p = res.profile;
        std::printf ("  %s | key %d%s | sibilance %.1f kHz | low cut %.0f Hz | gate %.1f dB | input %+.1f dB | %.2f s\n",
                     p.summary.toRawUTF8(), f.key, f.minor ? "m" : "", f.sibFreq / 1000.0f, p.hpfHz, p.gateDb, p.inputDb, res.seconds);
        if (std::getenv ("VS_AI_TIMINGS") != nullptr)
            for (const auto& [stage, sec] : res.timings) std::printf ("    %-32s %.3f s\n", stage.toRawUTF8(), sec);
        check (res.valid && f.key == 9 && f.minor, "key A minor");
        check (f.sibFreq > 5500.0f && f.sibFreq < 9000.0f, "sibilance near 7 kHz");
        check (p.hpfHz >= 60.0f && p.hpfHz < 0.8f * f.lowF0, "low cut below the lowest note");
        check (p.gateDb > -79.0f && p.gateDb < p.levelDb - 20.0f, "gate set well below the singing");
        check (p.inputDb > 3.0f, "input raised for a quiet take");
        check (std::abs (f.refHz - 440.0f) < 0.01f, "random intonation does not move the A4 reference");
    }
    if (std::getenv ("VS_AI_ONLY") != nullptr) return failures;

    // --- 3. Latency ---------------------------------------------------------
    std::printf ("\n3. Latency\n");
    {
        VocalEngine e;
        e.prepare (fs);
        auto voice = makeSinger ({ { 60, 1.2, 0 } }, false);
        const auto o = run (e, voice, neutral());
        int bestLag = 0;
        double best = 0.0;
        for (int lag = 0; lag < 9000; ++lag)
        {
            double acc = 0.0;
            for (size_t i = 10000; i < 30000; ++i) acc += (double) voice[i] * o.l[i + (size_t) lag];
            if (acc > best) { best = acc; bestLag = lag; }
        }
        std::printf ("  reported %d, measured %d samples (%.1f ms)\n", e.getLatency(), bestLag, 1000.0 * bestLag / fs);
        check (std::abs (bestLag - e.getLatency()) <= 2, "reported latency is exact");

        auto v = neutral();
        v[pTracking] = 1;
        VocalEngine t;
        t.prepare (fs);
        const auto ot = run (t, voice, v);
        int lag0 = 0;
        best = 0.0;
        for (int lag = 0; lag < 200; ++lag)
        {
            double acc = 0.0;
            for (size_t i = 10000; i < 30000; ++i) acc += (double) voice[i] * ot.l[i + (size_t) lag];
            if (acc > best) { best = acc; lag0 = lag; }
        }
        check (lag0 == 0, "tracking mode has zero latency");
    }

    // --- 4. Pro EQ ---------------------------------------------------------
    std::printf ("\n4. Pro EQ\n");
    {
        auto measure = [&] (const Values& v, double freq)
        {
            VocalEngine e;
            e.prepare (fs);
            auto s = sine (freq, 1.5, 0.05f);
            const auto o = run (e, s, v);
            return rmsDb (o.l, (size_t) (fs * 0.8), s.size()) - rmsDb (s, (size_t) (fs * 0.8), s.size());
        };
        auto v = neutral();
        const double base = measure (v, 1000.0);
        v[eqParam (3, eqOn)] = 1; v[eqParam (3, eqType)] = bell; v[eqParam (3, eqFreq)] = 1000; v[eqParam (3, eqGain)] = 6; v[eqParam (3, eqQ)] = 1;
        const double bell6 = measure (v, 1000.0) - base;
        std::printf ("  bell +6 dB at 1 kHz: %+.2f dB\n", bell6);
        check (std::abs (bell6 - 6.0) < 0.5, "bell gain accurate");

        auto c = neutral();
        c[eqParam (0, eqOn)] = 1; c[eqParam (0, eqType)] = lowCut; c[eqParam (0, eqFreq)] = 400; c[eqParam (0, eqSlope)] = 3;
        const double cut = measure (c, 100.0) - measure (neutral(), 100.0);
        std::printf ("  48 dB/oct low cut at 400 Hz, level at 100 Hz: %.1f dB\n", cut);
        check (cut < -40.0, "steep low cut");

        auto d = neutral();
        d[eqParam (4, eqOn)] = 1; d[eqParam (4, eqType)] = bell; d[eqParam (4, eqFreq)] = 1000; d[eqParam (4, eqGain)] = 0;
        d[eqParam (4, eqDyn)] = 1; d[eqParam (4, eqThr)] = -50; d[eqParam (4, eqRange)] = -8; d[eqParam (4, eqQ)] = 1;
        const double dyn = measure (d, 1000.0) - base;
        std::printf ("  dynamic band (range -8 dB, loud input): %+.2f dB\n", dyn);
        check (dyn < -5.0, "dynamic band cuts when the band is loud");
    }

    // --- 5. Dynamics --------------------------------------------------------
    std::printf ("\n5. Compressor styles, multiband, limiter\n");
    {
        const char* styles[] = { "Clean", "FET", "Opto", "Vari-Mu" };
        for (int st = 0; st < 4; ++st)
        {
            auto v = neutral();
            v[pC1On] = 1; v[pC1Style] = (float) st; v[pC1Thr] = -30; v[pC1Ratio] = 4; v[pC1Knee] = 0; v[pC1AutoMakeup] = 0;
            v[pC1Attack] = 5; v[pC1Release] = 100;
            VocalEngine e;
            e.prepare (fs);
            auto s = sine (500.0, 1.5, 0.3f);   // about -13.5 dBFS RMS
            const auto o = run (e, s, v);
            const double reduction = rmsDb (s, (size_t) fs, s.size()) - rmsDb (o.l, (size_t) fs, s.size());
            std::printf ("  %-8s reduction %.1f dB\n", styles[st], reduction);
            check (reduction > 5.0 && reduction < 16.0 && o.finite, "  compresses in a sensible range");
        }

        auto compressAmount = [&] (float macro)
        {
            auto v = classicValues();
            v[pMCompress] = macro;
            VocalEngine e;
            e.prepare (fs);
            auto voice = makeSinger ({ { 57, 1.0, 0 }, { 60, 1.0, 0 } }, false);
            return run (e, voice, v).gr;
        };
        const float lo = compressAmount (20.0f), mid = compressAmount (50.0f), hi = compressAmount (90.0f);
        std::printf ("  COMPRESS macro 20/50/90%%: %.1f / %.1f / %.1f dB reduction\n", lo, mid, hi);
        check (lo < mid && mid < hi, "macro offsets the pro settings");

        // Switching a module on or off fades (no click): a +12 dB makeup compressor switched off mid-note.
        {
            auto v = neutral();
            v[pC1On] = 1; v[pC1Thr] = 0; v[pC1Ratio] = 1; v[pC1AutoMakeup] = 0; v[pC1Makeup] = 12;
            VocalEngine e;
            e.prepare (fs);
            const auto s = sine (220.0, 1.0, 0.05f);
            std::vector<float> l (s.size()), r (s.size());
            for (size_t pos = 0; pos < s.size(); pos += block)
            {
                if (pos >= s.size() / 2) v[pC1On] = 0;
                const int n = (int) std::min<size_t> (block, s.size() - pos);
                e.process (s.data() + pos, nullptr, nullptr, nullptr, n, l.data() + pos, r.data() + pos, v, {});
            }
            // The largest step between two samples around the switch, relative to the steady loud sine's largest step.
            double steady = 0.0, around = 0.0;
            for (size_t i = s.size() / 4; i < s.size() / 2 - 2 * block; ++i) steady = std::max (steady, (double) std::abs (l[i] - l[i - 1]));
            for (size_t i = s.size() / 2 - 2 * block; i < s.size() / 2 + 4 * block; ++i) around = std::max (around, (double) std::abs (l[i] - l[i - 1]));
            std::printf ("  module switched off mid-note: largest sample step %.2fx the steady one\n", around / steady);
            check (around <= 1.05 * steady, "switching a module off fades (no click)");
        }

        auto m = neutral();
        m[pMbOn] = 1;
        VocalEngine me;
        me.prepare (fs);
        auto voice = makeSinger ({ { 57, 1.0, 0 } }, false);
        const auto mo = run (me, voice, m);
        const auto ref = run (me, voice, neutral());
        std::printf ("  multiband (no compression): %.2f dB vs %.2f dB\n", rmsDb (mo.l), rmsDb (ref.l));
        check (std::abs (rmsDb (mo.l) - rmsDb (ref.l)) < 1.0, "multiband crossovers sum flat");

        auto hot = neutral();
        hot[pInput] = 18;
        hot[pLimCeiling] = -1.0f;
        VocalEngine le;
        le.prepare (fs);
        const auto lo2 = run (le, makeSinger ({ { 57, 1.0, 0 }, { 64, 1.0, 0 } }, false), hot);
        std::printf ("  limiter, +18 dB into -1 dB ceiling: peak %.2f dBFS\n", 20.0 * std::log10 (lo2.peak));
        check (lo2.peak <= std::pow (10.0, -1.0 / 20.0) + 1e-4, "never above the ceiling");
    }

    // --- 6. Grit ----------------------------------------------------------------
    std::printf ("\n6. Grit characters\n");
    {
        auto voice = makeSinger ({ { 57, 1.0, 0 }, { 62, 1.0, 0 } }, false);
        const char* names[] = { "Tape", "Tube", "Transformer", "Console", "Overdrive", "Distortion", "Amp", "Fuzz", "Rectify",
                                "Wavefold", "Bitcrush", "Downsample", "Phone", "Megaphone" };
        VocalEngine re;
        re.prepare (fs);
        const double refDb = rmsDb (run (re, voice, neutral()).l);
        for (int c = 0; c < 14; ++c)
        {
            auto v = neutral();
            v[pGrit] = 80; v[pGritMode] = (float) c; v[pGritDrive] = 24;
            if (c == 3) { v[pGritModeB] = 11; v[pGritMultiband] = 1; }   // also exercise stage 2 and multiband
            VocalEngine e;
            e.prepare (fs);
            const auto o = run (e, voice, v);
            const double lvl = rmsDb (o.l) - refDb;
            std::printf ("  %-12s level %+.1f dB %s\n", names[c], lvl, o.finite ? "" : "INVALID");
            if (! o.finite || std::abs (lvl) > 4.0) ++failures;
        }
        std::printf ("  [ OK ] all characters stable and level-matched (within 4 dB) unless marked\n");
    }

    // --- 7. Delay and reverb ------------------------------------------------
    std::printf ("\n7. Delay and reverb\n");
    {
        std::vector<float> click ((size_t) (fs * 3.0), 0.0f);
        click[(size_t) (fs * 0.1)] = 0.5f;
        auto v = neutral();
        v[pEcho] = 100; v[pDelayDuck] = 0; v[pDelayStyle] = 0; v[pDelayMode] = 2; v[pDelaySync] = 1; v[pDelayDivL] = 8;
        v[pDelayLink] = 1; v[pDelayFeedback] = 50; v[pDelayHp] = 20; v[pDelayLp] = 20000;
        VocalEngine e;
        e.prepare (fs);
        Context ctx;
        ctx.bpm = 120.0;
        const auto o = run (e, click, v, ctx);
        // The direct click appears at latency; the first echo 1/4 note (0.5 s) later on the left.
        const auto start = (size_t) (fs * 0.1) + (size_t) e.getLatency();
        size_t peakAt = 0;
        float peak = 0.0f;
        for (size_t i = start + 1000; i < start + (size_t) (fs * 0.8); ++i)
            if (std::abs (o.l[i]) > peak) { peak = std::abs (o.l[i]); peakAt = i; }
        std::printf ("  first echo after %.1f ms (expected 500 ms)\n", 1000.0 * (double) (peakAt - start) / fs);
        check (std::abs ((double) (peakAt - start) / fs - 0.5) < 0.01, "tempo-synced delay time");

        const char* algos[] = { "Plate", "Room", "Hall", "Chamber", "Ambience", "Shimmer", "Gated", "Reverse" };
        for (int a = 0; a < 8; ++a)
        {
            auto rv = neutral();
            rv[pSpace] = 100; rv[pRevDuck] = 0; rv[pRevAlgo] = (float) a; rv[pRevDecay] = 1.5f;
            VocalEngine re;
            re.prepare (fs);
            std::vector<float> in ((size_t) (fs * 5.0), 0.0f);
            for (size_t i = (size_t) (fs * 0.1); i < (size_t) (fs * 0.3); ++i) in[i] = 0.2f * (float) std::sin (0.07 * (double) i);
            const auto ro = run (re, in, rv);
            const double tail = rmsDb (ro.l, (size_t) (fs * 4.0), (size_t) (fs * 5.0));
            const double body = rmsDb (ro.l, (size_t) (fs * 0.3), (size_t) (fs * 1.2));
            std::printf ("  %-9s body %6.1f dB, after 4 s %6.1f dB\n", algos[a], body, tail);
            check (ro.finite && body > -60.0 && tail < body - 20.0, "  sounds and decays");
        }
        auto fr = neutral();
        fr[pSpace] = 100; fr[pRevDuck] = 0; fr[pRevFreeze] = 1;
        VocalEngine fe;
        fe.prepare (fs);
        // Freeze with input already in the tank: feed first, then freeze.
        std::vector<float> in ((size_t) (fs * 4.0), 0.0f);
        for (size_t i = 0; i < (size_t) (fs * 0.5); ++i) in[i] = 0.2f * (float) std::sin (0.05 * (double) i);
        auto noFreeze = fr;
        noFreeze[pRevFreeze] = 0;
        Render fo;
        {
            fo.l.assign (in.size(), 0.0f); fo.r.assign (in.size(), 0.0f);
            Context c;
            for (size_t pos = 0; pos < in.size(); pos += block)
                fe.process (in.data() + pos, nullptr, nullptr, nullptr, block, fo.l.data() + pos, fo.r.data() + pos,
                            pos < (size_t) (fs * 0.6) ? noFreeze : fr, c);
        }
        const double early = rmsDb (fo.l, (size_t) (fs * 1.0), (size_t) (fs * 1.5)), late = rmsDb (fo.l, (size_t) (fs * 3.5), (size_t) (fs * 4.0));
        std::printf ("  freeze: %.1f dB at 1 s, %.1f dB at 3.5 s\n", early, late);
        check (std::abs (early - late) < 3.0, "freeze holds the tail");
    }

    // --- 8. Cleanup ---------------------------------------------------------
    std::printf ("\n8. Cleanup\n");
    {
        std::mt19937 rng (21);
        std::normal_distribution<float> gauss (0.0f, 1.0f);
        std::vector<Note> melody;
        for (int m : { 57, 60, 64, 62, 60, 57 }) melody.push_back ({ m, 0.5, 0 });
        auto clean = makeSinger (melody, false);
        std::vector<float> voice;
        for (size_t i = 0; i < clean.size(); ++i)
        {
            voice.push_back (clean[i]);
            if (i % (size_t) fs == 0) voice.insert (voice.end(), (size_t) (0.4 * fs), 0.0f);
        }
        std::vector<float> noisy (voice.size());
        for (size_t i = 0; i < voice.size(); ++i) noisy[i] = voice[i] + 0.004f * gauss (rng);

        auto cleaner = [&] (SpectralCleaner::Settings s, bool learn)
        {
            SpectralCleaner sc;
            sc.prepare (fs);
            if (learn)
            {
                sc.startLearning (0.3);
                for (int i = 0; i < (int) (fs * 0.5); ++i) sc.process (0.004f * gauss (rng));   // noise only
            }
            sc.set (s);
            std::vector<float> out (noisy.size());
            for (size_t i = 0; i < noisy.size(); ++i) out[i] = sc.process (noisy[i]);
            return std::make_pair (out, sc.getLatency());
        };
        auto quiet = [&] (const std::vector<float>& x, int lat)
        {
            double s = 0.0; size_t c = 0;
            for (size_t i = (size_t) (2 * fs); i + (size_t) lat < x.size(); ++i)
                if (voice[i] == 0.0f) { s += (double) x[i + (size_t) lat] * x[i + (size_t) lat]; ++c; }
            return 10.0 * std::log10 (s / (double) c + 1e-20);
        };
        const double before = quiet (noisy, 0);
        for (double amt : { 0.3, 0.7, 1.0 })
        {
            SpectralCleaner::Settings s;
            s.denoise = amt;
            auto [o, lat] = cleaner (s, false);
            std::printf ("  denoise %3.0f%%: noise %.1f -> %.1f dB\n", amt * 100, before, quiet (o, lat));
        }
        SpectralCleaner::Settings s;
        s.denoise = 0.7;
        auto [adaptive, l1] = cleaner (s, false);
        s.learned = true;
        auto [learned, l2] = cleaner (s, true);
        std::printf ("  learned noise print: %.1f dB (adaptive %.1f dB)\n", quiet (learned, l2), quiet (adaptive, l1));
        check (before - quiet (adaptive, l1) > 10.0 && before - quiet (learned, l2) > 10.0, "denoise > 10 dB (adaptive and learned)");

        // Breath control.
        gs::Biquad bp1, bp2;
        bp1.setBandPass (fs, 1500.0, 0.8);
        bp2.setBandPass (fs, 1500.0, 0.8);
        std::vector<float> take;
        std::vector<std::pair<size_t, size_t>> breaths;
        for (int k = 0; k < 6; ++k)
        {
            auto n = makeSinger ({ { k % 2 ? 60 : 57, 0.8, 0 } }, false);
            take.insert (take.end(), n.begin(), n.end());
            const size_t b0 = take.size();
            for (size_t i = 0; i < (size_t) (0.35 * fs); ++i) take.push_back (0.05f * bp2.process (bp1.process (gauss (rng))));
            breaths.push_back ({ b0, take.size() });
        }
        take.resize (take.size() + 8000, 0.0f);
        auto breathLevel = [&] (float amt)
        {
            auto v = neutral();
            v[pBreath] = amt;
            VocalEngine e;
            e.prepare (fs);
            const auto o = run (e, take, v);
            const auto lat = (size_t) e.getLatency();
            double acc = 0.0;
            for (size_t k = 1; k < breaths.size(); ++k) acc += rmsDb (o.l, breaths[k].first + lat + 2000, breaths[k].second + lat - 2000);
            return acc / (double) (breaths.size() - 1);
        };
        const double b0 = breathLevel (0), b1 = breathLevel (60);
        std::printf ("  breath 60%% (up to 18 dB): %.1f -> %.1f dB\n", b0, b1);
        check (b0 - b1 > 12.0, "breaths turned down");

        // Delta listen: denoise delta contains the noise, not the voice.
        auto dv = neutral();
        dv[pDenoise] = 80;
        dv[pListenModule] = (float) ModuleRef { MType::denoise, 0 }.id();
        VocalEngine de;
        de.prepare (fs);
        const auto dOut = run (de, noisy, dv);
        auto full = neutral();
        full[pDenoise] = 80;
        VocalEngine fe;
        fe.prepare (fs);
        const auto fOut = run (fe, noisy, full);
        std::printf ("  delta listen: %.1f dB (processed %.1f dB)\n", rmsDb (dOut.l), rmsDb (fOut.l));
        check (dOut.finite && rmsDb (dOut.l) < rmsDb (fOut.l) - 10.0 && rmsDb (dOut.l) > -80.0, "delta = what denoise removed");
    }

    // --- 9. Motion, fan, sidechain, loudness --------------------------------
    std::printf ("\n9. Motion, Fan, sidechain, loudness\n");
    {
        auto voice = makeSinger ({ { 57, 1.0, 0 }, { 60, 1.0, 0 }, { 64, 1.0, 0 } }, true);
        struct Case { const char* name; std::function<void (Values&)> set; bool side; };
        const std::vector<Case> cases {
            { "Chorus",      [] (Values& v) { v[pMod] = 80; v[pModType] = 0; }, false },
            { "Flanger",     [] (Values& v) { v[pMod] = 80; v[pModType] = 1; v[pModFeedback] = 80; }, false },
            { "Phaser",      [] (Values& v) { v[pMod] = 80; v[pModType] = 2; }, false },
            { "Width tools", [] (Values& v) { v[pMicroShift] = 80; v[pHaas] = 12; v[pWidth] = 180; v[pDouble] = 60; }, false },
            { "Fan",         [] (Values& v) { v[pFan] = 100; v[pFanShape] = 80; }, false },
            { "Fan synced",  [] (Values& v) { v[pFan] = 100; v[pFanSync] = 1; }, false },
            { "Stutter",     [] (Values& v) { v[pStutter] = 100; }, false },
            { "Filter",      [] (Values& v) { v[pFilter] = -80; v[pFilterRes] = 90; }, false },
            { "Tape delay",  [] (Values& v) { v[pEcho] = 80; v[pDelayStyle] = 1; v[pDelayWow] = 80; v[pDelayDrive] = 80; v[pDelayPitch] = 12; v[pDelayDiffusion] = 80; }, false },
            { "Reverse dly", [] (Values& v) { v[pEcho] = 80; v[pDelayMode] = 3; }, false },
            { "SIT + beat",  [] (Values& v) { v[pSit] = 100; }, true },
            { "Everything",  [] (Values& v) { v[pDenoise] = 50; v[pDeroom] = 50; v[pSmooth] = 50; v[pBreath] = 50; v[pDeclick] = 50;
                                              v[pTune] = 80; v[pPitch] = 3; v[pFormant] = -2; v[pHarmony] = 50; v[pGrit] = 50;
                                              v[pExciter] = 50; v[pMbOn] = 1; v[pMod] = 40; v[pFan] = 30; v[pEcho] = 40; v[pSpace] = 40;
                                              v[pReverse] = 30; v[pSit] = 60; v[pStutter] = 30; v[pFilter] = 20;
                                              v[eqParam (2, eqOn)] = 1; v[eqParam (2, eqDyn)] = 1; }, true },
        };
        std::vector<float> beat (voice.size());
        for (size_t i = 0; i < beat.size(); ++i)
        {
            const double t = std::fmod ((double) i / fs, 0.5);
            beat[i] = (float) (0.5 * std::exp (-t * 12.0) * std::sin (2.0 * gs::pi * 55.0 * t));
        }
        for (const auto& c : cases)
        {
            auto v = classicValues();
            c.set (v);
            VocalEngine e;
            e.prepare (fs);
            Context ctx;
            ctx.playing = true;
            const auto o = run (e, voice, v, ctx, c.side ? &beat : nullptr);
            const bool ok = o.finite && o.peak < 1.0f && rmsDb (o.l) > -60.0 && (! c.side || e.isBeatPresent());
            std::printf ("  %-12s rms %6.1f dBFS peak %6.1f %s\n", c.name, rmsDb (o.l), 20.0 * std::log10 (o.peak + 1e-20), ok ? "ok" : "PROBLEM");
            if (! ok) ++failures;
        }

        // Fan chops the level at the blade rate: measure the envelope ripple.
        auto v = neutral();
        v[pFan] = 100; v[pFanSpeed] = 10; v[pFanShape] = 100; v[pFanWobble] = 0; v[pFanStereo] = 0;
        VocalEngine fe;
        fe.prepare (fs);
        auto tone = sine (300.0, 2.0, 0.1f);
        const auto fo = run (fe, tone, v);
        float mn = 1.0f, mx = 0.0f;
        for (size_t blk = (size_t) fs; blk + 480 < tone.size(); blk += 480)   // 10 ms windows
        {
            float pk = 0.0f;
            for (size_t i = blk; i < blk + 480; ++i) pk = std::max (pk, std::abs (fo.l[i]));
            mn = std::min (mn, pk); mx = std::max (mx, pk);
        }
        std::printf ("  fan at 10 Hz: envelope %.1f dB deep\n", 20.0 * std::log10 (mx / (mn + 1e-9)));
        check (20.0 * std::log10 (mx / (mn + 1e-9)) > 12.0, "fan chops the voice");

        LoudnessMeter lm;
        lm.prepare (fs);
        for (int i = 0; i < (int) (fs * 5.0); ++i) { const float s = 0.1f * (float) std::sin (2.0 * gs::pi * 1000.0 * i / fs); lm.process (s, s); }
        std::printf ("  LUFS of 1 kHz at -20 dBFS: %.2f\n", lm.integrated.load());
        check (std::abs (lm.integrated.load() + 20.0f) < 0.4f, "loudness meter calibrated");
    }

    // --- 10. Presets -------------------------------------------------------------
    std::printf ("\n10. Factory presets\n");
    {
        std::vector<Note> melody;
        for (int rep = 0; rep < 3; ++rep) for (int m : { 57, 60, 64, 62 }) melody.push_back ({ m, 0.45, 10.0 });
        auto voice = makeSinger (melody, true);
        for (const auto& p : factoryPresets())
        {
            auto v = classicValues();
            applyPreset (v, p);
            VocalEngine e;
            e.prepare (fs);
            Context ctx;
            ctx.playing = true;
            const auto o = run (e, voice, v, ctx);
            const bool ok = o.finite && o.peak < 1.0f && rmsDb (o.l) > -45.0;
            std::printf ("  %-24s %-12s rms %6.1f  peak %6.1f  comp %4.1f  %s\n", p.name.toRawUTF8(), p.category.toRawUTF8(),
                         rmsDb (o.l), 20.0 * std::log10 (o.peak + 1e-20), o.gr, ok ? "ok" : "PROBLEM");
            if (! ok) ++failures;
        }
    }

    // --- 12. Version 3 features -------------------------------------------------
    std::printf ("\n12. Four-voice harmony and reference tuning\n");
    {
        auto note = makeSinger ({ { 57, 2.0, 0 } }, false);   // A3
        PitchCorrector p;
        p.prepare (fs);
        p.setParams (9, Scale::minor, 0.0, 50.0);
        const int intervals[4] = { 2, 4, 6, 12 };   // 3rd up, 5th up, octave up, octave down
        for (int i = 0; i < 4; ++i) p.setVoice (i, true, intervals[i], 0.0, 0.0);
        std::vector<std::vector<float>> voices (4, std::vector<float> (note.size()));
        for (size_t i = 0; i < note.size(); ++i)
        {
            float hv[4];
            p.process (note[i], false, hv);
            for (int k = 0; k < 4; ++k) voices[(size_t) k][i] = hv[k];
        }
        const double expected[4] = { 261.63, 329.63, 440.0, 110.0 };
        const char* names[4] = { "3rd up (C4)", "5th up (E4)", "octave up", "octave down" };
        const auto l = (size_t) p.getLatency();
        for (int k = 0; k < 4; ++k)
        {
            const float f = medianPitch (voices[(size_t) k], 20000 + l, 80000 + l);
            std::printf ("  voice %d %-12s %.1f Hz (%+.1f cents)\n", k + 1, names[k], f, centsBetween (f, expected[k]));
            check (std::abs (centsBetween (f, expected[k])) < 15.0, "  voice on the right note");
        }

        // Reference tuning: a song tuned to A = 432 Hz. A note sung at 432/2 Hz must stay there.
        PitchCorrector r;
        r.prepare (fs);
        r.setReference (432.0);
        r.setParams (9, Scale::minor, 1.0, 0.0);
        std::vector<float> in ((size_t) (fs * 2.0));
        {
            gs::Biquad f1;
            f1.setPeak (fs, 700.0, 4.0, 14.0);
            double ph = 0.0;
            for (size_t i = 0; i < in.size(); ++i)
            {
                ph += 216.0 / fs;
                if (ph >= 1.0) ph -= 1.0;
                in[i] = 0.1f * f1.process ((float) (2.0 * ph - 1.0));
            }
        }
        std::vector<float> out (in.size());
        for (size_t i = 0; i < in.size(); ++i) { float hv[4]; out[i] = r.process (in[i], false, hv); }
        const float f = medianPitch (out, 20000 + (size_t) r.getLatency(), 80000 + (size_t) r.getLatency());
        std::printf ("  A4 = 432 Hz, sung 216 Hz with hard tune: %.1f Hz\n", f);
        check (std::abs (centsBetween (f, 216.0)) < 8.0, "reference tuning respected (not pulled to 220 Hz)");

        // Every harmony style renders cleanly through the engine.
        auto voice = makeSinger ({ { 57, 0.8, 0 }, { 60, 0.8, 0 }, { 64, 0.8, 0 } }, false);
        bool ok = true;
        for (int style = 1; style <= 11; ++style)
        {
            auto v = neutral();
            v[pHarmony] = 80; v[pHarmonyType] = (float) style; v[pKey] = 9; v[pScale] = 2;
            VocalEngine e;
            e.prepare (fs);
            const auto o = run (e, voice, v);
            ok &= o.finite && o.peak < 1.0f;
        }
        auto cv = neutral();
        cv[pHarmony] = 80; cv[pHarmonyType] = 0;
        for (int i = 0; i < 4; ++i) { cv[(size_t) (pHv1On + i * 8)] = 1; cv[(size_t) (pHv1On + i * 8 + 7)] = (float) i; }
        VocalEngine ce;
        ce.prepare (fs);
        const auto co = run (ce, voice, cv);
        ok &= co.finite && co.peak < 1.0f;
        check (ok, "all 11 harmony styles and 4 custom voices (all characters) are stable");
    }

    std::printf ("\n13. EQ band solo and Follow\n");
    {
        auto level = [&] (const Values& v, double freq)
        {
            VocalEngine e;
            e.prepare (fs);
            auto s = sine (freq, 1.2, 0.05f);
            const auto o = run (e, s, v);
            return rmsDb (o.l, (size_t) (fs * 0.8), s.size());
        };
        auto v = neutral();
        v[eqParam (3, eqOn)] = 1; v[eqParam (3, eqFreq)] = 1000; v[eqParam (3, eqQ)] = 2;
        v[pEqSolo] = 4;
        const double inBand = level (v, 1000.0), outBand = level (v, 150.0);
        std::printf ("  solo band 4 (1 kHz): 1 kHz %.1f dB, 150 Hz %.1f dB\n", inBand, outBand);
        check (inBand - outBand > 20.0, "solo passes only the band's region");

        auto f = neutral();
        f[eqParam (2, eqOn)] = 1; f[eqParam (2, eqGain)] = -6; f[eqParam (2, eqQ)] = 4;
        f[eqParam (2, eqFollow)] = 1; f[eqParam (2, eqHarmonic)] = 1;   // 2nd harmonic
        VocalEngine e;
        e.prepare (fs);
        auto voice = makeSinger ({ { 57, 1.5, 0 } }, false);
        run (e, voice, f);
        std::printf ("  follow 2nd harmonic of A3: band at %.1f Hz (expected 440)\n", e.getEqFrequency (2));
        check (std::abs (e.getEqFrequency (2) - 440.0f) < 12.0f, "band follows the sung pitch");
    }

    std::printf ("\n14. Smooth modes, limiter styles, rhythm delay\n");
    {
        std::vector<Note> melody;
        for (int m : { 57, 60, 64, 62 }) melody.push_back ({ m, 0.5, 0 });
        auto voice = makeSinger (melody, false);
        gs::Biquad ring;
        ring.setPeak (fs, 3200.0, 12.0, 15.0);
        auto harsh = filtered (voice, ring);
        auto bandLevel = [&] (const std::vector<float>& x, int lat)
        {
            gs::Biquad bp;
            bp.setBandPass (fs, 3200.0, 12.0);
            double s = 0.0;
            for (size_t i = (size_t) fs / 2; i + (size_t) lat < x.size(); ++i) { const double y = bp.process (x[i + (size_t) lat]); s += y * y; }
            return 10.0 * std::log10 (s + 1e-20);
        };
        double cuts[2];
        for (int hard = 0; hard < 2; ++hard)
        {
            SpectralCleaner sc;
            sc.prepare (fs);
            SpectralCleaner::Settings s;
            s.smooth = 0.8; s.smoothHard = hard == 1; s.smoothAttackMs = 2.0; s.smoothSharp = 0.7;
            sc.set (s);
            std::vector<float> o (harsh.size());
            for (size_t i = 0; i < harsh.size(); ++i) o[i] = sc.process (harsh[i]);
            cuts[hard] = bandLevel (harsh, 0) - bandLevel (o, sc.getLatency());
        }
        std::printf ("  smooth soft: -%.1f dB, hard: -%.1f dB on the resonance\n", cuts[0], cuts[1]);
        check (cuts[1] > cuts[0] && cuts[0] > 3.0, "hard cuts deeper than soft");

        const char* styles[] = { "Modern", "Transparent", "Punchy", "Aggressive", "Safe" };
        std::vector<std::vector<float>> limOut;
        double limRms[5] {};
        for (int st = 0; st < 5; ++st)
        {
            auto v = neutral();
            v[pLimDrive] = 18; v[pLimStyle] = (float) st; v[pLimCeiling] = -1.0f; v[pLimLink] = 100.0f;
            v[pLimAutoRelease] = 1.0f;
            VocalEngine e;
            e.prepare (fs);
            const auto o = run (e, voice, v);
            limRms[st] = rmsDb (o.l);
            std::printf ("  limiter %-11s +18 dB drive: peak %.2f dBFS, rms %.2f dB\n", styles[st], 20.0 * std::log10 (o.peak), limRms[st]);
            const double ceil = st == 4 ? std::pow (10.0, -1.3 / 20.0) : std::pow (10.0, -1.0 / 20.0);
            check (o.finite && o.peak <= ceil + 1e-4, st == 4 ? "  Safe stays 0.3 dB under the ceiling" : "  never above the ceiling");
            limOut.push_back (o.l);
        }
        // Every style must really sound different: the difference between any two is clearly audible.
        for (int a = 0; a < 5; ++a)
            for (int b = a + 1; b < 5; ++b)
            {
                std::vector<float> d (limOut[(size_t) a].size());
                for (size_t i = 0; i < d.size(); ++i) d[i] = limOut[(size_t) a][i] - limOut[(size_t) b][i];
                const double diff = rmsDb (d) - limRms[a];
                std::printf ("    %-11s vs %-11s difference %.1f dB below the signal\n", styles[a], styles[b], -diff);
                check (diff > -40.0, "      audibly different");
            }
        check (limRms[3] > limRms[0] && limRms[3] > limRms[1] && limRms[3] > limRms[4], "  Aggressive is the loudest");
        check (limRms[4] < limRms[0] && limRms[1] < limRms[0], "  Transparent and Safe are gentler than Modern");

        std::vector<float> click ((size_t) (fs * 3.0), 0.0f);
        click[(size_t) (fs * 0.1)] = 0.5f;
        auto echoAt = [&] (const Values& v, double from, double to)
        {
            VocalEngine e;
            e.prepare (fs);
            Context ctx;
            ctx.bpm = 120.0;
            const auto o = run (e, click, v, ctx);
            const auto start = (size_t) (fs * 0.1) + (size_t) e.getLatency();
            size_t at = 0;
            float peak = 0.0f;
            for (size_t i = start + (size_t) (from * fs); i < start + (size_t) (to * fs); ++i)
            {
                const float a = std::abs (o.l[i]) + std::abs (o.r[i]);
                if (a > peak) { peak = a; at = i; }
            }
            return (double) (at - start) / fs;
        };
        auto rv = neutral();
        rv[pEcho] = 100; rv[pDelayDuck] = 0; rv[pDelayStyle] = 0; rv[pDelayMode] = 4; rv[pDelayPattern] = 0; rv[pDelayHp] = 20; rv[pDelayLp] = 20000;
        const double gallop = echoAt (rv, 0.05, 0.45);
        std::printf ("  rhythm Gallop, first tap at %.1f ms (expected 375 ms = 3/4 beat)\n", gallop * 1000.0);
        check (std::abs (gallop - 0.375) < 0.01, "rhythm pattern timing");
        auto fv = neutral();
        fv[pEcho] = 100; fv[pDelayDuck] = 0; fv[pDelayStyle] = 0; fv[pDelayMode] = 2; fv[pDelayDivL] = 8; fv[pDelayLink] = 1;
        fv[pDelayFeel] = 20; fv[pDelayHp] = 20; fv[pDelayLp] = 20000;
        const double dragged = echoAt (fv, 0.05, 0.8);
        std::printf ("  feel +20 ms on 1/4: echo at %.1f ms (expected 520 ms)\n", dragged * 1000.0);
        check (std::abs (dragged - 0.52) < 0.005, "feel shifts the echo");
    }

    std::printf ("\n15. Meters and stereo imager\n");
    {
        LoudnessMeter lm;
        lm.prepare (fs);
        for (int sec = 0; sec < 20; ++sec)
        {
            const float amp = sec % 10 < 5 ? 0.1f : 0.0316f;   // -20 dBFS and -30 dBFS, 5 s each
            for (int i = 0; i < (int) fs; ++i) { const float s = amp * (float) std::sin (2.0 * gs::pi * 1000.0 * (sec * fs + i) / fs); lm.process (s, s); }
        }
        std::printf ("  LRA of a 10 dB step signal: %.1f LU, true peak %.2f dBTP\n", lm.range.load(), lm.truePeakDb.load());
        check (lm.range.load() > 7.0f && lm.range.load() < 12.0f, "loudness range measured");
        check (std::abs (lm.truePeakDb.load() + 20.0f) < 0.5f, "true peak measured");

        auto voice = makeSinger ({ { 57, 1.0, 0 }, { 64, 1.0, 0 } }, false);
        auto v = neutral();
        v[pSpace] = 0;
        VocalEngine e1;
        e1.prepare (fs);
        const auto dry = run (e1, voice, v);
        const float corrDry = e1.getCorrelation();
        v[pStereoize] = 100;
        VocalEngine e2;
        e2.prepare (fs);
        const auto wide = run (e2, voice, v);
        const float corrWide = e2.getCorrelation();
        // Mono compatibility: the mono sum of the widened voice equals the original.
        double diff = 0.0, ref = 0.0;
        for (size_t i = 20000; i < voice.size(); ++i)
        {
            const double a = 0.5 * (wide.l[i] + wide.r[i]), b = 0.5 * (dry.l[i] + dry.r[i]);
            diff += (a - b) * (a - b); ref += b * b;
        }
        std::printf ("  correlation dry %.2f, stereoized %.2f; mono sum difference %.1f dB below the signal\n", corrDry, corrWide,
                     10.0 * std::log10 (ref / (diff + 1e-20)));
        check (corrDry > 0.99f && corrWide < 0.9f, "stereoize widens the voice");
        check (10.0 * std::log10 (ref / (diff + 1e-20)) > 60.0, "mono compatible (sum unchanged)");

        auto mb = neutral();
        mb[pStereoize] = 100; mb[pImgMonoBass] = 400;
        VocalEngine e3;
        e3.prepare (fs);
        auto low = sine (150.0, 1.0, 0.1f);
        const auto lo = run (e3, low, mb);
        double side = 0.0, mid = 0.0;
        for (size_t i = 20000; i < low.size(); ++i) { const double s = 0.5 * (lo.l[i] - lo.r[i]), m = 0.5 * (lo.l[i] + lo.r[i]); side += s * s; mid += m * m; }
        std::printf ("  mono bass 400 Hz on 150 Hz: side %.1f dB below mid\n", 10.0 * std::log10 (mid / (side + 1e-20)));
        check (10.0 * std::log10 (mid / (side + 1e-20)) > 20.0, "lows stay mono");
    }

    std::printf ("\n16. Pro controls of every creative module\n");
    {
        auto voice = makeSinger ({ { 57, 0.8, 0 }, { 60, 0.8, 0 }, { 64, 0.8, 0 } }, true);
        struct Case { const char* name; std::function<void (Values&)> set; };
        const std::vector<Case> cases {
            { "Chorus 6 voices", [] (Values& v) { v[pMod] = 80; v[pModVoices] = 5; v[pModWidth] = 100; v[pModDelay] = 25; v[pModHighCut] = 6000; } },
            { "Chorus synced",   [] (Values& v) { v[pMod] = 80; v[pModSync] = 1; v[pModDiv] = 4; } },
            { "Flanger synced",  [] (Values& v) { v[pMod] = 80; v[pModType] = 1; v[pModSync] = 1; v[pModFeedback] = 90; } },
            { "Double 4 voices", [] (Values& v) { v[pDouble] = 90; v[pDoubleVoices] = 1; v[pDoubleDetune] = 20; v[pDoubleTight] = 0; } },
            { "Stutter gate",    [] (Values& v) { v[pStutter] = 100; v[pStutterMode] = 1; } },
            { "Stutter reverse", [] (Values& v) { v[pStutter] = 100; v[pStutterMode] = 2; v[pStutterVar] = 100; v[pStutterMix] = 60; } },
            { "Filter LP + LFO", [] (Values& v) { v[pFilterType] = 1; v[pFilter] = 20; v[pFilterLfo] = 80; v[pFilterRes] = 80; } },
            { "Filter auto-wah", [] (Values& v) { v[pFilterType] = 3; v[pFilter] = -30; v[pFilterEnv] = 90; } },
            { "Reverse 2 bars",  [] (Values& v) { v[pReverse] = 80; v[pReverseLength] = 3; v[pReverseDecay] = 6; } },
            { "Exciter bright",  [] (Values& v) { v[pExciter] = 80; v[pExciterMode] = 2; v[pExciterDrive] = 100; } },
            { "Exciter tape",    [] (Values& v) { v[pExciter] = 80; v[pExciterMode] = 1; } },
            { "Robot on G, +1",  [] (Values& v) { v[pTune] = 100; v[pRobot] = 1; v[pRobotNote] = 8; v[pRobotOctave] = 3; } },
            { "Tame deep",       [] (Values& v) { v[pTame] = 100; v[pTameDepth] = 12; v[pTameQ] = 15; } },
            { "Imager bands",    [] (Values& v) { v[pStereoize] = 70; v[pStereoizeMode] = 1; v[pImgLowWidth] = 0; v[pImgHighWidth] = 200; v[pImgPan] = -40; } },
            { "Stereoize Haas",  [] (Values& v) { v[pStereoize] = 70; v[pStereoizeMode] = 2; } },
        };
        bool allOk = true;
        for (const auto& c : cases)
        {
            auto v = classicValues();
            c.set (v);
            VocalEngine e;
            e.prepare (fs);
            Context ctx;
            ctx.playing = true;
            const auto o = run (e, voice, v, ctx);
            const bool ok = o.finite && o.peak < 1.0f && rmsDb (o.l) > -60.0;
            std::printf ("  %-16s rms %6.1f dBFS peak %6.1f %s\n", c.name, rmsDb (o.l), 20.0 * std::log10 (o.peak + 1e-20), ok ? "ok" : "PROBLEM");
            allOk &= ok;
        }
        check (allOk, "every pro setting renders cleanly");

        // Robot on G: the output sits on a G.
        auto rv = neutral();
        rv[pTune] = 100; rv[pRobot] = 1; rv[pRobotNote] = 8; rv[pRobotOctave] = 2; rv[pKey] = 0; rv[pScale] = 1;
        VocalEngine re;
        re.prepare (fs);
        auto sung = makeSinger ({ { 57, 2.0, 0 } }, false);
        const auto ro = run (re, sung, rv);
        const float f = medianPitch (ro.l, 20000 + (size_t) re.getLatency(), 80000 + (size_t) re.getLatency());
        const double note = 69.0 + 12.0 * std::log2 (f / 440.0);
        std::printf ("  robot note G: output %.1f Hz (note %.2f, G = 7 mod 12)\n", f, note);
        check (std::abs (std::fmod (std::round (note), 12.0) - 7.0) < 0.1 && std::abs (note - std::round (note)) < 0.15, "robot sits on the chosen note");
    }

    // --- Parameters: every id exactly once (hosts and projects find parameters by id) ---------------------
    {
        std::set<juce::String> ids;
        bool unique = true;
        for (const auto& info : paramTable()) unique &= ids.insert (info.id).second;
        check (unique && (int) ids.size() == numParams, "every parameter id is unique");
    }

    // --- 11. CPU -------------------------------------------------------------
    std::printf ("\n11. CPU (everything on, the full rack of 11 units, 60 s)\n");
    {
        std::vector<Note> melody;
        for (int rep = 0; rep < 30; ++rep) for (int m : { 57, 60, 64, 62 }) melody.push_back ({ m, 0.45, 15.0 });
        auto voice = makeSinger (melody, true);
        voice.resize ((size_t) (60.0 * fs), 0.0f);
        auto v = classicValues();
        v[pDenoise] = 50; v[pDeroom] = 30; v[pSmooth] = 50; v[pBreath] = 50; v[pDeclick] = 50; v[pTune] = 80;
        v[pHarmony] = 60; v[pHarmonyType] = 3; v[pPitch] = 2; v[pFormant] = 1; v[pGrit] = 50; v[pGritMultiband] = 1; v[pGritModeB] = 2;
        v[pExciter] = 40; v[pMbOn] = 1; v[pMod] = 40; v[pMicroShift] = 40; v[pFan] = 30; v[pStutter] = 30; v[pFilter] = 20;
        v[pEcho] = 40; v[pDelayPitch] = 5; v[pDelayDiffusion] = 50; v[pSpace] = 50; v[pRevAlgo] = 5; v[pReverse] = 30; v[pSit] = 50;
        // The standard rack, then the full rack: all four EQs with every band dynamic, both de-essers, every
        // compressor (one in parallel).
        for (int inst = 0; inst < numEqInstances; ++inst)
            for (int b = 0; b < 8; ++b) { v[(size_t) eqParamOf (inst, b, eqOn)] = 1; v[(size_t) eqParamOf (inst, b, eqDyn)] = 1; }
        auto measure = [&voice] (const Values& values, bool& finite)
        {
            VocalEngine e;
            e.prepare (fs);
            const double t0 = threadSeconds();
            finite = run (e, voice, values).finite;
            return threadSeconds() - t0;
        };
        bool standardFinite = false, fullFinite = false, plainFinite = false;
        auto noHarmony = v;
        noHarmony[pHarmony] = 0;
        const double plain = measure (noHarmony, plainFinite);   // the voice stays mono up to the stereo effects
        const double standard = measure (v, standardFinite);     // harmonies: stereo from Tune on (every module runs on both sides)
        auto full = chainOf (v);
        for (auto m : { ModuleRef { MType::eq, 1 }, ModuleRef { MType::eq, 2 }, ModuleRef { MType::eq, 3 }, ModuleRef { MType::comp, 2 },
                        ModuleRef { MType::comp, 3 }, ModuleRef { MType::deesser, 1 } })
            full.insert (full.indexOf ({ MType::saturation, 0 }), m);
        setChain (v, full);
        v[(size_t) mixParamOf ({ MType::comp, 2 })] = 60;
        const double secs = measure (v, fullFinite);
        struct { bool finite; } o { standardFinite && fullFinite && plainFinite };
        std::printf ("  without harmonies %.2f s = %.1f%% of one core\n", plain, plain / 60.0 * 100.0);
        std::printf ("  standard rack %.2f s, full rack %.2f s of CPU time for 60 s of audio = %.1f%% of one core (the 6 extra units: %+.1f%%)\n",
                     standard, secs, secs / 60.0 * 100.0, (secs - standard) / 60.0 * 100.0);
        check (o.finite && plain < 15.0, "under 25% of one core with everything on (mono voice up to the stereo effects)");
        check (standard < 19.2, "under 32% with harmonies too (the whole chain then runs in stereo)");
        check (secs - standard < 2.4, "the six extra rack units together cost under 4% of one core");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
