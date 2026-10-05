#include "ai/VoiceFeatures.h"
#include "dsp/Biquad.h"
#include "dsp/PitchCorrector.h"
#include "dsp/ProEq.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <future>
#include <numeric>
#include <thread>

namespace vs::ai
{
namespace
{
constexpr double tiny = 1.0e-20;
inline double toDb (double p) { return 10.0 * std::log10 (p + tiny); }
inline double midiOf (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
inline bool cancelled (const std::atomic<bool>* c) { return c != nullptr && c->load(); }

float percentile (std::vector<float> v, double q)
{
    if (v.empty()) return 0.0f;
    const auto k = (size_t) std::clamp (q * (double) (v.size() - 1), 0.0, (double) (v.size() - 1));
    std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) k, v.end());
    return v[k];
}

int fftOrderFor (double seconds, double fs)
{
    return std::clamp ((int) std::lround (std::log2 (seconds * fs)), 8, 15);
}

// Power spectrum of one Hann-windowed frame, and its mapping onto the analysis bands.
class FramePower
{
public:
    FramePower (int order, double sampleRate) : fft (order), size (1 << order), fs (sampleRate)
    {
        window.resize ((size_t) size);
        double wp = 0.0;
        for (int i = 0; i < size; ++i)
        {
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (i + 0.5) / size));
            wp += (double) window[(size_t) i] * window[(size_t) i];
        }
        norm = 2.0 / (wp * size);   // one-sided power, independent of the frame length
        buffer.resize ((size_t) size * 2);
        power.resize ((size_t) size / 2 + 1);

        // Sparse band weights: wide bands sum their bins, narrow (low) bands sample the interpolated density.
        const double df = fs / size;
        for (int b = 0; b < Bands::count; ++b)
        {
            const double fc = Bands::freq (b), lo = fc * std::pow (2.0, -0.5 / Bands::perOctave), hi = fc * std::pow (2.0, 0.5 / Bands::perOctave);
            std::vector<std::pair<int, float>> w;
            if (hi < 0.49 * fs)
            {
                if (hi - lo >= 3.0 * df)
                {
                    for (int k = (int) std::ceil (lo / df); k <= (int) std::floor (hi / df); ++k) w.push_back ({ k, 1.0f });
                }
                else
                    for (int j = 0; j < 4; ++j)
                    {
                        const double p = (lo + (j + 0.5) * (hi - lo) / 4.0) / df;
                        const int k0 = (int) std::floor (p);
                        const double frac = p - k0, share = (hi - lo) / df / 4.0;
                        w.push_back ({ k0, (float) ((1.0 - frac) * share) });
                        w.push_back ({ k0 + 1, (float) (frac * share) });
                    }
            }
            bandWeights.push_back (std::move (w));
        }
    }

    int getSize() const { return size; }

    // Frame centred at `centre` (zero outside the signal).
    const std::vector<float>& compute (const std::vector<float>& x, int64_t centre)
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        const int64_t start = centre - size / 2;
        for (int i = 0; i < size; ++i)
        {
            const int64_t k = start + i;
            if (k >= 0 && k < (int64_t) x.size()) buffer[(size_t) i] = x[(size_t) k] * window[(size_t) i];
        }
        fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
        for (size_t k = 0; k < power.size(); ++k) power[k] = (float) ((double) buffer[k] * buffer[k] * norm);
        return power;
    }

    double binHz() const { return fs / size; }

    void addToBands (std::vector<double>& acc) const
    {
        for (int b = 0; b < Bands::count; ++b)
        {
            double s = 0.0;
            for (const auto& [k, w] : bandWeights[(size_t) b])
                if (k >= 0 && k < (int) power.size()) s += w * power[(size_t) k];
            acc[(size_t) b] += s;
        }
    }

private:
    juce::dsp::FFT fft;
    int size;
    double fs, norm = 1.0;
    std::vector<float> window, buffer, power;
    std::vector<std::vector<std::pair<int, float>>> bandWeights;
};

Spectrum toSpectrum (const std::vector<double>& acc, int frames, double fs)
{
    Spectrum s;
    for (int b = 0; b < Bands::count; ++b)
        s[(size_t) b] = frames > 0 && Bands::freq (b) * std::pow (2.0, 0.5 / Bands::perOctave) < 0.49 * fs && acc[(size_t) b] > 0.0
                          ? (float) toDb (acc[(size_t) b] / frames) : emptyDb;
    return s;
}

// Frames whose neighbours (+-purity) share their class: clean examples for the long-term spectra.
std::vector<int> pureFrames (const Features& f, FrameClass wanted, int purity, int step)
{
    std::vector<int> out;
    const int n = (int) f.classes.size();
    for (int i = purity; i < n - purity; i += step)
    {
        bool ok = true;
        for (int k = -purity; k <= purity && ok; ++k) ok = f.classes[(size_t) (i + k)] == wanted;
        if (ok) out.push_back (i);
    }
    return out;
}

Spectrum spectrumOf (const std::vector<float>& x, const std::vector<int>& frames, int hop, int latency, double fs, int order)
{
    if (frames.empty())
    {
        Spectrum s;
        s.fill (emptyDb);
        return s;
    }
    FramePower fp (order, fs);
    std::vector<double> acc ((size_t) Bands::count, 0.0);
    for (int i : frames)
    {
        fp.compute (x, (int64_t) i * hop + latency);
        fp.addToBands (acc);
    }
    return toSpectrum (acc, (int) frames.size(), fs);
}

int longOrder (double fs) { return fftOrderFor (0.085, fs); }

// K-weighting (ITU-R BS.1770 shape) for the sibilance measure.
struct KWeight
{
    gs::Biquad shelf, hp;
    explicit KWeight (double fs)
    {
        EqDesign::shelf (shelf, fs, 1681.97, 0.7071, 4.0, true);
        hp.setHighPass (fs, 38.13, 0.5003);
    }
    float process (float x) { return (float) hp.process (shelf.process (x)); }
};

// Per-frame K-weighted power (20 ms windows centred on the frames).
std::vector<double> kFramePower (const std::vector<float>& x, int frames, int hop, int latency, double fs)
{
    KWeight k (fs);
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = k.process (x[i]);
    std::vector<double> prefix (y.size() + 1, 0.0);
    for (size_t i = 0; i < y.size(); ++i) prefix[i + 1] = prefix[i] + (double) y[i] * y[i];
    std::vector<double> out ((size_t) frames, 0.0);
    for (int i = 0; i < frames; ++i)
    {
        const int64_t c = (int64_t) i * hop + latency;
        const int64_t a = std::clamp<int64_t> (c - hop, 0, (int64_t) y.size()), b = std::clamp<int64_t> (c + hop, 0, (int64_t) y.size());
        out[(size_t) i] = b > a ? (prefix[(size_t) b] - prefix[(size_t) a]) / (double) (b - a) : 0.0;
    }
    return out;
}

