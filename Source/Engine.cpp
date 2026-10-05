#include "Engine.h"

namespace gs
{
void Engine::prepare (double sampleRate, int)
{
    fs = sampleRate;
    macroCoef = (float) (1.0 - timeCoef (0.05, fs / chunkSize));

    inGain.reset (fs, 0.05);
    outGain.reset (fs, 0.05);
    bypassMix.reset (fs, 0.02);
    matchGain.reset (fs, 0.1);
    irMix.reset (fs, 0.05);
    matchGain.setCurrentAndTargetValue (1.0f);

    frontDi.reset();
    frontMic.reset();
    for (auto* f : { &brittle, &bodyLow, &bodyTop, &notch1, &notch2, &notch3, &boxy, &bodyCommon,
                     &warmShelf, &presence, &air, &userLow, &userMid, &userHigh })
        f->reset();

    piezo.prepare (fs);
    mud.prepare (fs);
    harsh.prepare (fs);
    for (auto& t : tamers) t.prepare (fs);
    expander.prepare (fs);
    transient.prepare (fs);
    comp.prepare (fs);
    saturator.prepare (fs);
    echo.prepare (fs);
    reverb.prepare (fs);
    limiter.prepare (fs);
    limiter.setCeilingDb (-1.0);

    convolution.prepare ({ fs, (juce::uint32) chunkSize, 1 });
    alignDi.allocate ((int) (fs * 0.012) + 2);
    alignMic.allocate ((int) (fs * 0.012) + 2);

    const auto capSize = (size_t) (fs * 1.5);
    capture.capA.assign (capSize, 0.0f);
    capture.capB.assign (capSize, 0.0f);
    for (int b = 0; b < learnBands; ++b)
    {
        const double f = learnBandFreq (b);
        if (f < 0.45 * fs) learnFilters[(size_t) b].setBandPass (fs, f, 8.6);
        else               learnFilters[(size_t) b].set (0.0, 0.0, 0.0, 1.0, 0.0, 0.0);
    }

    dryPow = wetPow = 0.0;
    matchCoef = timeCoef (0.5, fs);
    lastHum = -1;
    lastLearned = { 99.0f, 99.0f, 99.0f, 99.0f };
}

void Engine::loadBodyIr (juce::AudioBuffer<float>&& ir, double irSampleRate)
{
    convolution.loadImpulseResponse (std::move (ir), irSampleRate, juce::dsp::Convolution::Stereo::no,
                                     juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    irLoaded.store (true);
}

void Engine::clearBodyIr()
{
    irLoaded.store (false);
}

// Maps the knobs onto the individual processing stages. Runs once per chunk.
void Engine::updateChunk (const Settings& s)
{
    body    += (s.body    - body)    * macroCoef;
    warmth  += (s.warmth  - warmth)  * macroCoef;
    sparkle += (s.sparkle - sparkle) * macroCoef;
    punch   += (s.punch   - punch)   * macroCoef;
    clean   += (s.clean   - clean)   * macroCoef;
    space   += (s.space   - space)   * macroCoef;
    echoAmt += (s.echo    - echoAmt) * macroCoef;
    blend   += (s.blend   - blend)   * macroCoef;

    const bool hasDi = s.source != Source::mic;
    const bool micLike = s.source != Source::di;
    const bool useIr = s.useIr && irLoaded.load() && hasDi;

    // Low cut: steeper on the piezo, and more Body lets a bit more bass through.
    const double hpfDi = 85.0 - (body - 0.5) * 20.0;
    const double hpfMic = 75.0 - (body - 0.5) * 20.0;
    frontDi.hpf2.setHighPass (fs, hpfDi, 1.0);          // with hpf1: 3rd-order Butterworth
    frontDi.hpf1.setFirstOrderHighPass (fs, hpfDi);
    frontMic.hpf2.setHighPass (fs, hpfMic, 0.7071);     // 2nd order
    frontMic.hpf1.setIdentity();

    // Mains hum: narrow notches on the fundamental and five harmonics.
    if (s.hum != lastHum)
    {
        lastHum = s.hum;
        const double base = s.hum == 1 ? 50.0 : 60.0;
        for (int k = 0; k < 6; ++k)
            for (auto* fe : { &frontDi, &frontMic })
            {
                if (s.hum == 0) fe->hum[(size_t) k].setIdentity();
                else            fe->hum[(size_t) k].setNotch (fs, base * (k + 1), 25.0);
            }
    }

    // Tone match found by Learn.
    if (s.learnedEq != lastLearned)
    {
        lastLearned = s.learnedEq;
        for (auto* fe : { &frontDi, &frontMic })
        {
            fe->learned[0].setLowShelf (fs, 120.0, s.learnedEq[0]);
            fe->learned[1].setPeak (fs, 300.0, 0.9, s.learnedEq[1]);
            fe->learned[2].setPeak (fs, 2000.0, 0.9, s.learnedEq[2]);
            fe->learned[3].setHighShelf (fs, 7000.0, s.learnedEq[3]);
        }
    }

    // Piezo fixes: plastic/quack band around 2 kHz (nylon) and brittle top.
    piezo.setParams (2000.0, 2.0, -14.0, clean * 6.0);
    piezo.updateCoefficients();
    brittle.setHighShelf (fs, 6000.0, -clean * 3.0);

    // Body: either the IR (Body = blend amount) or the parametric model that
    // restores the air (~100 Hz) and top (~200 Hz) resonances plus narrow
    // notches that mimic reflections inside the body.
    irMix.setTargetValue (useIr ? body : 0.0f);
    const float paramBody = useIr ? 0.0f : body;
    bodyLow.setPeak (fs, 100.0, 1.4, paramBody * 5.0);
    bodyTop.setPeak (fs, 200.0, 1.2, paramBody * 3.5);
    notch1.setPeak (fs, 340.0, 7.0, -paramBody * 3.0);
    notch2.setPeak (fs, 560.0, 7.0, -paramBody * 3.0);
    notch3.setPeak (fs, 870.0, 7.0, -paramBody * 3.0);
    bodyCommon.setPeak (fs, 100.0, 1.4, s.source == Source::mic ? body * 2.0 : 0.0);

    // DI + Mic alignment.
    alignSamples = std::min (std::abs (s.alignMs) * 0.001 * fs, (double) alignDi.maxDelay() - 2.0);

    // Noise: threshold rises and the range deepens as the knob goes up.
    if (s.noise <= 0.001f) expander.setParams (-100.0, 0.0);
    else                   expander.setParams (-72.0 + s.noise * 32.0, 6.0 + s.noise * 18.0);

    // Tame: dynamic cuts on the resonances Learn found.
    for (size_t i = 0; i < tamers.size(); ++i)
    {
        const auto& r = s.resonances[i];
        if (r.freq > 0.0f && s.tame > 0.001f)
            tamers[i].setParams (r.freq, 8.6, r.thresholdDb, s.tame * (r.excessDb + 3.0), s.tame);
        else
            tamers[i].setParams (1000.0, 1.0, 0.0, 0.0);
        tamers[i].updateCoefficients();
    }

    // Mud and boxiness. Mics get more mud cut because of proximity effect.
    mud.setParams (250.0, 1.2, -6.0, clean * (micLike ? 7.0 : 4.0));
    mud.updateCoefficients();
    boxy.setPeak (fs, micLike ? 400.0 : 430.0, 1.5, -clean * 4.0);

    // Punch: transient shaping and compressor attack.
    transient.setAmount ((punch - 0.5) * (hasDi ? 1.0 : 0.6));
    const double ratio = s.pick ? 3.0 : 2.0;
    const double threshold = s.pick ? -25.0 : -22.0;
    const double makeup = (-18.0 - threshold) * (1.0 - 1.0 / ratio);   // restores a nominal -18 dBFS RMS level
    comp.setParams (threshold, ratio, 2.0 + punch * 28.0, s.pick ? 120.0 : 80.0, makeup);

    // Tone.
    warmShelf.setLowShelf (fs, 150.0, (warmth - 0.5) * 8.0);
    presence.setPeak (fs, 3500.0, 0.9, (sparkle - 0.5) * 6.0);
    air.setHighShelf (fs, s.source == Source::di ? 8000.0 : 11000.0, (sparkle - 0.5) * 8.0 - (warmth - 0.5) * 1.5);
    harsh.setParams (4000.0, 1.5, -20.0, 1.5 + sparkle * 4.5);   // harshness guard follows Sparkle
    harsh.updateCoefficients();
    saturator.setParams (3.0 + warmth * 9.0, 0.1 + warmth * 0.4);

    // Advanced EQ.
    userLow.setLowShelf (fs, 120.0, s.eqLow);
    userMid.setPeak (fs, 800.0, 0.8, s.eqMid);
    userHigh.setHighShelf (fs, 6000.0, s.eqHigh);

    // Space.
    static constexpr double beats[] = { 1.0, 0.5, 0.75 };
    echo.setParams (60.0 / juce::jlimit (30.0, 300.0, s.bpm) * beats[juce::jlimit (0, 2, s.echoDivision)],
                    0.15 + echoAmt * 0.35);
    reverb.configure (juce::jlimit (0, 2, s.reverbType), 0.8 + 0.5 * space);
}

void Engine::accumulateLearn (const float* tapIn, const float* a, const float* b, int n, float g)
{
    int state = learnState.load();
    if (state == learnRequested)
    {
        capture.bandPow.fill (0.0);
        capture.fullPow = capture.preGainPow = 0.0;
        capture.activeSamples = 0;
        capture.capWrite = 0;
        capture.capWrapped = false;
        for (auto& f : learnFilters) f.reset();
        learnProgress.store (0.0f);
        learnState.store (learnRunning);
        state = learnRunning;
    }
    if (state != learnRunning) return;

    double chunkPow = 0.0;
    for (int i = 0; i < n; ++i) chunkPow += (double) tapIn[i] * tapIn[i];
    const double invG2 = 1.0 / std::max (1.0e-6, (double) g * g);
    const bool active = 10.0 * std::log10 (chunkPow / n * invG2 + 1.0e-20) > -55.0;

    for (int i = 0; i < n; ++i)
    {
        const double x = tapIn[i];
        for (size_t k = 0; k < (size_t) learnBands; ++k)
        {
            const double y = learnFilters[k].process ((float) x);
            if (active) capture.bandPow[k] += y * y;
        }
    }
    if (! active) return;

    capture.fullPow += chunkPow;
    capture.preGainPow += chunkPow * invG2;
    capture.activeSamples += n;
    for (int i = 0; i < n; ++i)
    {
        capture.capA[(size_t) capture.capWrite] = a[i];
        capture.capB[(size_t) capture.capWrite] = b[i];
        if (++capture.capWrite >= (int) capture.capA.size()) { capture.capWrite = 0; capture.capWrapped = true; }
    }

    const float progress = (float) (capture.activeSamples / (learnSeconds * fs));
    learnProgress.store (std::min (1.0f, progress));
    if (progress >= 1.0f) learnState.store (learnDone);
}

void Engine::process (const float* inA, const float* inB, int numSamples, float* outL, float* outR, const Settings& s)
{
    inGain.setTargetValue ((float) dbToGain (s.inputDb));
    outGain.setTargetValue ((float) dbToGain (s.outputDb));
    bypassMix.setTargetValue (s.bypass ? 1.0f : 0.0f);

    const bool hasDi = s.source != Source::mic;
    const bool hasMic = s.source != Source::di;
    const bool runIr = irLoaded.load() && hasDi;

    float inMax = 0.0f, outMax = 0.0f, grChunk = 0.0f;

    for (int start = 0; start < numSamples; start += chunkSize)
    {
        updateChunk (s);
        const int n = std::min (chunkSize, numSamples - start);
        float lastGain = 1.0f;

        // Front ends.
        for (int i = 0; i < n; ++i)
        {
            const float a = inA[start + i];
            const float b = inB != nullptr ? inB[start + i] : a;
            rawA[(size_t) i] = a;
            rawB[(size_t) i] = b;
            inMax = std::max (inMax, std::max (std::abs (a), std::abs (b)));

            const float d = 0.5f * (a + b);
            const float diIn  = s.source == Source::diAndMic ? b : d;   // Scarlett: input 2 (INST) = DI
            const float micIn = s.source == Source::diAndMic ? a : d;   // input 1 (XLR) = mic
            const float g = inGain.getNextValue();
            lastGain = g;

            float tapDi = 0.0f, tapMic = 0.0f;
            if (hasDi)
            {
                float x = frontDi.process (diIn * g);
                tapDi = x;
                x = frontDi.processLearned (x);
                x = piezo.process (x);
                x = brittle.process (x);
                x = bodyLow.process (x);
                x = bodyTop.process (x);
                x = notch1.process (x);
                x = notch2.process (x);
                x = notch3.process (x);
                diBuf[(size_t) i] = x;
            }
            if (hasMic)
            {
                float y = frontMic.process (micIn * g);
                tapMic = y;
                micBuf[(size_t) i] = frontMic.processLearned (y);
            }
            tap[(size_t) i] = s.source == Source::di ? tapDi
                            : s.source == Source::mic ? tapMic
                            : (1.0f - blend) * tapDi + blend * tapMic;
        }

        // Body IR, blended with the direct piezo sound.
        if (runIr)
        {
            std::copy (diBuf.begin(), diBuf.begin() + n, irOut.begin());
            float* channels[] = { irOut.data() };
            juce::dsp::AudioBlock<float> block (channels, 1, (size_t) n);
            convolution.process (juce::dsp::ProcessContextReplacing<float> (block));
            for (int i = 0; i < n; ++i)
            {
                const float m = irMix.getNextValue();
                diBuf[(size_t) i] += m * (irOut[(size_t) i] - diBuf[(size_t) i]);
            }
        }

        accumulateLearn (tap.data(), rawA.data(), rawB.data(), n, lastGain);

        // Combine sources, then the shared chain.
        const float polarity = s.invertMic ? -1.0f : 1.0f;
        for (int i = 0; i < n; ++i)
        {
            float x;
            if (s.source == Source::di)       x = diBuf[(size_t) i];
            else if (s.source == Source::mic) x = micBuf[(size_t) i];
            else
            {
                alignDi.push (diBuf[(size_t) i]);
                alignMic.push (micBuf[(size_t) i]);
                const float dA = alignDi.read (1.0 + (s.alignMs > 0.0f ? alignSamples : 0.0));
                const float mA = alignMic.read (1.0 + (s.alignMs < 0.0f ? alignSamples : 0.0));
                x = (1.0f - blend) * dA + blend * polarity * mA;
            }

            x = expander.process (x);
            for (auto& t : tamers) x = t.process (x);
            x = mud.process (x);
            x = boxy.process (x);
            x = bodyCommon.process (x);
            x = transient.process (x);
            x = comp.process (x);
            x = warmShelf.process (x);
            x = presence.process (x);
            x = air.process (x);
            x = harsh.process (x);
            x = saturator.process (x);
            x = userLow.process (x);
            x = userMid.process (x);
            x = userHigh.process (x);

            // Echo feeds the reverb too, so repeats sit in the same space.
            float eL, eR, rL, rR;
            echo.process (x, eL, eR);
            const float echoWet = echoAmt * 0.5f;
            eL *= echoWet;
            eR *= echoWet;
            reverb.process (x + 0.5f * (eL + eR), rL, rR);
            const float revWet = std::pow (space, 1.3f) * 1.1f;

            const float og = outGain.getNextValue();
            float l = (x + eL + rL * revWet) * og;
            float r = (x + eR + rR * revWet) * og;
            limiter.process (l, r);
            wetL[(size_t) i] = l;
            wetR[(size_t) i] = r;
        }
        grChunk = std::max (grChunk, (float) comp.getGainReductionDb());

        // Level-matched bypass: the raw input is brought to the processed
        // loudness, so the comparison is about tone, not volume.
        for (int i = 0; i < n; ++i)
        {
            const double d = 0.5 * (rawA[(size_t) i] + rawB[(size_t) i]);
            const double w = 0.5 * (wetL[(size_t) i] + wetR[(size_t) i]);
            if (d * d > 1.0e-6)
            {
                dryPow = matchCoef * dryPow + (1.0 - matchCoef) * d * d;
                wetPow = matchCoef * wetPow + (1.0 - matchCoef) * w * w;
            }
            if (dryPow > 1.0e-9 && wetPow > 1.0e-9)
                matchGain.setTargetValue ((float) juce::jlimit (0.063, 15.8, std::sqrt (wetPow / dryPow)));

            const float m = bypassMix.getNextValue();
            const float dm = juce::jlimit (-1.0f, 1.0f, (float) d * matchGain.getNextValue());
            const float l = wetL[(size_t) i] * (1.0f - m) + dm * m;
            const float r = wetR[(size_t) i] * (1.0f - m) + dm * m;
            outL[start + i] = l;
            outR[start + i] = r;
            outMax = std::max (outMax, std::max (std::abs (l), std::abs (r)));
        }
    }

    inPeak.store (std::max (inMax, inPeak.load()));
    outPeak.store (std::max (outMax, outPeak.load()));
    grMax.store (std::max (grChunk, grMax.load()));
}
} // namespace gs
