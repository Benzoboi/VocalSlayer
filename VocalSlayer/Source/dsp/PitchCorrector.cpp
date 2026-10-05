#include "PitchCorrector.h"
#include <algorithm>
#include <cmath>

namespace vs
{
namespace
{
constexpr double pi = 3.14159265358979323846;

int nextPow2Order (int n)
{
    int order = 0;
    while ((1 << order) < n) ++order;
    return order;
}
}

// --- RealtimeFft ---

void RealtimeFft::prepare (int order)
{
    n = 1 << order;
    bitReverse.assign ((size_t) n, 0);
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < order; ++b)
            if (i & (1 << b)) r |= 1 << (order - 1 - b);
        bitReverse[(size_t) i] = r;
    }
    twiddles.resize ((size_t) n / 2);
    for (int k = 0; k < n / 2; ++k)
        twiddles[(size_t) k] = std::polar (1.0f, (float) (-2.0 * pi * k / n));
}

void RealtimeFft::perform (std::complex<float>* a, bool inverse) const noexcept
{
    for (int i = 0; i < n; ++i)
        if (i < bitReverse[(size_t) i]) std::swap (a[i], a[bitReverse[(size_t) i]]);

    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len / 2, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < half; ++k)
            {
                auto w = twiddles[(size_t) (k * step)];
                if (inverse) w = std::conj (w);
                const auto u = a[i + k];
                const auto v = a[i + k + half] * w;
                a[i + k] = u + v;
                a[i + k + half] = u - v;
            }
    }

    if (inverse)
    {
        const float scale = 1.0f / (float) n;
        for (int i = 0; i < n; ++i) a[i] *= scale;
    }
}

// --- YinDetector ---

void YinDetector::prepare (double sampleRate, double minHz, double maxHz)
{
    fs = sampleRate;
    tauMin = std::max (2, (int) std::floor (fs / maxHz));
    tauMax = (int) std::ceil (fs / minHz);
    window = 2 * tauMax;
    fft.prepare (nextPow2Order (window + tauMax));
    a.assign ((size_t) fft.size(), {});
    b.assign ((size_t) fft.size(), {});
    diff.assign ((size_t) tauMax + 2, 0.0f);
    prefix.assign ((size_t) window + 1, 0.0f);
}

bool YinDetector::detect (const float* x, float& f0, float& clarity) noexcept
{
    const int integration = window - tauMax;

    prefix[0] = 0.0f;
    for (int i = 0; i < window; ++i) prefix[(size_t) i + 1] = prefix[(size_t) i] + x[i] * x[i];
    const float rms = std::sqrt (prefix[(size_t) window] / (float) window);
    if (rms < 0.001f) return false;   // below -60 dBFS: silence

    // Cross-correlation r(tau) = sum_j x[j] * x[j + tau], j < integration.
    std::fill (a.begin(), a.end(), std::complex<float>());
    std::fill (b.begin(), b.end(), std::complex<float>());
    for (int i = 0; i < integration; ++i) a[(size_t) i] = x[i];
    for (int i = 0; i < window; ++i) b[(size_t) i] = x[i];
    fft.perform (a.data(), false);
    fft.perform (b.data(), false);
    for (size_t k = 0; k < a.size(); ++k) a[k] = std::conj (a[k]) * b[k];
    fft.perform (a.data(), true);

    // Cumulative mean normalised difference function.
    const float e0 = prefix[(size_t) integration];
    diff[0] = 1.0f;
    float running = 0.0f;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        const float etau = prefix[(size_t) (tau + integration)] - prefix[(size_t) tau];
        const float d = std::max (0.0f, e0 + etau - 2.0f * a[(size_t) tau].real());
        running += d;
        diff[(size_t) tau] = running > 0.0f ? d * (float) tau / running : 1.0f;
    }

    int best = -1;
    for (int tau = tauMin; tau < tauMax; ++tau)
        if (diff[(size_t) tau] < 0.12f)
        {
            while (tau + 1 < tauMax && diff[(size_t) tau + 1] < diff[(size_t) tau]) ++tau;
            best = tau;
            break;
        }
    if (best < 0)
    {
        best = tauMin;
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (diff[(size_t) tau] < diff[(size_t) best]) best = tau;
        if (diff[(size_t) best] > 0.3f) return false;
    }

    // Parabolic interpolation around the minimum.
    float tau = (float) best;
    if (best > 1 && best < tauMax)
    {
        const float s0 = diff[(size_t) best - 1], s1 = diff[(size_t) best], s2 = diff[(size_t) best + 1];
        const float denom = s0 - 2.0f * s1 + s2;
        if (std::abs (denom) > 1.0e-9f) tau += 0.5f * (s0 - s2) / denom;
    }

    f0 = (float) (fs / tau);
    clarity = 1.0f - diff[(size_t) best];
    return true;
}