// Krumhansl-Kessler key profiles.
constexpr double majorProfile[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
constexpr double minorProfile[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

double keyCorrelation (const std::array<double, 12>& hist, const double* profile, int key)
{
    double mh = 0.0, mp = 0.0;
    for (int i = 0; i < 12; ++i) { mh += hist[(size_t) i]; mp += profile[i]; }
    mh /= 12.0; mp /= 12.0;
    double num = 0.0, dh = 0.0, dp = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        const double h = hist[(size_t) ((i + key) % 12)] - mh, p = profile[i] - mp;
        num += h * p; dh += h * h; dp += p * p;
    }
    return num / std::sqrt (dh * dp + tiny);
}

// A held note: consecutive voiced frames that stay within +-80 cents of their running centre.
struct HeldNote { int first = 0, last = 0; float centreMidi = 0; };

std::vector<HeldNote> findHeldNotes (const Features& f)
{
    std::vector<HeldNote> notes;
    const int n = (int) f.classes.size();
    int i = 0;
    while (i < n)
    {
        if (f.classes[(size_t) i] != FrameClass::voiced || f.f0[(size_t) i] <= 0.0f) { ++i; continue; }
        HeldNote h;
        h.first = i;
        double sum = midiOf (f.f0[(size_t) i]);
        int count = 1;
        int j = i + 1;
        for (; j < n; ++j)
        {
            if (f.classes[(size_t) j] != FrameClass::voiced || f.f0[(size_t) j] <= 0.0f) break;
            const double m = midiOf (f.f0[(size_t) j]);
            if (std::abs (m - sum / count) > 0.8) break;
            sum += m;
            ++count;
        }
        h.last = j - 1;
        if (count >= 15)   // 150 ms
        {
            std::vector<float> m;
            for (int k = h.first; k <= h.last; ++k) m.push_back ((float) midiOf (f.f0[(size_t) k]));
            h.centreMidi = percentile (m, 0.5);
            notes.push_back (h);
        }
        i = j;
    }
    return notes;
}

void analysePitch (Features& f)
{
    std::vector<float> voicedF0;
    for (size_t i = 0; i < f.classes.size(); ++i)
        if (f.classes[i] == FrameClass::voiced && f.f0[i] > 0.0f) voicedF0.push_back (f.f0[i]);
    if (voicedF0.size() < 50) return;
    f.lowF0 = percentile (voicedF0, 0.05);
    f.medianF0 = percentile (voicedF0, 0.5);
    f.highF0 = percentile (voicedF0, 0.95);
    f.rangeSemis = (float) (12.0 * std::log2 (f.highF0 / f.lowF0));

    const auto notes = findHeldNotes (f);
    {
        // Steadily held notes (>= 250 ms within +-0.6 semitone of their running centre): singing has many, rap almost none.
        int held = 0;
        const int n = (int) f.classes.size();
        int i = 0;
        while (i < n)
        {
            if (f.classes[(size_t) i] != FrameClass::voiced || f.f0[(size_t) i] <= 0.0f) { ++i; continue; }
            double sum = midiOf (f.f0[(size_t) i]);
            int count = 1, j = i + 1;
            for (; j < n && f.classes[(size_t) j] == FrameClass::voiced && f.f0[(size_t) j] > 0.0f; ++j)
            {
                const double m = midiOf (f.f0[(size_t) j]);
                if (std::abs (m - sum / count) > 0.6) break;
                sum += m;
                ++count;
            }
            if (count >= 25) held += count;
            i = j;
        }
        f.stability = (float) held / (float) voicedF0.size();
    }

    // Tuning offset: circular mean of the held notes' distance from the A4 = 440 Hz grid.
    double c = 0.0, s = 0.0, w = 0.0;
    for (const auto& h : notes)
    {
        const double dev = (h.centreMidi - std::round (h.centreMidi)) * 100.0;
        const double len = h.last - h.first + 1, ang = 2.0 * juce::MathConstants<double>::pi * dev / 100.0;
        c += len * std::cos (ang);
        s += len * std::sin (ang);
        w += len;
    }
    if (w > 0.0)
    {
        f.tuningCents = (float) (std::atan2 (s, c) * 100.0 / (2.0 * juce::MathConstants<double>::pi));
        f.tuningStrength = (float) (std::sqrt (c * c + s * s) / w);
    }
    // Only trust a different reference when it is clear, consistent and far enough from 440 Hz;
    // a singer who is simply out of tune must not move the grid.
    if (notes.size() >= 6 && f.tuningStrength >= 0.75f && std::abs (f.tuningCents) >= 15.0f)
        f.refHz = (float) std::clamp (440.0 * std::pow (2.0, f.tuningCents / 1200.0), 430.0, 450.0);
    const double offset = 1200.0 * std::log2 (f.refHz / 440.0) / 100.0;   // semitones

    // Intonation and key on the (reference-corrected) grid.
    std::vector<float> devs;
    std::array<double, 12> hist {};
    for (const auto& h : notes)
    {
        const double m = h.centreMidi - offset;
        const double nearest = std::round (m);
        devs.push_back ((float) std::abs ((m - nearest) * 100.0));
        hist[(size_t) (((int) nearest % 12 + 12) % 12)] += h.last - h.first + 1;
    }
    f.intonationCents = percentile (devs, 0.5);
    const double total = std::accumulate (hist.begin(), hist.end(), 0.0);
    if (total >= 60.0)
    {
        double best = -2.0, second = -2.0;
        for (int k = 0; k < 12; ++k)
            for (int mode = 0; mode < 2; ++mode)
            {
                const double r = keyCorrelation (hist, mode ? minorProfile : majorProfile, k);
                if (r > best) { second = best; best = r; f.key = k; f.minor = mode == 1; }
                else if (r > second) second = r;
            }
        f.keyConfidence = (float) std::max (0.0, best - second);
        if (best < 0.55) f.key = -1;
    }

    // Vibrato on long notes: oscillation of 4-8 Hz around a slow trend.
    int withVibrato = 0, longNotes = 0;
    std::vector<float> rates, depths;
    for (const auto& h : notes)
    {
        const int len = h.last - h.first + 1;
        if (len < 40) continue;
        ++longNotes;
        std::vector<double> cents ((size_t) len);
        for (int k = 0; k < len; ++k) cents[(size_t) k] = midiOf (f.f0[(size_t) (h.first + k)]) * 100.0;
        std::vector<double> resid ((size_t) len);
        for (int k = 0; k < len; ++k)
        {
            double sum = 0.0;
            int cnt = 0;
            for (int j = std::max (0, k - 12); j <= std::min (len - 1, k + 12); ++j) { sum += cents[(size_t) j]; ++cnt; }
            resid[(size_t) k] = cents[(size_t) k] - sum / cnt;
        }
        int crossings = 0;
        double sq = 0.0;
        for (int k = 1; k < len; ++k)
        {
            if ((resid[(size_t) k - 1] < 0.0) != (resid[(size_t) k] < 0.0)) ++crossings;
            sq += resid[(size_t) k] * resid[(size_t) k];
        }
        const double rate = crossings / 2.0 / (len * 0.01), depth = std::sqrt (sq / len) * std::sqrt (2.0);
        if (rate >= 4.0 && rate <= 8.5 && depth >= 12.0)
        {
            ++withVibrato;
            rates.push_back ((float) rate);
            depths.push_back ((float) depth);
        }
    }
    if (longNotes > 0) f.vibratoShare = (float) withVibrato / (float) longNotes;
    f.vibratoRate = percentile (rates, 0.5);
    f.vibratoDepth = percentile (depths, 0.5);
}

void analyseHum (Features& f, const std::vector<float>& x)
{
    // Mains hum is judged in the pauses only (a low voice has its own energy at 100-150 Hz), with
    // analysis windows that lie completely inside a pause.
    const int order = fftOrderFor (0.34, f.fs);
    FramePower fp (order, f.fs);
    const int size = fp.getSize();
    std::vector<double> acc ((size_t) size / 2 + 1, 0.0);
    int used = 0;
    const int n = (int) f.classes.size();
    int i = 0;
    while (i < n)
    {
        if (f.classes[(size_t) i] != FrameClass::silence) { ++i; continue; }
        int j = i;
        while (j < n && f.classes[(size_t) j] == FrameClass::silence) ++j;
        const int64_t a = (int64_t) (i + 1) * f.hop, b = (int64_t) (j - 1) * f.hop;   // a frame of margin
        for (int64_t start = a; start + size <= b; start += size / 4)
        {
            const auto& p = fp.compute (x, start + size / 2);
            for (size_t k = 0; k < acc.size(); ++k) acc[k] += p[k];
            ++used;
        }
        i = j;
    }
    if (used < 2) return;
    const double df = fp.binHz();
    auto prominence = [&] (double hz)
    {
        const int c = (int) std::lround (hz / df);
        double peak = 0.0;
        for (int k = c - 1; k <= c + 1; ++k) if (k > 0 && k < (int) acc.size()) peak = std::max (peak, acc[(size_t) k]);
        std::vector<float> around;
        for (int k = (int) ((hz - 16.0) / df); k <= (int) ((hz + 16.0) / df); ++k)
            if (k > 0 && k < (int) acc.size() && std::abs (k * df - hz) > 5.0) around.push_back ((float) acc[(size_t) k]);
        const double ref = percentile (around, 0.5);
        return (float) (toDb (peak) - toDb (ref));
    };
    float bestSum = 0.0f;
    for (double base : { 50.0, 60.0 })
    {
        std::array<float, 4> p {};
        float sum = 0.0f, best = 0.0f;
        for (int h = 1; h <= 4; ++h)
        {
            p[(size_t) h - 1] = prominence (base * h);
            sum += std::max (0.0f, p[(size_t) h - 1]);
            best = std::max (best, p[(size_t) h - 1]);
        }
        f.debug.add ("hum " + juce::String (base) + " Hz: " + juce::String (p[0], 1) + " / " + juce::String (p[1], 1) + " / " + juce::String (p[2], 1) + " / " + juce::String (p[3], 1));
        if (best >= 10.0f && sum > bestSum)
        {
            bestSum = sum;
            f.humHz = (float) base;
            f.humProminence = p;
        }
    }
}

void analyseRoom (Features& f)
{
    // Reverb time from the late decay after sung notes (like T20 in room acoustics): skip the first
    // 10 dB of the fall (the direct voice dying away), then fit a straight line to what follows.
    // A dry voice drops to the noise floor within 30-50 ms, so it leaves nothing to fit. A room leaves
    // a long, straight (in dB) decay that is the same after every phrase.
    std::vector<float> rts;
    const int n = (int) f.classes.size();
    for (int i = 10; i < n - 100; ++i)
    {
        if (f.classes[(size_t) i] != FrameClass::voiced) continue;
        const float start = f.frameDb[(size_t) i];
        bool peak = start - f.floorDb >= 30.0f;
        for (int k = i - 5; k <= i + 3 && peak; ++k) peak = f.frameDb[(size_t) k] <= start + 0.5f;
        if (! peak) continue;
        int k0 = -1;
        for (int k = 1; k <= 30; ++k)
        {
            if (f.frameDb[(size_t) (i + k)] > start + 0.5f) break;
            if (f.frameDb[(size_t) (i + k)] <= start - 10.0f) { k0 = k; break; }
        }
        if (k0 < 0 || f.frameDb[(size_t) (i + k0)] - f.floorDb < 15.0f) continue;
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0, syy = 0.0;
        int count = 0;
        float lowest = f.frameDb[(size_t) (i + k0)];
        for (int k = k0; k <= k0 + 60 && i + k < n; ++k)
        {
            const float db = f.frameDb[(size_t) (i + k)];
            if (db < f.floorDb + 6.0f || db > lowest + 3.0f) break;
            lowest = std::min (lowest, db);
            sx += k; sy += db; sxx += (double) k * k; sxy += k * (double) db; syy += (double) db * db;
            ++count;
        }
        if (count >= 12)
        {
            const double slope = (count * sxy - sx * sy) / (count * sxx - sx * sx);   // dB per frame
            const double r = (count * sxy - sx * sy) / std::sqrt ((count * sxx - sx * sx) * (count * syy - sy * sy) + 1.0e-12);
            if (slope < -0.05 && r * r >= 0.9) rts.push_back ((float) (60.0 / (-slope * 100.0)));
        }
        i += k0 + count;   // one measurement per decay
    }
    {
        juce::String line = "room decays:";
        for (float r : rts) line << " " << juce::String (r, 2);
        f.debug.add (line);
    }
    // A room gives the same decay every time; a singer's fade-outs do not.
    if (rts.size() >= 3)
    {
        const float med = percentile (rts, 0.5), q1 = percentile (rts, 0.25), q3 = percentile (rts, 0.75);
        if (q3 - q1 <= 0.5f * med) f.roomDecaySec = std::min (3.0f, med);
    }
}

// Spectral envelope sampled at the harmonics of each voiced frame and averaged over many notes.
// Harmonics and moving formants average out; a fixed resonance of the mic or room stays as a narrow peak.
Spectrum harmonicEnvelope (const Features& f, const std::vector<float>& x, const std::vector<int>& frames, int order)
{
    Spectrum env;
    env.fill (emptyDb);
    if (frames.empty()) return env;
    FramePower fp (order, f.fs);
    const double df = fp.binHz(), top = std::min (12000.0, 0.45 * f.fs);
    std::vector<double> sum ((size_t) Bands::count, 0.0), count ((size_t) Bands::count, 0.0);
    std::vector<std::pair<double, double>> points;
    for (int i : frames)
    {
        const double f0 = f.f0[(size_t) i];
        if (f0 <= 0.0) continue;
        const auto& p = fp.compute (x, (int64_t) i * f.hop);
        points.clear();
        double mean = 0.0;
        int meanN = 0;
        for (int k = 1; k * f0 < top; ++k)
        {
            const double hzk = k * f0;
            const int lo = std::max (1, (int) std::floor ((hzk - 0.25 * f0) / df)), hi = std::min ((int) p.size() - 1, (int) std::ceil ((hzk + 0.25 * f0) / df));
            double peak = 0.0;
            for (int b = lo; b <= hi; ++b) peak = std::max (peak, (double) p[(size_t) b]);
            const double l = toDb (peak);
            points.push_back ({ hzk, l });
            if (hzk >= 300.0 && hzk <= 3000.0) { mean += l; ++meanN; }
        }
        if (points.size() < 4 || meanN == 0) continue;
        mean /= meanN;
        for (size_t k = 1; k < points.size(); ++k)
        {
            const double fa = points[k - 1].first, fb = points[k].first;
            const int ba = (int) std::ceil (Bands::position (fa)), bb = (int) std::floor (Bands::position (fb));
            for (int b = std::max (0, ba); b <= std::min (Bands::count - 1, bb); ++b)
            {
                const double t = std::log2 (Bands::freq (b) / fa) / std::log2 (fb / fa);
                sum[(size_t) b] += points[k - 1].second + t * (points[k].second - points[k - 1].second) - mean;
                count[(size_t) b] += 1.0;
            }
        }
    }
    for (int b = 0; b < Bands::count; ++b)
        if (count[(size_t) b] >= 20.0) env[(size_t) b] = (float) (sum[(size_t) b] / count[(size_t) b]);
    return env;
}

void analyseResonances (Features& f, const std::vector<float>& x)
{
    const int order = fftOrderFor (0.085, f.fs);
    const auto voicedFrames = pureFrames (f, FrameClass::voiced, 2, 2);
    std::vector<float> levels;
    for (int i : voicedFrames) levels.push_back (f.frameDb[(size_t) i]);
    const float loudThr = percentile (levels, 0.7), softThr = percentile (levels, 0.3);
    std::vector<int> loud, soft;
    std::array<std::vector<int>, 3> groups;
    for (int i : voicedFrames)
    {
        if (f.frameDb[(size_t) i] >= loudThr) loud.push_back (i);
        else if (f.frameDb[(size_t) i] <= softThr) soft.push_back (i);
        if (f.pitchGroups >= 2 && f.f0[(size_t) i] > 0.0f)
        {
            const float m = (float) midiOf (f.f0[(size_t) i]);
            int g = 0;
            for (int k = 1; k < f.pitchGroups; ++k)
                if (std::abs (m - f.pitchGroupMidi[(size_t) k]) < std::abs (m - f.pitchGroupMidi[(size_t) g])) g = k;
            groups[(size_t) g].push_back (i);
        }
    }
    auto envJob = std::async (std::launch::async, [&] { return harmonicEnvelope (f, x, voicedFrames, order); });
    auto loudJob = std::async (std::launch::async, [&] { return harmonicEnvelope (f, x, loud, order); });
    auto softJob = std::async (std::launch::async, [&] { return harmonicEnvelope (f, x, soft, order); });
    std::array<std::future<Spectrum>, 3> groupJobs;
    for (int g = 0; g < f.pitchGroups; ++g)
        groupJobs[(size_t) g] = std::async (std::launch::async, [&, g] { return harmonicEnvelope (f, x, groups[(size_t) g], order); });
    const auto env = envJob.get(), envLoud = loudJob.get(), envSoft = softJob.get();
    std::array<Spectrum, 3> envGroup;
    for (int g = 0; g < f.pitchGroups; ++g) envGroup[(size_t) g] = groupJobs[(size_t) g].get();

    // Prominence over a 2/3-octave median baseline.
    auto prominenceOf = [] (const Spectrum& s)
    {
        Spectrum p;
        p.fill (0.0f);
        for (int b = 0; b < Bands::count; ++b)
        {
            if (s[(size_t) b] <= emptyDb + 1.0f) continue;
            std::vector<float> around;
            for (int k = b - 8; k <= b + 8; ++k)
                if (k >= 0 && k < Bands::count && s[(size_t) k] > emptyDb + 1.0f) around.push_back (s[(size_t) k]);
            if (around.size() >= 9) p[(size_t) b] = s[(size_t) b] - percentile (around, 0.5);
        }
        return p;
    };
    const auto prom = prominenceOf (env), promLoud = prominenceOf (envLoud), promSoft = prominenceOf (envSoft);
    const auto promUnvoiced = prominenceOf (f.unvoiced);
    const bool haveUnvoiced = f.sibilantSec + f.breathSec > 0.4f;
    std::array<Spectrum, 3> promGroup;
    for (int g = 0; g < f.pitchGroups; ++g) promGroup[(size_t) g] = prominenceOf (envGroup[(size_t) g]);

    std::vector<Resonance> found;
    const double top = std::min (9000.0, 0.42 * f.fs);
    for (int b = 1; b < Bands::count - 1; ++b)
    {
        const double hz = Bands::freq (b);
        const float pk = prom[(size_t) b];
        if (hz < 150.0 || hz > top || pk < 3.0f || pk < prom[(size_t) b - 1] || pk < prom[(size_t) b + 1]) continue;
        // Width at half the prominence: mic and room resonances are narrow, formants are broad.
        int lo = b, hi = b;
        while (lo > 0 && prom[(size_t) lo - 1] > pk * 0.5f && b - lo < 12) --lo;
        while (hi < Bands::count - 1 && prom[(size_t) hi + 1] > pk * 0.5f && hi - b < 12) ++hi;
        const double widthOct = (double) (hi - lo + 1) / Bands::perOctave;
        if (widthOct > (pk >= 6.0f ? 0.3 : 0.22)) continue;

        auto near = [&] (const Spectrum& s) { return std::max ({ s[(size_t) b - 1], s[(size_t) b], s[(size_t) b + 1] }); };
        int groupsWithPeak = 0;
        for (int g = 0; g < f.pitchGroups; ++g) if (near (promGroup[(size_t) g]) >= 0.5f * pk) ++groupsWithPeak;
        float conf = 0.5f;
        if (pk >= 5.0f) conf += 0.2f;
        if (f.pitchGroups >= 2 && groupsWithPeak >= 2) conf += 0.2f;
        if (f.pitchGroups >= 2 && groupsWithPeak <= 1) conf -= 0.3f;   // only one register shows it: a formant of those notes
        if (haveUnvoiced && hz >= 1000.0 && near (promUnvoiced) >= 2.0f) conf += 0.2f;
        if (conf < 0.6f) continue;

        const double r = std::pow (2.0, std::max (widthOct, 1.0 / 24.0));
        Resonance res;
        res.freq = (float) hz;
        res.excessDb = pk;
        res.q = (float) std::clamp (std::sqrt (r) / (r - 1.0), 2.0, 16.0);
        res.levelDependent = near (promLoud) - near (promSoft) >= 2.0f;
        res.confidence = std::min (1.0f, conf);
        found.push_back (res);
    }
    std::sort (found.begin(), found.end(), [] (const Resonance& a, const Resonance& b) { return a.excessDb * a.confidence > b.excessDb * b.confidence; });
    for (const auto& r : found)
    {
        if (f.resonances.size() >= 4) break;
        const bool tooClose = std::any_of (f.resonances.begin(), f.resonances.end(), [&] (const Resonance& q) { return std::abs (std::log2 (q.freq / r.freq)) < 1.0 / 6.0; });
        if (! tooClose) f.resonances.push_back (r);
    }
}
} // namespace

