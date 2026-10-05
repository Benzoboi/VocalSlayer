#include "Analysis.h"
#include "Fft.h"
#include "dsp/Biquad.h"
#include <algorithm>
#include <numeric>

namespace gs
{
namespace
{
// Reference long-term spectrum (dB per 1/6-octave band, pink noise = flat).
// A piezo DI is naturally brighter than a miked guitar, so the two targets differ.
double targetDb (double f, bool mic)
{
    const double midSlope = mic ? -4.5 : -3.0;
    if (f < 100.0) return -3.0 * std::log2 (100.0 / f);
    if (f <= 400.0) return 0.0;
    if (f <= 5000.0) return midSlope * std::log2 (f / 400.0);
    return midSlope * std::log2 (5000.0 / 400.0) - 8.0 * std::log2 (f / 5000.0);
}

double toDb (double p) { return 10.0 * std::log10 (p + 1.0e-20); }

std::vector<float> unwrapCapture (const std::vector<float>& cap, int write, bool wrapped)
{
    if (! wrapped) return { cap.begin(), cap.begin() + write };
    std::vector<float> out (cap.begin() + write, cap.end());
    out.insert (out.end(), cap.begin(), cap.begin() + write);
    return out;
}

bool readMono (const juce::File& file, std::vector<float>& out, double& sampleRate, juce::String& error, double maxSeconds)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Cannot read " + file.getFileName() + " (use WAV, AIFF or FLAC).";
        return false;
    }

    sampleRate = reader->sampleRate;
    const auto len = (int) std::min<int64_t> (reader->lengthInSamples, (int64_t) (maxSeconds * sampleRate));
    const int channels = (int) reader->numChannels;
    juce::AudioBuffer<float> buffer (channels, len);
    reader->read (&buffer, 0, len, 0, true, true);

    out.assign ((size_t) len, 0.0f);
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < len; ++i)
            out[(size_t) i] += buffer.getSample (ch, i) / (float) channels;
    return len > 0;
}

void normaliseMidband (std::vector<float>& h, double fs)
{
    const size_t n = nextPow2 (std::max<size_t> (h.size(), 8192));
    std::vector<std::complex<double>> spec (n);
    for (size_t i = 0; i < h.size(); ++i) spec[i] = h[i];
    fft (spec, false);

    double sum = 0.0;
    int count = 0;
    for (size_t k = 1; k < n / 2; ++k)
    {
        const double f = (double) k * fs / (double) n;
        if (f >= 200.0 && f <= 4000.0) { sum += 20.0 * std::log10 (std::abs (spec[k]) + 1.0e-12); ++count; }
    }
    if (count == 0) return;
    const float scale = (float) std::pow (10.0, -(sum / count) / 20.0);
    for (auto& v : h) v *= scale;
}

void fadeTail (std::vector<float>& h, size_t fadeLen)
{
    fadeLen = std::min (fadeLen, h.size());
    for (size_t i = 0; i < fadeLen; ++i)
        h[h.size() - fadeLen + i] *= (float) (0.5 * (1.0 + std::cos (pi * (double) (i + 1) / (double) fadeLen)));
}
} // namespace