// --- PitchCorrector ---

void PitchCorrector::prepare (double sampleRate)
{
    fs = sampleRate;
    yin.prepare (fs, 80.0, 1000.0);
    maxPeriod = (int) std::ceil (fs / 80.0);
    hop = std::max (64, (int) std::round (256.0 * fs / 48000.0));
    unvoicedPeriod = (float) (0.005 * fs);

    // Grains read up to 1.5 periods ahead of their synthesis mark and reach up
    // to 1.5 periods past it (formant down), so the output is final 3.25
    // periods (+ one hop of slack) after the input.
    latency = (int) std::ceil (3.25 * maxPeriod) + hop;

    const int size = 1 << nextPow2Order (4 * (latency + yin.windowSize()));
    mask = size - 1;
    input.assign ((size_t) size, 0.0f);
    for (auto& v : voices)
    {
        v.acc.assign ((size_t) size, 0.0f);
        v.weight.assign ((size_t) size, 0.0f);
        v.direct.assign ((size_t) size, 0.0f);
        v.started = false;
        v.outputPos = -1;
    }
    analysisWindow.assign ((size_t) yin.windowSize(), 0.0f);

    written = 0;
    frames.fill ({});
    frameWrite = frameCount = 0;
    smoothedCents = 0.0;
    currentTarget = -1;
    queueCount = 0;
}

void PitchCorrector::setParams (int key, Scale scale, double strengthIn, double speedMsIn)
{
    static const std::vector<int> intervals[] = {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },   // chromatic
        { 0, 2, 4, 5, 7, 9, 11 },                   // major
        { 0, 2, 3, 5, 7, 8, 10 },                   // natural minor
        { 0, 2, 3, 5, 7, 8, 11 },                   // harmonic minor
        { 0, 2, 4, 7, 9 },                          // major pentatonic
        { 0, 3, 5, 7, 10 },                         // minor pentatonic
        { 0, 3, 5, 6, 7, 10 },                      // blues
    };
    allowed.fill (false);
    if (scale == Scale::custom)
        allowed = customNotes;
    if (scale != Scale::custom || std::none_of (allowed.begin(), allowed.end(), [] (bool b) { return b; }))
    {
        allowed.fill (false);
        for (int i : intervals[std::clamp ((int) scale, 0, 6)])
            allowed[(size_t) ((key + i) % 12)] = true;
    }
    keyRoot = ((key % 12) + 12) % 12;
    strength = std::clamp (strengthIn, 0.0, 1.0);
    speedMs = std::max (0.0, speedMsIn);
}

void PitchCorrector::setStyle (double humanizeIn, double flexIn, double vibratoIn)
{
    humanize = std::clamp (humanizeIn, 0.0, 1.0);
    flex = std::clamp (flexIn, 0.0, 1.0);
    vibrato = std::clamp (vibratoIn, 0.0, 2.0);
}

void PitchCorrector::setShift (double pitchSemis, double formantSemis, bool robotIn)
{
    shiftRatio = std::pow (2.0, std::clamp (pitchSemis, -12.0, 12.0) / 12.0);
    formant = std::pow (2.0, std::clamp (formantSemis, -7.0, 7.0) / 12.0);
    if (std::abs (shiftRatio - 1.0) < 1.0e-6) shiftRatio = 1.0;
    if (std::abs (formant - 1.0) < 1.0e-6) formant = 1.0;
    robot = robotIn;
}


int PitchCorrector::nearestNote (float midi) const noexcept
{
    int best = -1;
    float bestDist = 1.0e9f;
    for (int c = (int) std::floor (midi) - 6; c <= (int) std::ceil (midi) + 6; ++c)
        if (allowed[(size_t) (((c % 12) + 12) % 12)] && std::abs ((float) c - midi) < bestDist)
        {
            bestDist = std::abs ((float) c - midi);
            best = c;
        }
    return best;
}