float spectrumAt (const Spectrum& s, double freq)
{
    const double p = std::clamp (Bands::position (freq), 0.0, (double) Bands::count - 1.0);
    const int i = std::min ((int) p, Bands::count - 2);
    const double t = p - i;
    const float a = s[(size_t) i], b = s[(size_t) i + 1];
    if (a <= emptyDb + 1.0f) return b;
    if (b <= emptyDb + 1.0f) return a;
    return (float) (a + (b - a) * t);
}

Spectrum smoothSpectrum (const Spectrum& s, double halfWidthOct)
{
    const int half = std::max (0, (int) std::lround (halfWidthOct * Bands::perOctave));
    Spectrum out;
    for (int b = 0; b < Bands::count; ++b)
    {
        double sum = 0.0;
        int n = 0;
        for (int k = std::max (0, b - half); k <= std::min (Bands::count - 1, b + half); ++k)
            if (s[(size_t) k] > emptyDb + 1.0f) { sum += std::pow (10.0, s[(size_t) k] / 10.0); ++n; }
        out[(size_t) b] = n > 0 && s[(size_t) b] > emptyDb + 1.0f ? (float) toDb (sum / n) : emptyDb;
    }
    return out;
}

float bandLevel (const Spectrum& s, double fromHz, double toHz)
{
    double sum = 0.0;
    int n = 0;
    for (int b = 0; b < Bands::count; ++b)
    {
        const double f = Bands::freq (b);
        if (f >= fromHz && f <= toHz && s[(size_t) b] > emptyDb + 1.0f) { sum += std::pow (10.0, s[(size_t) b] / 10.0); ++n; }
    }
    return n > 0 ? (float) toDb (sum / n) : emptyDb;
}

