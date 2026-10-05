#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <complex>
#include <cstdint>
#include <vector>

namespace vs
{
// Allocation-free radix-2 FFT for the audio thread.
class RealtimeFft
{
public:
    void prepare (int order);
    void perform (std::complex<float>* data, bool inverse) const noexcept;   // inverse is scaled by 1/N
    int size() const noexcept { return n; }

private:
    int n = 0;
    std::vector<int> bitReverse;
    std::vector<std::complex<float>> twiddles;
};

// YIN fundamental-frequency estimator (de Cheveigne & Kawahara 2002),
// difference function computed through FFT cross-correlation.
class YinDetector
{
public:
    void prepare (double sampleRate, double minHz, double maxHz);
    int windowSize() const noexcept { return window; }

    // x: `windowSize()` samples. Returns false when unvoiced/silent.
    bool detect (const float* x, float& f0, float& clarity) noexcept;

private:
    double fs = 48000.0;
    int tauMin = 0, tauMax = 0, window = 0;
    RealtimeFft fft;
    std::vector<std::complex<float>> a, b;
    std::vector<float> diff, prefix;
};

enum class Scale { chromatic = 0, major, minor, harmonicMinor, majorPentatonic, minorPentatonic, blues, custom };


// One pitch analysis frame, also used by Analyze and breath detection.
struct PitchFrame
{
    bool voiced = false;
    float f0 = 0.0f, clarity = 0.0f, rmsDb = -120.0f;
    int64_t centre = 0;
};

// Pitch engine: YIN detection + pitch-synchronous overlap-add (TD-PSOLA) with
// several synthesis voices reading the same input:
//   voice 0 = the lead (tuning, pitch shift, formant shift, robot),
//   voices 1-2 = harmonies that follow the key and scale.
// Formants are shifted by resampling each grain, so pitch and formant are independent.
class PitchCorrector
{
public:
    void prepare (double sampleRate);
    int getLatency() const noexcept { return latency; }

    // strength 0..1 (how far towards the note), speedMs 0 = instant (hard tune).
    void setParams (int key, Scale scale, double strength, double speedMs);

    // Pro tune: humanize 0..1 (long notes are corrected more gently), flex 0..1
    // (only notes sung close to the target are corrected, slides stay free),
    // vibrato 0..2 (keeps, reduces or exaggerates the natural vibrato).
    void setStyle (double humanize, double flex, double vibrato);

    // Custom scale: which of the 12 notes are allowed (used when scale = custom).
    void setCustomNotes (const std::array<bool, 12>& notes) { customNotes = notes; }

    // Creative: semitones of pitch/formant shift, robot = monotone at the key's root.
    void setShift (double pitchSemis, double formantSemis, bool robot);
    // Harmony voice i (0..3): interval index (see setVoice in the .cpp), detune and formant.
    static constexpr int numHarmonies = 4;
    void setVoice (int i, bool on, int interval, double detuneCents, double formantSemis);

    // Robot target: note -1 = the key's root, 0..11 = C..B; octave offset -2..+2.
    void setRobot (int note, int octave);

    // Concert pitch of A4 (430..450 Hz).
    void setReference (double hz) { refHz = std::clamp (hz, 400.0, 480.0); }

    // bypassShift = true keeps detection running but passes audio straight through
    // (tracking mode, zero latency). harmonies receives the 4 harmony voices (mono each).
    float process (float x, bool bypassShift, float* harmonies) noexcept;

    int takeFrames (PitchFrame* dest, int maxFrames) noexcept;
    int64_t samplesIn() const noexcept { return written; }   // samples analysed so far (its own timeline)

    // Sung fundamental (Hz) at a time on the input timeline, 0 when unvoiced (for EQ Follow).
    float f0At (double time) const noexcept { const auto& f = frameAt (time); return f.voiced && f.period > 0.0f ? (float) (fs / f.period) : 0.0f; }

    std::atomic<float> displayMidi { 0.0f }, displayTarget { 0.0f };
    std::atomic<bool> displayVoiced { false };

private:
    struct Frame { int64_t centre = 0; float period = 0.0f; float ratio = 1.0f; int target = -1; bool voiced = false; };

    struct Voice
    {
        double nextSynth = 0.0, analysisMark = 0.0;
        bool started = false;
        int64_t outputPos = -1;
        std::vector<float> acc, weight, direct;
    };

    void analyse() noexcept;
    void placeGrain (Voice&, int voiceIndex) noexcept;
    float readOutput (Voice&, int64_t out) noexcept;
    const Frame& frameAt (double time) const noexcept;
    float readInput (double pos) const noexcept;
    float period (double time) const noexcept;
    int nearestNote (float midi) const noexcept;
    int scaleShift (int note, int steps) const noexcept;
    double voiceRatio (int voiceIndex, const Frame&, float T) const noexcept;

    double fs = 48000.0;
    YinDetector yin;
    int hop = 256, latency = 0, maxPeriod = 600;
    float unvoicedPeriod = 240.0f;

    int mask = 0;
    std::vector<float> input, analysisWindow;
    int64_t written = 0;
    std::array<Voice, 5> voices;   // lead + 4 harmonies

    struct VoiceConfig { bool on = false; int steps = 0, fixedSemis = 0; double detuneCents = 0.0, formant = 1.0; };
    std::array<VoiceConfig, 4> configs {};

    std::array<Frame, 128> frames {};
    int frameWrite = 0, frameCount = 0;

    // Correction state.
    std::array<bool, 12> allowed {};
    int keyRoot = 0;
    double strength = 0.0, speedMs = 50.0, smoothedCents = 0.0;
    int currentTarget = -1;
    double humanize = 0.0, flex = 0.0, vibrato = 1.0, centreMidi = 0.0;
    int heldFrames = 0;
    std::array<bool, 12> customNotes { true, true, true, true, true, true, true, true, true, true, true, true };

    // Creative state.
    double shiftRatio = 1.0, formant = 1.0;
    bool robot = false;
    int robotNote = -1, robotOctave = 0;
    double refHz = 440.0;

    std::array<PitchFrame, 64> queue {};
    int queueCount = 0;
};
} // namespace vs