// Moves `steps` notes along the current scale (diatonic harmony) and returns
// the distance in semitones. In the chromatic scale a third is major and a
// fifth is perfect.
int PitchCorrector::scaleShift (int note, int steps) const noexcept
{
    const int count = (int) std::count (allowed.begin(), allowed.end(), true);
    if (count >= 12)
    {
        const int fixed[] = { 0, 2, 4, 5, 7, 9 };   // 2nd, major 3rd, 4th, 5th, major 6th
        const int a = std::min (5, std::abs (steps));
        return steps >= 0 ? fixed[a] : -fixed[a];
    }
    int n = note;
    const int dir = steps >= 0 ? 1 : -1;
    for (int moved = 0; moved < std::abs (steps);)
    {
        n += dir;
        if (allowed[(size_t) (((n % 12) + 12) % 12)]) ++moved;
    }
    return n - note;
}

void PitchCorrector::analyse() noexcept
{
    const int w = yin.windowSize();
    const int64_t start = written - w;
    float sum = 0.0f;
    for (int i = 0; i < w; ++i)
    {
        const float v = input[(size_t) ((start + i) & mask)];
        analysisWindow[(size_t) i] = v;
        sum += v * v;
    }

    float f0 = 0.0f, clarity = 0.0f;
    const bool voiced = yin.detect (analysisWindow.data(), f0, clarity);

    // Reject isolated octave jumps with low confidence.
    const Frame& prev = frames[(size_t) ((frameWrite + 127) % 128)];
    if (voiced && frameCount > 0 && prev.voiced && clarity < 0.9f)
    {
        const float prevF0 = (float) fs / prev.period;
        const float ratio = f0 / prevF0;
        if (std::abs (ratio - 2.0f) < 0.15f || std::abs (ratio - 0.5f) < 0.04f) f0 = prevF0;
    }

    Frame frame;
    frame.centre = written - w / 2;
    frame.voiced = voiced;
    frame.period = voiced ? (float) fs / f0 : unvoicedPeriod;

    const double hopMs = 1000.0 * hop / fs;
    const double alpha = speedMs < 0.5 ? 1.0 : 1.0 - std::exp (-hopMs / speedMs);
    float midi = 0.0f;
    if (voiced)
    {
        midi = 69.0f + 12.0f * std::log2 (f0 / (float) refHz);

        // Centre pitch (about 3 Hz low-pass): the note without its vibrato.
        const double centreAlpha = 1.0 - std::exp (-2.0 * pi * 3.0 * hopMs * 0.001);
        centreMidi = prev.voiced && frameCount > 0 ? centreMidi + (midi - centreMidi) * centreAlpha : (double) midi;

        // Hysteresis: stay on the current note until clearly past the midpoint.
        const int previousTarget = currentTarget;
        if (currentTarget < 0 || ! allowed[(size_t) (((currentTarget % 12) + 12) % 12)]
            || std::abs ((float) currentTarget - (float) centreMidi) > 0.65f)
            currentTarget = nearestNote ((float) centreMidi);
        heldFrames = currentTarget == previousTarget ? heldFrames + 1 : 0;
        frame.target = currentTarget;

        double desired = 0.0;
        if (currentTarget >= 0)
        {
            // Correct the centre pitch; the vibrato rides on top, scaled by the Vibrato control.
            const double base = ((double) currentTarget - centreMidi) * 100.0;
            double flexFactor = 1.0;
            if (flex > 0.0)   // far from the note (slides, expressive bends): leave it alone
            {
                const double range = 60.0 - 50.0 * flex;
                flexFactor = std::clamp (1.0 - (std::abs (base) - range) / 25.0, 0.0, 1.0);
            }
            desired = base * strength * flexFactor + (vibrato - 1.0) * ((double) midi - centreMidi) * 100.0;
        }

        // Humanize: once a note is held (150 ms), correction relaxes.
        double a = alpha;
        if (humanize > 0.0 && heldFrames * hopMs > 150.0)
            a = 1.0 - std::exp (-hopMs / (std::max (speedMs, 5.0) * (1.0 + 6.0 * humanize)));
        smoothedCents += (desired - smoothedCents) * (strength > 0.0 || vibrato != 1.0 ? a : 1.0);
    }
    else
    {
        smoothedCents *= strength > 0.0 ? 0.6 : 0.0;
        currentTarget = -1;
    }
    if (std::abs (smoothedCents) < 0.05) smoothedCents = 0.0;
    frame.ratio = smoothedCents == 0.0 ? 1.0f : (float) std::clamp (std::pow (2.0, smoothedCents / 1200.0), 0.7, 1.4);

    frames[(size_t) frameWrite] = frame;
    frameWrite = (frameWrite + 1) % 128;
    frameCount = std::min (frameCount + 1, 128);

    displayVoiced.store (voiced);
    if (voiced)
    {
        displayMidi.store (midi);
        displayTarget.store (strength > 0.0 && currentTarget >= 0 ? (float) currentTarget : std::round (midi));
    }

    if (queueCount < (int) queue.size())
        queue[(size_t) queueCount++] = { voiced, f0, clarity, 10.0f * std::log10 (sum / (float) w + 1.0e-20f), frame.centre };
}