juce::String noteName (float midi)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int n = (int) std::lround (midi);
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1);
}

Features analyse (const Recording& rec, const std::atomic<bool>* cancel)
{
    Features f;
    f.fs = rec.sampleRate;
    f.hop = std::max (1, (int) std::lround (0.01 * f.fs));
    const auto& x = rec.voice;
    const int frames = (int) (x.size() / (size_t) f.hop);
    if (frames < 300)
    {
        f.problem = "The take is too short. Sing for about 15 seconds while ANALYZE runs.";
        return f;
    }

    // --- Levels, clipping, DC ----------------------------------------------------------
    double sum = 0.0;
    float peak = 0.0f;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const float a = std::abs (x[i]);
        peak = std::max (peak, a);
        sum += x[i];
        if (a >= 0.985f && i > 0 && std::abs (x[i - 1]) >= 0.985f) ++f.clippedSamples;
    }
    f.dcOffset = (float) (sum / (double) x.size());
    f.peakDb = (float) (20.0 * std::log10 (peak + 1.0e-9));
    std::vector<double> prefix (x.size() + 1, 0.0);
    for (size_t i = 0; i < x.size(); ++i) prefix[i + 1] = prefix[i] + (double) (x[i] - f.dcOffset) * (x[i] - f.dcOffset);
    f.frameDb.resize ((size_t) frames);
    for (int i = 0; i < frames; ++i)
    {
        const int64_t c = (int64_t) i * f.hop, a = std::max<int64_t> (0, c - f.hop), b = std::min<int64_t> ((int64_t) x.size(), c + f.hop);
        f.frameDb[(size_t) i] = (float) toDb ((prefix[(size_t) b] - prefix[(size_t) a]) / (double) std::max<int64_t> (1, b - a));
    }
    const float top = percentile (f.frameDb, 0.98);
    f.floorDb = percentile (f.frameDb, 0.05);
    const bool pauses = top - f.floorDb >= 20.0f;
    const float activeThr = pauses ? std::max (f.floorDb + 10.0f, top - 45.0f) : top - 40.0f;
    if (top < -70.0f)
    {
        f.problem = "The take is silent. Check that the microphone is connected and the track is armed.";
        return f;
    }

    // --- Pitch (on a level-normalised copy, so quiet takes are tracked too) ---------------
    const float norm = (float) std::pow (10.0, std::clamp (-12.0 - top, -20.0, 40.0) / 20.0);
    f.f0.assign ((size_t) frames, 0.0f);
    f.clarity.assign ((size_t) frames, 0.0f);
    {
        const int workers = std::clamp ((int) std::thread::hardware_concurrency(), 1, 8);
        std::vector<std::future<void>> jobs;
        for (int w = 0; w < workers; ++w)
            jobs.push_back (std::async (std::launch::async, [&, w]
            {
                YinDetector yin;
                yin.prepare (f.fs, 55.0, 1100.0);
                const int win = yin.windowSize();
                std::vector<float> seg ((size_t) win);
                for (int i = w * frames / workers; i < (w + 1) * frames / workers; ++i)
                {
                    if (f.frameDb[(size_t) i] < activeThr) continue;
                    const int64_t start = (int64_t) i * f.hop - win / 2;
                    for (int k = 0; k < win; ++k)
                    {
                        const int64_t pos = start + k;
                        seg[(size_t) k] = pos >= 0 && pos < (int64_t) x.size() ? x[(size_t) pos] * norm : 0.0f;
                    }
                    float hz = 0.0f, cl = 0.0f;
                    if (yin.detect (seg.data(), hz, cl)) { f.f0[(size_t) i] = hz; f.clarity[(size_t) i] = cl; }
                    if ((i & 255) == 0 && cancelled (cancel)) return;
                }
            }));
        for (auto& j : jobs) j.get();
        if (cancelled (cancel)) return f;
    }

    // --- Short-time spectral shape per frame --------------------------------------------
    FramePower shortFft (fftOrderFor (0.0213, f.fs), f.fs);
    const double df = shortFft.binHz();
    std::vector<float> hfRatio ((size_t) frames, 0.0f), lfRatio ((size_t) frames, 0.0f), centroid ((size_t) frames, 0.0f), flatness ((size_t) frames, 0.0f);
    for (int i = 0; i < frames; ++i)
    {
        if (f.frameDb[(size_t) i] < activeThr) continue;
        const auto& p = shortFft.compute (x, (int64_t) i * f.hop);
        double total = 0.0, hf = 0.0, lf = 0.0, cent = 0.0, logSum = 0.0, linSum = 0.0;
        int flatN = 0;
        for (size_t k = 1; k < p.size(); ++k)
        {
            const double hz = k * df, v = p[k];
            total += v;
            cent += v * hz;
            if (hz >= 4000.0) hf += v;
            if (hz < 150.0) lf += v;
            if (hz >= 300.0 && hz <= 8000.0) { logSum += std::log (v + 1.0e-20); linSum += v; ++flatN; }
        }
        if (total <= 0.0) continue;
        hfRatio[(size_t) i] = (float) (hf / total);
        lfRatio[(size_t) i] = (float) (lf / total);
        centroid[(size_t) i] = (float) (cent / total);
        if (flatN > 0 && linSum > 0.0) flatness[(size_t) i] = (float) (std::exp (logSum / flatN) / (linSum / flatN));
    }
    if (cancelled (cancel)) return f;

    // --- Frame classes ---------------------------------------------------------------------
    f.classes.assign ((size_t) frames, FrameClass::noise);
    std::vector<float> voicedLevels;
    for (int i = 0; i < frames; ++i)
    {
        const float db = f.frameDb[(size_t) i];
        const bool active = db >= activeThr;
        if (! active)
        {
            f.classes[(size_t) i] = pauses && db < f.floorDb + 6.0f ? FrameClass::silence : FrameClass::noise;
            continue;
        }
        const float hz = f.f0[(size_t) i];
        if (f.clarity[(size_t) i] >= 0.7f && hz >= 55.0f && hz <= 1100.0f && hfRatio[(size_t) i] < 0.5f)
        {
            f.classes[(size_t) i] = FrameClass::voiced;
            voicedLevels.push_back (db);
        }
        else if (hfRatio[(size_t) i] >= 0.45f && centroid[(size_t) i] >= 3000.0f)
            f.classes[(size_t) i] = FrameClass::sibilant;
        else if (lfRatio[(size_t) i] >= 0.5f && i >= 2 && db - f.frameDb[(size_t) i - 2] >= 10.0f)
            f.classes[(size_t) i] = FrameClass::plosive;
        else
            f.classes[(size_t) i] = FrameClass::unvoiced;
    }
    f.voicedSec = (float) voicedLevels.size() * 0.01f;
    if (f.voicedSec < 4.0f)
    {
        f.problem = "Not enough singing was detected. Sing (not only speak or whisper) for about 15 seconds.";
        return f;
    }
    f.voicedDb = percentile (voicedLevels, 0.5);
    f.softDb = percentile (voicedLevels, 0.2);
    f.loudDb = percentile (voicedLevels, 0.9);
    {
        double p = 0.0;
        for (float v : voicedLevels) p += std::pow (10.0, v / 10.0);
        f.voicedPowerDb = (float) toDb (p / (double) voicedLevels.size());
    }
    // Breaths: quiet, noisy, unvoiced.
    for (int i = 0; i < frames; ++i)
        if (f.classes[(size_t) i] == FrameClass::unvoiced && f.frameDb[(size_t) i] < f.voicedDb - 10.0f && flatness[(size_t) i] >= 0.15f)
            f.classes[(size_t) i] = FrameClass::breath;

    int act = 0, sil = 0, sib = 0, br = 0;
    for (auto c : f.classes)
    {
        act += c != FrameClass::silence && c != FrameClass::noise;
        sil += c == FrameClass::silence;
        sib += c == FrameClass::sibilant;
        br += c == FrameClass::breath;
    }
    f.activeSec = act * 0.01f;
    f.silenceSec = sil * 0.01f;
    f.sibilantSec = sib * 0.01f;
    f.breathSec = br * 0.01f;
    f.snrDb = pauses ? f.voicedDb - f.floorDb : 0.0f;

    analysePitch (f);
    if (cancelled (cancel)) return f;

    // --- Long-term spectra ---------------------------------------------------------------
    const int order = longOrder (f.fs);
    {
        const auto voicedFrames = pureFrames (f, FrameClass::voiced, 2, 2);
        std::vector<int> loud, soft;
        const float loudThr = percentile (voicedLevels, 0.7), softThr = percentile (voicedLevels, 0.3);
        for (int i : voicedFrames)
        {
            if (f.frameDb[(size_t) i] >= loudThr) loud.push_back (i);
            else if (f.frameDb[(size_t) i] <= softThr) soft.push_back (i);
        }
        auto loudJob = std::async (std::launch::async, [&] { return spectrumOf (x, loud, f.hop, 0, f.fs, order); });
        auto softJob = std::async (std::launch::async, [&] { return spectrumOf (x, soft, f.hop, 0, f.fs, order); });
        f.voiced = spectrumOf (x, voicedFrames, f.hop, 0, f.fs, order);
        f.voicedLoud = loudJob.get();
        f.voicedSoft = softJob.get();

        // Pitch groups (terciles of the sung pitch).
        std::vector<float> mids;
        for (int i : voicedFrames) if (f.f0[(size_t) i] > 0.0f) mids.push_back ((float) midiOf (f.f0[(size_t) i]));
        if (mids.size() >= 150)
        {
            const float t1 = percentile (mids, 1.0 / 3.0), t2 = percentile (mids, 2.0 / 3.0);
            std::array<std::vector<int>, 3> groups;
            std::array<std::vector<float>, 3> groupMids;
            for (int i : voicedFrames)
            {
                if (f.f0[(size_t) i] <= 0.0f) continue;
                const float m = (float) midiOf (f.f0[(size_t) i]);
                const int g = m <= t1 ? 0 : m <= t2 ? 1 : 2;
                groups[(size_t) g].push_back (i);
                groupMids[(size_t) g].push_back (m);
            }
            for (int g = 0; g < 3; ++g)
                if (groups[(size_t) g].size() >= 50)
                {
                    f.byPitch[(size_t) f.pitchGroups] = spectrumOf (x, groups[(size_t) g], f.hop, 0, f.fs, order);
                    f.pitchGroupMidi[(size_t) f.pitchGroups] = percentile (groupMids[(size_t) g], 0.5);
                    ++f.pitchGroups;
                }
        }
        f.sibilant = spectrumOf (x, pureFrames (f, FrameClass::sibilant, 1, 1), f.hop, 0, f.fs, order);
        auto unv = pureFrames (f, FrameClass::sibilant, 1, 1);
        for (auto c : { FrameClass::breath, FrameClass::unvoiced })
        {
            const auto more = pureFrames (f, c, 1, 1);
            unv.insert (unv.end(), more.begin(), more.end());
        }
        f.unvoiced = spectrumOf (x, unv, f.hop, 0, f.fs, order);
        f.noise = spectrumOf (x, pureFrames (f, FrameClass::silence, 3, 3), f.hop, 0, f.fs, order);
    }
    if (cancelled (cancel)) return f;

    // --- Dynamics ----------------------------------------------------------------------------
    {
        const auto stats = measureLevels (f, x, 0);
        f.spreadDb = stats.spreadDb;
        f.crestDb = stats.peakDb - stats.meanDb;
        std::vector<float> phrases;
        for (int i = 0; i + 100 <= frames; i += 50)
        {
            double p = 0.0;
            int n = 0;
            for (int k = i; k < i + 100; ++k)
                if (f.classes[(size_t) k] == FrameClass::voiced) { p += std::pow (10.0, f.frameDb[(size_t) k] / 10.0); ++n; }
            if (n >= 40) phrases.push_back ((float) toDb (p / n));
        }
        if (phrases.size() >= 3)
        {
            const double mean = std::accumulate (phrases.begin(), phrases.end(), 0.0) / (double) phrases.size();
            double var = 0.0;
            for (float v : phrases) var += (v - mean) * (v - mean);
            f.phraseSdDb = (float) std::sqrt (var / (double) phrases.size());
        }
        // Note onsets: rise time from 10 % to 90 % of the local maximum (1 ms envelope).
        std::vector<float> rises;
        int onsets = 0;
        for (int i = 5; i < frames - 15; ++i)
        {
            const bool startsHere = f.classes[(size_t) i] != FrameClass::silence && f.classes[(size_t) i] != FrameClass::noise;
            bool quietBefore = true;
            for (int k = i - 5; k < i && quietBefore; ++k)
                quietBefore = f.classes[(size_t) k] == FrameClass::silence || f.classes[(size_t) k] == FrameClass::noise || f.frameDb[(size_t) k] < f.frameDb[(size_t) i] - 12.0f;
            if (! startsHere || ! quietBefore) continue;
            ++onsets;
            const int64_t a = std::max<int64_t> (0, (int64_t) (i - 3) * f.hop), b = std::min<int64_t> ((int64_t) x.size(), (int64_t) (i + 12) * f.hop);
            std::vector<float> env;
            double e = 0.0;
            const double coef = std::exp (-1.0 / (0.001 * f.fs));
            for (int64_t k = a; k < b; ++k) { e = std::max ((double) std::abs (x[(size_t) k]), e * coef); env.push_back ((float) e); }
            if (env.empty()) continue;
            const float m = *std::max_element (env.begin(), env.end());
            int t10 = -1, t90 = -1;
            for (int k = 0; k < (int) env.size(); ++k)
            {
                if (t10 < 0 && env[(size_t) k] >= 0.1f * m) t10 = k;
                if (t90 < 0 && env[(size_t) k] >= 0.9f * m) { t90 = k; break; }
            }
            if (t10 >= 0 && t90 > t10) rises.push_back ((float) ((t90 - t10) * 1000.0 / f.fs));
            i += 10;
        }
        f.attackMs = percentile (rises, 0.5);
        f.syllablesPerSec = f.activeSec > 0.0f ? (float) onsets / f.activeSec : 0.0f;
    }
    f.speechLike = f.stability < 0.35f || (f.stability < 0.5f && f.syllablesPerSec > 4.0f);

    // --- Sibilance, plosives, breaths ---------------------------------------------------------
    if (f.sibilantSec >= 0.2f)
    {
        const auto smooth = smoothSpectrum (f.sibilant, 1.0 / 12.0);
        int best = -1;
        for (int b = 0; b < Bands::count; ++b)
        {
            const double hz = Bands::freq (b);
            if (hz < 3500.0 || hz > std::min (12000.0, 0.42 * f.fs) || smooth[(size_t) b] <= emptyDb + 1.0f) continue;
            if (best < 0 || smooth[(size_t) b] > smooth[(size_t) best]) best = b;
        }
        if (best >= 0)
        {
            f.sibFreq = (float) Bands::freq (best);
            int lo = best, hi = best;
            while (lo > 0 && smooth[(size_t) lo - 1] > smooth[(size_t) best] - 3.0f) --lo;
            while (hi < Bands::count - 1 && smooth[(size_t) hi + 1] > smooth[(size_t) best] - 3.0f) ++hi;
            f.sibBandwidthOct = (float) (hi - lo + 1) / Bands::perOctave;
        }
        f.sibRatioDb = measureSibilance (f, x, 0);
    }
    {
        int count = 0;
        std::vector<float> levels;
        for (int i = 1; i < frames; ++i)
            if (f.classes[(size_t) i] == FrameClass::plosive)
            {
                levels.push_back (f.frameDb[(size_t) i]);
                if (f.classes[(size_t) i - 1] != FrameClass::plosive) ++count;
            }
        f.plosivesPerMin = f.activeSec > 0.0f ? count * 60.0f / f.activeSec : 0.0f;
        if (! levels.empty()) f.plosiveDb = percentile (levels, 0.9) - f.voicedDb;
        std::vector<float> breaths;
        for (int i = 0; i < frames; ++i) if (f.classes[(size_t) i] == FrameClass::breath) breaths.push_back (f.frameDb[(size_t) i]);
        if (breaths.size() >= 10) f.breathRelDb = percentile (breaths, 0.7) - f.voicedDb;
    }
    // Mouth clicks: very short high-frequency spikes far above their surroundings.
    {
        gs::Biquad hp;
        hp.setHighPass (f.fs, 2500.0, 0.7071);
        double env = 0.0;
        const double coef = std::exp (-1.0 / (0.005 * f.fs));
        int clicks = 0;
        int64_t lastClick = -1000000;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double h = hp.process (x[i]);
            const double a = std::abs (h);
            const size_t frame = i / (size_t) f.hop;
            const auto c = frame < f.classes.size() ? f.classes[frame] : FrameClass::noise;
            const bool quietHere = c == FrameClass::silence || c == FrameClass::noise || c == FrameClass::breath;
            if (quietHere && a > 8.0 * env && a > 0.003 && (int64_t) i - lastClick > (int64_t) (0.02 * f.fs)) { ++clicks; lastClick = (int64_t) i; }
            env = coef * env + (1.0 - coef) * a;
        }
        f.clicksPerMin = clicks * 60.0f / std::max (1.0f, (float) x.size() / (float) f.fs);
    }
    if (cancelled (cancel)) return f;

    // --- Recording problems ------------------------------------------------------------------
    analyseHum (f, x);
    analyseRoom (f);
    if (bandLevel (f.noise, 200.0, 1000.0) > emptyDb + 1.0f && bandLevel (f.noise, 40.0, 60.0) > emptyDb + 1.0f)
        f.rumbleDb = bandLevel (f.noise, 40.0, 60.0) - bandLevel (f.noise, 200.0, 1000.0);
    if (f.lowF0 > 0.0f)
        f.bassExcessDb = bandLevel (f.voiced, std::max (80.0, 0.8 * f.lowF0), 250.0) - bandLevel (f.voiced, 350.0, 900.0);
    {
        const float loudHarsh = bandLevel (f.voicedLoud, 2000.0, 5000.0) - bandLevel (f.voicedSoft, 2000.0, 5000.0);
        const float loudBody = bandLevel (f.voicedLoud, 300.0, 1000.0) - bandLevel (f.voicedSoft, 300.0, 1000.0);
        f.harshDynDb = loudHarsh - loudBody;
        const auto loudS = smoothSpectrum (f.voicedLoud, 1.0 / 6.0), softS = smoothSpectrum (f.voicedSoft, 1.0 / 6.0);
        float best = -100.0f;
        for (int b = 0; b < Bands::count; ++b)
        {
            const double hz = Bands::freq (b);
            if (hz < 1800.0 || hz > 6000.0 || loudS[(size_t) b] <= emptyDb + 1.0f || softS[(size_t) b] <= emptyDb + 1.0f) continue;
            const float d = loudS[(size_t) b] - softS[(size_t) b];
            if (d > best) { best = d; f.harshFreq = (float) hz; }
        }
    }
    analyseResonances (f, x);

    // --- Confidence ------------------------------------------------------------------------------
    float c = std::clamp ((f.voicedSec - 4.0f) / 8.0f, 0.2f, 1.0f);
    if (pauses) c *= std::clamp ((f.snrDb - 15.0f) / 20.0f, 0.4f, 1.0f);
    else        c *= 0.8f;
    if (f.clippedSamples > 50) c *= 0.6f;
    f.confidence = c;
    f.valid = true;
    return f;
}