LearnResult analyseLearn (const LearnCapture& cap, int source, double fs)
{
    LearnResult r;
    if (cap.activeSamples < (int64_t) (fs * 3.0))
    {
        r.summary = "Not enough playing detected. Play for about 10 seconds while Learn runs.";
        return r;
    }
    r.valid = true;
    const double n = (double) cap.activeSamples;

    // Input level: bring the average playing level to -18 dBFS RMS.
    const double rmsDb = toDb (cap.preGainPow / n);
    r.inputDb = (float) std::clamp (-18.0 - rmsDb, -24.0, 24.0);

    // Tone match against the reference curve.
    const bool mic = source != 0;
    std::array<double, learnBands> bandDb {}, diff {};
    double meanDiff = 0.0;
    int used = 0;
    for (int b = 0; b < learnBands; ++b)
    {
        bandDb[(size_t) b] = toDb (cap.bandPow[(size_t) b] / n);
        const double f = learnBandFreq (b);
        if (f >= 100.0 && f <= 10000.0 && f < 0.45 * fs)
        {
            diff[(size_t) b] = bandDb[(size_t) b] - targetDb (f, mic);
            meanDiff += diff[(size_t) b];
            ++used;
        }
    }
    meanDiff /= std::max (1, used);

    const double regions[4][2] = { { 100.0, 180.0 }, { 180.0, 450.0 }, { 900.0, 2800.0 }, { 4500.0, 11000.0 } };
    for (int k = 0; k < 4; ++k)
    {
        double sum = 0.0;
        int count = 0;
        for (int b = 0; b < learnBands; ++b)
        {
            const double f = learnBandFreq (b);
            if (f >= regions[k][0] && f < regions[k][1] && f < 0.45 * fs) { sum += diff[(size_t) b] - meanDiff; ++count; }
        }
        const double corr = count > 0 ? -0.7 * sum / count : 0.0;
        r.eq[(size_t) k] = (float) (std::round (std::clamp (corr, -6.0, 6.0) * 10.0) / 10.0);
    }

    // Resonances: bands that stand out from the surrounding octave of the
    // long-term spectrum (the long-term average hides the notes themselves).
    const double fullDb = toDb (cap.fullPow / n);
    std::vector<std::pair<double, int>> candidates;
    std::array<double, learnBands> excess {};
    for (int b = 0; b < learnBands; ++b)
    {
        const double f = learnBandFreq (b);
        if (f < 80.0 || f > 5000.0) continue;
        double sum = 0.0;
        int count = 0;
        for (int k = -6; k <= 6; ++k)
        {
            if (std::abs (k) <= 1 || b + k < 0 || b + k >= learnBands) continue;
            sum += bandDb[(size_t) (b + k)];
            ++count;
        }
        excess[(size_t) b] = bandDb[(size_t) b] - sum / std::max (1, count);
    }
    for (int b = 1; b < learnBands - 1; ++b)
        if (excess[(size_t) b] > 3.0 && excess[(size_t) b] >= excess[(size_t) (b - 1)] && excess[(size_t) b] >= excess[(size_t) (b + 1)])
            candidates.push_back ({ excess[(size_t) b], b });
    std::sort (candidates.begin(), candidates.end(), std::greater<>());

    std::vector<int> picked;
    for (const auto& [ex, b] : candidates)
    {
        if (picked.size() >= r.resonances.size()) break;
        if (std::any_of (picked.begin(), picked.end(), [b = b] (int p) { return std::abs (p - b) < 3; })) continue;
        auto& res = r.resonances[picked.size()];
        res.freq = (float) learnBandFreq (b);
        res.excessDb = (float) ex;
        res.thresholdDb = (float) (bandDb[(size_t) b] - fullDb - ex);
        picked.push_back (b);
    }

    // DI + Mic: the mic is further from the strings, so it arrives later.
    // Find the delay (and polarity) that lines it up with the DI.
    if (source == 2 && ! cap.capA.empty())
    {
        const auto micSig = unwrapCapture (cap.capA, cap.capWrite, cap.capWrapped);
        const auto diSig  = unwrapCapture (cap.capB, cap.capWrite, cap.capWrapped);
        const int len = (int) std::min (micSig.size(), diSig.size());
        const int maxLag = (int) (0.010 * fs);
        if (len > 4 * maxLag)
        {
            double best = 0.0, energyMic = 0.0, energyDi = 0.0;
            int bestLag = 0;
            for (int i = maxLag; i < len - maxLag; ++i)
            {
                energyMic += (double) micSig[(size_t) i] * micSig[(size_t) i];
                energyDi  += (double) diSig[(size_t) i] * diSig[(size_t) i];
            }
            for (int lag = -maxLag; lag <= maxLag; ++lag)
            {
                double acc = 0.0;
                for (int i = maxLag; i < len - maxLag; ++i)
                    acc += (double) micSig[(size_t) (i + lag)] * diSig[(size_t) i];
                if (std::abs (acc) > std::abs (best)) { best = acc; bestLag = lag; }
            }
            const double norm = std::abs (best) / std::sqrt (energyMic * energyDi + 1.0e-20);
            if (norm > 0.15)
            {
                r.hasAlignment = true;
                r.alignMs = (float) (1000.0 * bestLag / fs);
                r.invertMic = best < 0.0;
            }
        }
    }

    // Human-readable summary for the status line.
    auto signedDb = [] (float v) { return (v >= 0 ? "+" : "") + juce::String (v, 1); };
    auto hz = [] (float f) { return f >= 1000.0f ? juce::String (f / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; };
    r.summary = "Input " + signedDb (r.inputDb) + " dB | Tone " + signedDb (r.eq[0]) + " / " + signedDb (r.eq[1])
              + " / " + signedDb (r.eq[2]) + " / " + signedDb (r.eq[3]) + " dB";
    juce::StringArray res;
    for (const auto& x : r.resonances)
        if (x.freq > 0.0f) res.add (hz (x.freq));
    r.summary += res.isEmpty() ? " | No resonances found" : " | Resonances: " + res.joinIntoString (", ");
    if (source == 2)
        r.summary += r.hasAlignment ? " | Mic delay " + juce::String (r.alignMs, 2) + " ms" + (r.invertMic ? ", polarity flipped" : "")
                                    : " | Could not align DI and mic";
    return r;
}

IrBuildResult buildBodyIr (const juce::File& diFile, const juce::File& micFile, const juce::File& outFile)
{
    IrBuildResult result;
    std::vector<float> di, mic;
    double diRate = 0.0, micRate = 0.0;
    if (! readMono (diFile, di, diRate, result.message, 120.0)) return result;
    if (! readMono (micFile, mic, micRate, result.message, 120.0)) return result;

    // Bring the mic recording (e.g. from a phone) to the DI sample rate.
    if (std::abs (micRate - diRate) > 0.5)
    {
        const double ratio = micRate / diRate;
        std::vector<float> padded (mic);
        padded.resize (mic.size() + 64, 0.0f);
        std::vector<float> resampled ((size_t) ((double) mic.size() / ratio));
        juce::WindowedSincInterpolator interp;
        interp.process (ratio, padded.data(), resampled.data(), (int) resampled.size());
        mic.swap (resampled);
    }
    const double fs = diRate;

    // Coarse alignment by FFT cross-correlation. The two files may start at
    // different moments (up to 10 s apart).
    const size_t corrLen = std::min<size_t> ((size_t) (fs * 20.0), std::min (di.size(), mic.size()));
    if (corrLen < (size_t) (fs * 5.0))
    {
        result.message = "The recordings are too short. Use at least 10 seconds of the same playing.";
        return result;
    }
    int lag = 0;
    double polarity = 1.0;
    {
        Biquad hpA, hpB;
        hpA.setHighPass (fs, 80.0, 0.7071);
        hpB.setHighPass (fs, 80.0, 0.7071);
        const size_t n = nextPow2 (2 * corrLen);
        std::vector<std::complex<float>> a (n), b (n);
        for (size_t i = 0; i < corrLen; ++i)
        {
            a[i] = hpA.process (di[i]);
            b[i] = hpB.process (mic[i]);
        }
        fft (a, false);
        fft (b, false);
        for (size_t k = 0; k < n; ++k) a[k] = std::conj (a[k]) * b[k];
        fft (a, true);

        const int maxLag = (int) std::min<size_t> ((size_t) (fs * 10.0), corrLen - 1);
        float best = 0.0f;
        for (int l = -maxLag; l <= maxLag; ++l)
        {
            const float v = a[(size_t) (l >= 0 ? l : (int) n + l)].real();
            if (std::abs (v) > std::abs (best)) { best = v; lag = l; }
        }
        polarity = best < 0.0f ? -1.0 : 1.0;
    }

    // Transfer function DI -> mic, averaged over many frames (Welch method).
    constexpr size_t frame = 8192, hop = 2048;
    const size_t start = (size_t) std::max (0, -lag);
    const size_t end = (size_t) std::min<int64_t> ((int64_t) di.size(), (int64_t) mic.size() - lag);
    std::vector<double> window (frame);
    for (size_t i = 0; i < frame; ++i) window[i] = 0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) frame);

    std::vector<double> sxx (frame / 2 + 1, 0.0), syy (frame / 2 + 1, 0.0);
    std::vector<std::complex<double>> sxy (frame / 2 + 1);
    int frames = 0;
    for (size_t s = start; s + frame <= end; s += hop)
    {
        double energy = 0.0;
        for (size_t i = 0; i < frame; ++i) energy += (double) di[s + i] * di[s + i];
        if (toDb (energy / frame) < -50.0) continue;

        std::vector<std::complex<double>> x (frame), y (frame);
        for (size_t i = 0; i < frame; ++i)
        {
            x[i] = di[s + i] * window[i];
            y[i] = mic[(size_t) ((int64_t) s + lag) + i] * window[i];
        }
        fft (x, false);
        fft (y, false);
        for (size_t k = 0; k <= frame / 2; ++k)
        {
            sxx[k] += std::norm (x[k]);
            syy[k] += std::norm (y[k]);
            sxy[k] += std::conj (x[k]) * y[k];
        }
        ++frames;
    }
    if (frames < 20)
    {
        result.message = "Not enough overlapping playing was found. Make sure both files are the same take.";
        return result;
    }

    // Magnitude response, 1/6-octave smoothed, with unreliable extremes held flat.
    const size_t half = frame / 2;
    std::vector<double> magPow (half + 1);
    const double eps = 1.0e-6 * std::accumulate (sxx.begin(), sxx.end(), 0.0) / (double) sxx.size();
    for (size_t k = 0; k <= half; ++k)
    {
        const double h = std::abs (sxy[k]) / (sxx[k] + eps);
        magPow[k] = h * h;
    }

    double coherence = 0.0;
    int cohBins = 0;
    std::vector<double> db (half + 1);
    for (size_t k = 1; k <= half; ++k)
    {
        const double f = (double) k * fs / (double) frame;
        const size_t lo = std::max<size_t> (1, (size_t) std::floor ((double) k * std::pow (2.0, -1.0 / 12.0)));
        const size_t hi = std::min (half, (size_t) std::ceil ((double) k * std::pow (2.0, 1.0 / 12.0)));
        double sum = 0.0;
        for (size_t j = lo; j <= hi; ++j) sum += magPow[j];
        db[k] = toDb (sum / (double) (hi - lo + 1));

        if (f >= 200.0 && f <= 4000.0)
        {
            coherence += std::norm (sxy[k]) / (sxx[k] * syy[k] + 1.0e-30);
            ++cohBins;
        }
    }
    coherence /= std::max (1, cohBins);

    const size_t kLo = (size_t) std::ceil (70.0 * frame / fs);
    const size_t kHi = (size_t) std::floor (std::min (14000.0, 0.45 * fs) * frame / fs);
    for (size_t k = 0; k < kLo; ++k) db[k] = db[kLo];
    for (size_t k = kHi + 1; k <= half; ++k) db[k] = db[kHi];

    double mid = 0.0;
    int midBins = 0;
    for (size_t k = 1; k <= half; ++k)
    {
        const double f = (double) k * fs / (double) frame;
        if (f >= 200.0 && f <= 4000.0) { mid += db[k]; ++midBins; }
    }
    mid /= std::max (1, midBins);
    for (auto& v : db) v = std::clamp (v - mid, -30.0, 24.0);

    // Minimum-phase IR via the real cepstrum: short, no pre-ringing, no latency.
    std::vector<std::complex<double>> spec (frame);
    for (size_t k = 0; k <= half; ++k)
    {
        const double lnMag = db[k] * std::log (10.0) / 20.0;
        spec[k] = lnMag;
        if (k > 0 && k < half) spec[frame - k] = lnMag;
    }
    fft (spec, true);
    for (size_t i = 1; i < frame; ++i)
        spec[i] = i < half ? 2.0 * spec[i].real() : (i == half ? spec[i].real() : 0.0);
    spec[0] = spec[0].real();
    fft (spec, false);
    for (auto& v : spec) v = std::exp (v);
    fft (spec, true);

    std::vector<float> ir (4096);
    for (size_t i = 0; i < ir.size(); ++i) ir[i] = (float) (spec[i].real() * polarity);
    fadeTail (ir, 512);
    normaliseMidband (ir, fs);

    const float peak = std::accumulate (ir.begin(), ir.end(), 0.0f, [] (float m, float v) { return std::max (m, std::abs (v)); });
    const float store = peak > 0.9f ? 0.9f / peak : 1.0f;

    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (outFile);
    if (! stream->openedOk())
    {
        result.message = "Cannot write " + outFile.getFullPathName();
        return result;
    }
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), fs, 1, 24, {}, 0));
    if (writer == nullptr)
    {
        result.message = "Cannot create the WAV writer.";
        return result;
    }
    stream.release();   // the writer owns the stream now
    for (auto& v : ir) v *= store;
    const float* channels[] = { ir.data() };
    writer->writeFromFloatArrays (channels, 1, (int) ir.size());
    writer.reset();

    result.ok = true;
    result.file = outFile;
    const double offsetSec = (double) lag / fs;
    result.message = "IR created: " + outFile.getFileName() + " (match quality " + juce::String (juce::roundToInt (coherence * 100.0))
                   + "%, files offset " + juce::String (offsetSec, 2) + " s)";
    if (coherence < 0.5)
        result.message += ". Low match quality: are both files the same take, with little room noise?";
    return result;
}

bool loadIrFile (const juce::File& file, juce::AudioBuffer<float>& ir, double& sampleRate, juce::String& error)
{
    std::vector<float> h;
    if (! readMono (file, h, sampleRate, error, 10.0)) return false;
    if (h.size() > (size_t) sampleRate)
    {
        h.resize ((size_t) sampleRate);
        fadeTail (h, 256);
    }
    normaliseMidband (h, sampleRate);
    ir.setSize (1, (int) h.size());
    ir.copyFrom (0, 0, h.data(), (int) h.size());
    return true;
}
} // namespace gs