int PitchCorrector::takeFrames (PitchFrame* dest, int maxFrames) noexcept
{
    const int n = std::min (queueCount, maxFrames);
    std::copy (queue.begin(), queue.begin() + n, dest);
    queueCount = 0;
    return n;
}

const PitchCorrector::Frame& PitchCorrector::frameAt (double time) const noexcept
{
    static const Frame none;
    if (frameCount == 0) return none;
    const Frame& last = frames[(size_t) ((frameWrite + 127) % 128)];
    const int back = std::clamp ((int) std::lround (((double) last.centre - time) / hop), 0, frameCount - 1);
    return frames[(size_t) ((frameWrite + 127 - back) % 128)];
}

float PitchCorrector::period (double time) const noexcept
{
    const Frame& f = frameAt (time);
    return f.voiced ? f.period : unvoicedPeriod;
}

float PitchCorrector::readInput (double pos) const noexcept
{
    const auto i0 = (int64_t) std::floor (pos);
    const float frac = (float) (pos - (double) i0);
    const float s0 = input[(size_t) (i0 & mask)], s1 = input[(size_t) ((i0 + 1) & mask)];
    return s0 + frac * (s1 - s0);
}

double PitchCorrector::voiceRatio (int v, const Frame& f, float T) const noexcept
{
    if (! f.voiced) return 1.0;

    if (v == 0)
    {
        if (robot)
        {
            // Monotone: the chosen note (or the key's root) in the octave nearest to the singer.
            const int target = f.target >= 0 ? f.target : 60;
            const int pc = robotNote < 0 ? keyRoot : robotNote;
            const int note = pc + 12 * (int) std::round ((target - pc) / 12.0) + 12 * robotOctave;
            const double freq = refHz * std::pow (2.0, (note - 69) / 12.0) * shiftRatio;
            return std::clamp ((double) T * freq / fs, 0.45, 2.3);
        }
        return std::clamp ((double) f.ratio * shiftRatio, 0.45, 2.3);
    }

    // Harmony voices: diatonic steps along the scale from the note being sung, or fixed octaves.
    const auto& c = configs[(size_t) v - 1];
    const int note = f.target >= 0 ? f.target : 60;
    const int semis = c.fixedSemis != 0 || c.steps == 0 ? c.fixedSemis : scaleShift (note, c.steps);
    return std::clamp ((double) f.ratio * shiftRatio * std::pow (2.0, (semis + c.detuneCents / 100.0) / 12.0), 0.45, 2.3);
}