Spectrum measureSpectrum (const Features& f, const std::vector<float>& x, int latency, FrameClass wanted)
{
    const int purity = wanted == FrameClass::voiced ? 2 : 1;
    return spectrumOf (x, pureFrames (f, wanted, purity, 2), f.hop, latency, f.fs, longOrder (f.fs));
}

float measureSibilance (const Features& f, const std::vector<float>& x, int latency)
{
    const int frames = (int) f.classes.size();
    const auto k = kFramePower (x, frames, f.hop, latency, f.fs);
    double sib = 0.0, vow = 0.0;
    int ns = 0, nv = 0;
    for (int i = 0; i < frames; ++i)
    {
        if (f.classes[(size_t) i] == FrameClass::sibilant) { sib += k[(size_t) i]; ++ns; }
        else if (f.classes[(size_t) i] == FrameClass::voiced) { vow += k[(size_t) i]; ++nv; }
    }
    if (ns < 10 || nv < 50) return -100.0f;
    return (float) (toDb (sib / ns) - toDb (vow / nv));
}

float measureVowels (const Features& f, const std::vector<float>& input, int latency, double highPassHz)
{
    std::vector<float> filtered;
    if (highPassHz > 0.0)
    {
        gs::Biquad a, b;
        a.setHighPass (f.fs, std::min (highPassHz, 0.45 * f.fs), 0.5412);
        b.setHighPass (f.fs, std::min (highPassHz, 0.45 * f.fs), 1.3066);
        filtered.resize (input.size());
        for (size_t i = 0; i < input.size(); ++i) filtered[i] = (float) b.process ((float) a.process (input[i]));
    }
    const auto& x = highPassHz > 0.0 ? filtered : input;
    // Only frames well inside a vowel (30 ms of vowel on both sides): the frames next to an S carry some of the
    // S itself, and the de-esser turning that down is not a loss of the vowel's brightness.
    double p = 0.0;
    int n = 0;
    for (const int i : pureFrames (f, FrameClass::voiced, 3, 1))
    {
        const int64_t c = (int64_t) i * f.hop + latency, a = c - f.hop / 2, b = c + f.hop / 2;
        if (a < 0 || b > (int64_t) x.size()) continue;
        for (int64_t k = a; k < b; ++k) p += (double) x[(size_t) k] * x[(size_t) k];
        n += (int) (b - a);
    }
    return n > 0 ? (float) toDb (p / n) : -100.0f;
}

