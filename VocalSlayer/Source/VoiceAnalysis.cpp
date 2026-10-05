#include "VoiceAnalysis.h"
#include "dsp/Biquad.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace vs
{
namespace
{
double toDb (double p) { return 10.0 * std::log10 (p + 1.0e-20); }
}

juce::String noteName (int midi)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
}

bool analyseReference (const juce::File& file, std::array<float, gs::learnBands>& spectrumDb, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) { error = "Cannot read " + file.getFileName() + " (use WAV, AIFF, FLAC or MP3)."; return false; }

    const double fs = reader->sampleRate;
    const auto len = (int) std::min<int64_t> (reader->lengthInSamples, (int64_t) (fs * 90.0));
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, len);
    reader->read (&buffer, 0, len, 0, true, true);

    std::array<gs::Biquad, gs::learnBands> filters;
    for (int b = 0; b < gs::learnBands; ++b)
    {
        const double f = gs::learnBandFreq (b);
        if (f < 0.45 * fs) filters[(size_t) b].setBandPass (fs, f, 8.6);
        else               filters[(size_t) b].set (0.0, 0.0, 0.0, 1.0, 0.0, 0.0);
    }
    std::array<double, gs::learnBands> pow {};
    int64_t count = 0;
    for (int i = 0; i < len; ++i)
    {
        float x = 0.0f;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch) x += buffer.getSample (ch, i);
        x /= (float) std::max (1, buffer.getNumChannels());
        for (size_t k = 0; k < filters.size(); ++k) { const double y = filters[k].process (x); pow[k] += y * y; }
        ++count;
    }
    if (count < (int64_t) (fs * 3.0)) { error = "The reference is too short (use at least 10 seconds)."; return false; }
    for (size_t k = 0; k < pow.size(); ++k) spectrumDb[k] = (float) toDb (pow[k] / (double) count);
    return true;
}

std::array<float, 4> matchToReference (const std::array<float, gs::learnBands>& voice, const std::array<float, gs::learnBands>& reference,
                                       double fs, bool fullMix)
{
    std::array<double, gs::learnBands> diff {};
    double mean = 0.0;
    int used = 0;
    for (int b = 0; b < gs::learnBands; ++b)
    {
        const double f = gs::learnBandFreq (b);
        if (f < 150.0 || f > 12000.0 || f > 0.45 * fs) continue;
        diff[(size_t) b] = (double) voice[(size_t) b] - reference[(size_t) b];
        mean += diff[(size_t) b];
        ++used;
    }
    mean /= std::max (1, used);
    const double regions[4][2] = { { 150.0, 300.0 }, { 300.0, 700.0 }, { 1000.0, 3000.0 }, { 5000.0, 12000.0 } };
    std::array<float, 4> eq {};
    for (int k = 0; k < 4; ++k)
    {
        double sum = 0.0;
        int count = 0;
        for (int b = 0; b < gs::learnBands; ++b)
        {
            const double f = gs::learnBandFreq (b);
            if (f >= regions[k][0] && f < regions[k][1] && f < 0.45 * fs) { sum += diff[(size_t) b] - mean; ++count; }
        }
        const double corr = count > 0 ? -(fullMix ? 0.35 : 0.7) * sum / count : 0.0;
        eq[(size_t) k] = (float) (std::round (std::clamp (corr, -6.0, 6.0) * 10.0) / 10.0);
    }
    return eq;
}
} // namespace vs