void PitchCorrector::placeGrain (Voice& voice, int v) noexcept
{
    const double s = voice.nextSynth;
    const Frame& f = frameAt (s);
    const float T = f.voiced ? f.period : unvoicedPeriod;

    // Harmony voices stay silent on unvoiced sounds (no doubled S or breaths).
    if (v > 0 && ! f.voiced)
    {
        voice.nextSynth = s + T;
        voice.analysisMark = voice.nextSynth;
        return;
    }

    const double ratio = voiceRatio (v, f, T);
    const double phi = v == 0 ? formant : configs[(size_t) v - 1].formant;
    const double Ts = T / ratio;

    // Analysis mark: with no change at all read exactly where we write (perfect
    // reconstruction); otherwise use the pitch-synchronous mark nearest to s.
    double a;
    if (ratio == 1.0 && phi == 1.0)
    {
        voice.analysisMark = s;
        a = s;
    }
    else
    {
        if (voice.analysisMark < s - 4.0 * maxPeriod) voice.analysisMark = s;   // resync after a gap
        while (voice.analysisMark + 0.5 * period (voice.analysisMark) < s)
            voice.analysisMark += period (voice.analysisMark);
        a = voice.analysisMark;
    }

    // Grains are two (formant-scaled) periods long. Unchanged grains are
    // normalised by the actual window overlap (exact reconstruction); shifted
    // grains by the average overlap H/Ts, so lowered pitches keep their gaps
    // between pulses (that is what makes the pitch lower).
    const double H = (double) T / phi;
    const bool identity = ratio == 1.0 && phi == 1.0;
    const float scale = identity ? 1.0f : (float) (Ts / H);
    const auto first = std::max ((int64_t) std::ceil (s - H), voice.outputPos + 1);
    const auto last = (int64_t) std::floor (s + H);
    for (int64_t i = first; i <= last; ++i)   // never write into samples already sent out
    {
        const double rel = (double) i - s;
        const float w = (float) (0.5 + 0.5 * std::cos (pi * rel / H));
        const float sample = readInput (a + rel * phi);
        if (identity)
        {
            voice.acc[(size_t) (i & mask)] += w * sample;
            voice.weight[(size_t) (i & mask)] += w;
        }
        else
            voice.direct[(size_t) (i & mask)] += w * sample * scale;
    }

    voice.nextSynth = s + Ts;
}

float PitchCorrector::readOutput (Voice& voice, int64_t out) noexcept
{
    const size_t idx = (size_t) (out & mask);
    const float w = voice.weight[idx];
    const float y = (w > 1.0e-4f ? voice.acc[idx] / std::max (w, 0.25f) : 0.0f) + voice.direct[idx];
    voice.acc[idx] = voice.weight[idx] = voice.direct[idx] = 0.0f;
    return out >= 0 ? y : 0.0f;
}


float PitchCorrector::process (float x, bool bypassShift, float* harmonies) noexcept
{
    input[(size_t) (written & mask)] = x;
    ++written;
    if (written % hop == 0 && written >= yin.windowSize()) analyse();

    const int64_t out = written - 1 - latency;
    for (int i = 0; i < numHarmonies; ++i) harmonies[i] = 0.0f;

    auto clearSlot = [&] (Voice& v)
    {
        v.started = false;
        v.acc[(size_t) (out & mask)] = v.weight[(size_t) (out & mask)] = v.direct[(size_t) (out & mask)] = 0.0f;
    };

    if (bypassShift)
    {
        for (auto& v : voices) clearSlot (v);
        return x;
    }

    float lead = 0.0f;
    for (int v = 0; v <= numHarmonies; ++v)
    {
        auto& voice = voices[(size_t) v];
        if (v > 0 && ! configs[(size_t) v - 1].on) { clearSlot (voice); continue; }
        if (! voice.started)
        {
            voice.nextSynth = voice.analysisMark = (double) out;
            voice.started = true;
        }
        voice.outputPos = out - 1;
        while (voice.nextSynth + 1.75 * maxPeriod <= (double) (written - 1))
            placeGrain (voice, v);
        const float y = readOutput (voice, out);
        if (v == 0) lead = y;
        else        harmonies[v - 1] = y;
    }
    return lead;
}

void PitchCorrector::setVoice (int i, bool on, int interval, double detuneCents, double formantSemis)
{
    // 0 Unison, 1-5 = 2nd..6th up, 6 = octave up, 7-11 = 2nd..6th down, 12 = octave down.
    auto& c = configs[(size_t) i];
    c.on = on;
    c.steps = 0;
    c.fixedSemis = 0;
    if (interval >= 1 && interval <= 5)       c.steps = interval;
    else if (interval == 6)                   c.fixedSemis = 12;
    else if (interval >= 7 && interval <= 11) c.steps = -(interval - 6);
    else if (interval == 12)                  c.fixedSemis = -12;
    c.detuneCents = detuneCents;
    c.formant = std::pow (2.0, std::clamp (formantSemis, -7.0, 7.0) / 12.0);
    if (std::abs (c.formant - 1.0) < 1.0e-6) c.formant = 1.0;
}

void PitchCorrector::setRobot (int noteIn, int octaveIn)
{
    robotNote = noteIn;
    robotOctave = octaveIn;
}
} // namespace vs