LevelStats measureLevels (const Features& f, const std::vector<float>& x, int latency)
{
    LevelStats s;
    const int frames = (int) f.classes.size();
    std::vector<float> windows;
    double pow = 0.0;
    int n = 0;
    float peak = 0.0f;
    for (int i = 0; i + 10 <= frames; i += 5)
    {
        int singing = 0;
        for (int k = i; k < i + 10; ++k)
        {
            const auto c = f.classes[(size_t) k];
            singing += c == FrameClass::voiced || c == FrameClass::sibilant || c == FrameClass::unvoiced;
        }
        if (singing < 7) continue;
        const int64_t a = (int64_t) i * f.hop + latency, b = (int64_t) (i + 10) * f.hop + latency;
        if (a < 0 || b > (int64_t) x.size()) continue;
        double p = 0.0;
        for (int64_t k = a; k < b; ++k) { p += (double) x[(size_t) k] * x[(size_t) k]; peak = std::max (peak, std::abs (x[(size_t) k])); }
        p /= (double) (b - a);
        windows.push_back ((float) toDb (p));
        pow += p;
        ++n;
    }
    if (n == 0) return s;
    s.spreadDb = percentile (windows, 0.9) - percentile (windows, 0.1);
    s.meanDb = (float) toDb (pow / n);
    s.peakDb = (float) (20.0 * std::log10 (peak + 1.0e-9));
    return s;
}
} // namespace vs::ai
