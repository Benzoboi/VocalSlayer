// VocalSlayer AI: renders a wav file through a preset (optionally fitted by the AI) for listening
// and measuring on real recordings.
//   VocalSlayerRender <in.wav> <out.wav> "<preset>" [ai|noai] [aiSeconds] [beat.wav]

#include <juce_audio_formats/juce_audio_formats.h>
#include "VocalEngine.h"
#include "VocalPresets.h"
#include "ai/Optimizer.h"
#include <cstdio>

using namespace vs;

namespace
{
std::vector<float> loadMono (const juce::File& f, double& rate)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) return {};
    rate = r->sampleRate;
    juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
    std::vector<float> m ((size_t) b.getNumSamples(), 0.0f);
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i) m[(size_t) i] += b.getSample (c, i) / (float) b.getNumChannels();
    return m;
}
}

int main (int argc, char* argv[])
{
    if (argc < 4) { std::printf ("usage: VocalSlayerRender in.wav out.wav preset [ai|noai] [aiSeconds] [beat.wav]\n"); return 1; }
    juce::ScopedJuceInitialiser_GUI init;
    double fs = 48000.0, beatRate = 0.0;

    // measure "<preset>" a.wav b.wav ...: the AI's own view of finished vocals (vowel tone vs the style
    // target, S level, dynamics), for comparing the plugin's output with professional stems.
    // measureraw raw.wav processed.wav ...: S level and vowel levels of processed versions, with the frame
    // classes of the raw take (exactly how the AI measures its renders).
    if (juce::String (argv[1]) == "measureraw")
    {
        ai::Recording rec;
        rec.voice = loadMono (juce::File (juce::String (argv[2])), rec.sampleRate);
        const auto f = ai::analyse (rec);
        for (int a = 2; a < argc; ++a)
        {
            double r = 0.0;
            const auto x = loadMono (juce::File (juce::String (argv[a])), r);
            const auto lv = ai::measureLevels (f, x, 0);
            std::printf ("%-34s S %+5.1f  vowels %6.1f  vowels>4k %6.1f  spread %5.1f\n",
                         juce::File (juce::String (argv[a])).getFileNameWithoutExtension().substring (0, 33).toRawUTF8(),
                         ai::measureSibilance (f, x, 0), ai::measureVowels (f, x, 0), ai::measureVowels (f, x, 0, 4000.0), lv.spreadDb);
        }
        return 0;
    }
    if (juce::String (argv[1]) == "measure")
    {
        const auto& target = ai::targetFor (juce::String (argv[2]), "Pop");
        static constexpr double centres[] = { 100, 160, 250, 400, 630, 1000, 1600, 2500, 4000, 6300, 8000, 10000, 12500, 16000 };
        std::printf ("%-34s", "vowels vs target (dB)");
        for (double c : centres) std::printf ("%6.0f", c);
        std::printf ("  |   S  spread phrase crest\n");
        for (int a = 3; a < argc; ++a)
        {
            ai::Recording rec;
            rec.voice = loadMono (juce::File (juce::String (argv[a])), rec.sampleRate);
            const auto f = ai::analyse (rec);
            if (! f.valid) { std::printf ("%s: %s\n", argv[a], f.problem.toRawUTF8()); continue; }
            const auto sm = ai::smoothSpectrum (f.voiced, 1.0 / 6.0);
            std::vector<double> d;
            double mean = 0.0; int n = 0;
            for (double c : centres)
            {
                d.push_back (ai::spectrumAt (sm, c) - ai::targetCurveDb (target, c, f.lowF0));
                if (c >= 250 && c <= 4000) { mean += d.back(); ++n; }
            }
            mean /= n;
            std::printf ("%-34s", juce::File (juce::String (argv[a])).getFileNameWithoutExtension().substring (0, 33).toRawUTF8());
            for (double x : d) std::printf ("%+6.1f", x - mean);
            std::printf ("  | %+5.1f %5.1f %5.1f %5.1f\n", f.sibRatioDb, f.spreadDb, f.phraseSdDb, f.crestDb);
        }
        return 0;
    }
    const auto voice = loadMono (juce::File (juce::String (argv[1])), fs);
    if (voice.empty()) { std::printf ("cannot read %s\n", argv[1]); return 1; }
    const juce::String presetName (argv[3]);
    const bool useAi = argc < 5 || juce::String (argv[4]) != "noai";
    const double aiSeconds = argc > 5 ? juce::String (argv[5]).getDoubleValue() : 30.0;
    std::vector<float> beat;
    if (argc > 6) beat = loadMono (juce::File (juce::String (argv[6])), beatRate);
    if (! beat.empty() && beatRate != fs) { std::printf ("beat rate differs, ignored\n"); beat.clear(); }
    beat.resize (voice.size(), 0.0f);

    const FactoryPreset* preset = nullptr;
    for (const auto& p : factoryPresets()) if (p.name == presetName) preset = &p;
    if (preset == nullptr) { std::printf ("unknown preset\n"); return 1; }

    auto v = defaultValues();
    const auto& t = paramTable();
    for (const auto& [id, value] : preset->values)
        for (size_t i = 0; i < t.size(); ++i)
            if (t[i].id == id) { v[i] = (float) value; break; }
    setChain (v, mergePresetChain (preset->chain, standardChain(), {}));

    std::vector<float> noisePrint;
    // VS_LOAD / VS_SAVE: reuse an AI fit (the values and the noise print) instead of running it again.
    const auto* loadPath = std::getenv ("VS_LOAD");
    if (loadPath != nullptr)
    {
        juce::StringArray lines;
        juce::File (juce::String (loadPath)).readLines (lines);
        for (const auto& l : lines)
        {
            if (l.startsWith ("np ")) { noisePrint.push_back (l.substring (3).getFloatValue()); continue; }
            const int i = l.upToFirstOccurrenceOf (" ", false, false).getIntValue();
            if (l.isNotEmpty() && i >= 0 && (size_t) i < v.size()) v[(size_t) i] = l.fromFirstOccurrenceOf (" ", false, false).getFloatValue();
        }
    }
    else if (useAi)
    {
        // The take the AI hears: the loudest aiSeconds of the file, like a singer pressing ANALYZE on the chorus.
        const size_t n = std::min (voice.size(), (size_t) (aiSeconds * fs));
        size_t best = 0; double bestE = -1.0;
        for (size_t s = 0; s + n <= voice.size(); s += (size_t) fs)
        {
            double e = 0.0;
            for (size_t i = s; i < s + n; i += 16) e += (double) voice[i] * voice[i];
            if (e > bestE) { bestE = e; best = s; }
        }
        ai::Recording rec;
        rec.sampleRate = fs;
        rec.voice.assign (voice.begin() + (std::ptrdiff_t) best, voice.begin() + (std::ptrdiff_t) (best + n));
        rec.beat.assign (beat.begin() + (std::ptrdiff_t) best, beat.begin() + (std::ptrdiff_t) (best + n));
        if (std::all_of (rec.beat.begin(), rec.beat.end(), [] (float x) { return x == 0.0f; })) rec.beat.clear();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        const auto f = ai::analyse (rec);
        std::printf ("analysis %.2f s\n", (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001);
        ai::Request req;
        req.current = v;
        req.presetName = preset->name;
        req.presetCategory = preset->category;
        req.diagnostics = std::getenv ("VS_AI_VERBOSE") != nullptr;
        const auto r = ai::optimise (rec, f, req);
        std::printf ("AI valid %d  tone err %.2f -> %.2f dB  sib %+.1f (target %+.1f)  c1 %.1f  c2 %.1f  (%.1f s)\n", (int) r.valid,
                     r.tonalErrorBeforeDb, r.tonalErrorDb, r.sibilanceDb, r.sibilanceTargetDb, r.comp1Gr, r.comp2Gr, r.seconds);
        if (! r.valid) std::printf ("problem: %s\n", r.problem.toRawUTF8());
        for (const auto& l : r.report) std::printf ("  - %s: %s\n", l.found.toRawUTF8(), l.action.toRawUTF8());
        for (const auto& [p, value] : r.values) v[(size_t) p] = value;
        noisePrint = r.noisePrint;
        for (const auto& d : r.debug) std::printf ("    %s\n", d.toRawUTF8());
        if (std::getenv ("VS_TIMINGS") != nullptr)
            for (const auto& [stage, sec] : r.timings) std::printf ("    %6.2f s  %s\n", sec, stage.toRawUTF8());
    }

    if (const auto* savePath = std::getenv ("VS_SAVE"))
    {
        juce::String s;
        for (size_t i = 0; i < v.size(); ++i) s << (int) i << " " << juce::String (v[i], 7) << "\n";
        for (float x : noisePrint) s << "np " << juce::String (x, 7) << "\n";
        juce::File (juce::String (savePath)).replaceWithText (s);
    }
    // VS_UPTO=n keeps the first n modules; VS_DROP=NAME,NAME removes modules by their display name.
    {
        const auto full = chainOf (v);
        Chain c;
        const int upTo = std::getenv ("VS_UPTO") != nullptr ? juce::String (std::getenv ("VS_UPTO")).getIntValue() : 99;
        juce::StringArray drop;
        if (const auto* d = std::getenv ("VS_DROP")) drop.addTokens (juce::String (d), ",", "");
        for (int i = 0; i < full.size && i < upTo; ++i)
            if (! drop.contains (moduleName (full[i], full))) c.add (full[i]);
        setChain (v, c);
    }

    std::printf ("chain:");
    for (const auto& m : chainOf (v)) std::printf (" %s", moduleName (m, chainOf (v)).toRawUTF8());
    std::printf ("\n");
    if (std::getenv ("VS_DUMP") != nullptr)
        for (size_t i = 0; i < t.size(); ++i)
            if (std::abs (v[i] - t[i].def) > 1.0e-4f) std::printf ("  %s = %g\n", t[i].id.toRawUTF8(), v[i]);

    VocalEngine e;
    e.prepare (fs);
    if (! noisePrint.empty()) e.setNoiseProfile (noisePrint);
    Context ctx;
    juce::AudioBuffer<float> out (2, (int) voice.size());
    for (size_t pos = 0; pos < voice.size(); pos += 512)
    {
        const int n = (int) std::min<size_t> (512, voice.size() - pos);
        e.process (voice.data() + pos, nullptr, beat.data() + pos, nullptr, n, out.getWritePointer (0, (int) pos),
                   out.getWritePointer (1, (int) pos), v, ctx);
    }
    const int lat = e.getLatency();
    juce::AudioBuffer<float> aligned (2, (int) voice.size() - lat);
    for (int c = 0; c < 2; ++c) aligned.copyFrom (c, 0, out, c, lat, aligned.getNumSamples());

    const auto of = juce::File (juce::String (argv[2]));
    of.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (of.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), fs, 2, 24, {}, 0));
    if (w == nullptr) return 1;
    os.release();
    w->writeFromAudioSampleBuffer (aligned, 0, aligned.getNumSamples());
    std::printf ("written %s (latency %d)\n", argv[2], lat);
    return 0;
}
