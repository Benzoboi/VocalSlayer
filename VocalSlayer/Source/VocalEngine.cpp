#include "VocalEngine.h"

namespace vs
{
namespace
{
inline float pct (const Values& v, int p) { return v[(size_t) p] * 0.01f; }
inline bool on (const Values& v, int p) { return v[(size_t) p] > 0.5f; }
inline int idx (const Values& v, int p) { return juce::roundToInt (v[(size_t) p]); }
}

void VocalEngine::prepare (double sampleRate)
{
    fs = sampleRate;
    macroCoef = (float) (1.0 - timeCoef (0.05, fs / chunkSize));

    for (auto* s : { &inGain, &outGain, &dryWet })
        s->reset (fs, 0.05);
    bypassMix.reset (fs, 0.02);
    matchGain.reset (fs, 0.1);
    matchGain.setCurrentAndTargetValue (1.0f);
    dryWet.setCurrentAndTargetValue (1.0f);

    analyzer.prepare (fs);
    chain.prepare (fs);
    loudness.prepare (fs);
    dryDelay.allocate (chain.getMaxLatency() + 8);
    inputTime = 0;
    runningLatency.store (0);

    liveHp.setHighPass (fs, 4000.0, 0.7071);
    state.store (idle);   // a running take cannot survive a sample-rate change

    dryPow = wetPow = 0.0;
    matchCoef = timeCoef (0.5, fs);
    corrLR = corrLL = corrRR = 0.0;
    corrCoef = timeCoef (0.3, fs);
    beatEnv = 0.0;
    beatCoef = timeCoef (0.4, fs);
}

int VocalEngine::latencyFor (const Values& v) const
{
    return chain.latencyFor (v);
}

void VocalEngine::startAnalyze()
{
    // While idle the audio thread leaves the buffers alone. They are only (re)allocated when their size
    // changes, so a chunk still being written from a cancelled take never touches freed memory.
    state.store (idle);
    const size_t n = (size_t) (analyzeMaxSeconds * fs);
    if (recVoice.size() != n) recVoice.assign (n, 0.0f);
    if (recBeat.size() != n) recBeat.assign (n, 0.0f);
    progress.store (0.0f);
    state.store (requested);
}

std::vector<float> VocalEngine::takeRecording (std::vector<float>* beat)
{
    if (state.load() != done) return {};
    const auto len = (std::ptrdiff_t) std::min (recLength, recVoice.size());
    if (beat != nullptr)
    {
        if (recHasBeat) beat->assign (recBeat.begin(), recBeat.begin() + len);
        else            beat->clear();
    }
    return { recVoice.begin(), recVoice.begin() + len };
}

void VocalEngine::accumulate (const float* raw, const float* rawBeatIn, bool hasBeat, int n, int frames)
{
    int st = state.load();
    if (st == requested)
    {
        recLength = 0;
        recHasBeat = false;
        liveHp.reset();
        winPow = winHf = 0.0;
        winFill = winCount = clipCount = 0;
        liveFloorDb = -100.0;
        levelEma = -100.0;
        singingWindows = silenceWindows = sibilantWindows = 0;
        noteCounts.fill (0);
        peakRaw = 0.0f;
        for (auto* a : { &live.singingSeconds, &live.silenceSeconds, &live.sibilantSeconds, &live.lowMidi, &live.highMidi })
            a->store (0.0f);
        live.levelDb.store (-100.0f);
        live.peakDb.store (-100.0f);
        live.clipped.store (0);
        live.beat.store (false);
        state.store (running);
        st = running;
    }
    if (st != running) return;

    // Raw take (and beat).
    const size_t m = std::min ((size_t) n, recVoice.size() - std::min (recLength, recVoice.size()));
    for (size_t i = 0; i < m; ++i)
    {
        recVoice[recLength + i] = raw[i];
        recBeat[recLength + i] = hasBeat ? rawBeatIn[i] : 0.0f;
        recHasBeat |= hasBeat && std::abs (rawBeatIn[i]) > 1.0e-5f;
    }
    recLength += m;

    // Live feedback in 10 ms windows.
    const int window = std::max (1, (int) (0.01 * fs));
    for (int i = 0; i < n; ++i)
    {
        const float x = raw[i];
        const float a = std::abs (x);
        peakRaw = std::max (peakRaw, a);
        if (a >= 0.985f) ++clipCount;
        winPow += (double) x * x;
        const float h = liveHp.process (x);
        winHf += (double) h * h;
        if (++winFill < window) continue;

        const double db = 10.0 * std::log10 (winPow / winFill + 1.0e-20);
        // The noise floor follows the quietest windows and creeps up slowly (1 dB/s), never into the singing.
        if (winCount == 0 || db < liveFloorDb) liveFloorDb = db;
        else liveFloorDb = std::min (liveFloorDb + 0.01, std::max (liveFloorDb, levelEma - 20.0));
        const bool singing = db > -60.0 && db > liveFloorDb + 12.0;
        if (singing)
        {
            ++singingWindows;
            levelEma = levelEma < -99.0 ? db : levelEma + (db - levelEma) * 0.005;
            if (winHf > 0.4 * winPow) ++sibilantWindows;
        }
        else if (db < liveFloorDb + 6.0)
            ++silenceWindows;
        winPow = winHf = 0.0;
        winFill = 0;
        ++winCount;
    }

    // Sung range from the analysis frames (a note counts once it was held for a moment).
    for (int i = 0; i < frames; ++i)
    {
        const auto& f = frameBuffer[(size_t) i];
        if (! f.voiced || f.f0 <= 0.0f || f.rmsDb < -50.0f) continue;
        const int note = (int) std::lround (69.0 + 12.0 * std::log2 (f.f0 / 440.0));
        if (note >= 0 && note < 128) ++noteCounts[(size_t) note];
    }
    int low = 0, high = 0;
    for (int k = 0; k < 128; ++k)
        if (noteCounts[(size_t) k] >= 6) { if (low == 0) low = k; high = k; }

    live.singingSeconds.store ((float) singingWindows * 0.01f);
    live.silenceSeconds.store ((float) silenceWindows * 0.01f);
    live.sibilantSeconds.store ((float) sibilantWindows * 0.01f);
    live.levelDb.store ((float) levelEma);
    live.peakDb.store (20.0f * std::log10 (peakRaw + 1.0e-9f));
    live.clipped.store (clipCount);
    live.lowMidi.store ((float) low);
    live.highMidi.store ((float) high);
    live.beat.store (recHasBeat);

    const float prog = (float) ((double) singingWindows * 0.01 / analyzeSeconds);
    progress.store (std::min (1.0f, prog));
    if (prog >= 1.0f || recLength >= recVoice.size()) state.store (done);
}

void VocalEngine::process (const float* inA, const float* inB, const float* sideA, const float* sideB, int numSamples,
                           float* outL, float* outR, const Values& v, const Context& ctx)
{
    inGain.setTargetValue ((float) dbToGain (v[pInput]));
    outGain.setTargetValue ((float) dbToGain (v[pOutput]));
    bypassMix.setTargetValue (on (v, pBypass) ? 1.0f : 0.0f);
    dryWet.setTargetValue (pct (v, pDryWet));
    chain.startBlock (ctx.ppq, ctx.playing);
    chain.setListen (idx (v, pListenModule));
    chain.setScope (&scopeIn, &scopeOut, scopeEqInstance.load (std::memory_order_relaxed));
    const bool tracking = on (v, pTracking);

    float inMax = 0.0f, outMax = 0.0f, grChunk = 0.0f, deessChunk = 0.0f, limChunk = 0.0f;
    bool breathing = false;
    std::array<float, numChainSlots> grPeak {};

    for (int start = 0; start < numSamples; start += chunkSize)
    {
        // Smoothed macros (0..1, 0.5 = as set).
        macros.clean    += (pct (v, pMClean)    - macros.clean)    * macroCoef;
        macros.deess    += (pct (v, pMDeess)    - macros.deess)    * macroCoef;
        macros.compress += (pct (v, pMCompress) - macros.compress) * macroCoef;
        macros.body     += (pct (v, pMBody)     - macros.body)     * macroCoef;
        macros.presence += (pct (v, pMPresence) - macros.presence) * macroCoef;
        macros.air      += (pct (v, pMAir)      - macros.air)      * macroCoef;

        // The analysis follows the song's key and scale, so the tuner shows the target note without Tune too.
        // The voice analysis: Tune's own when Tune runs in front of every breath control (no second pitch
        // detector), otherwise a detector on the input.
        const auto& now = chain.getChain();
        const int tuneIndex = now.indexOf ({ MType::tune, 0 }), breathIndex = now.indexOf ({ MType::breath, 0 });
        useTuneAnalysis = chain.isModuleOn (tuneIndex) && (breathIndex < 0 || breathIndex > tuneIndex);
        const PitchCorrector& source = useTuneAnalysis ? chain.getTuneCorrector() : analyzer;
        chain.setTuneAnalysis (useTuneAnalysis);
        // input timeline = the analysis' own timeline + offset (a detector may have started or paused later)
        analysisOffset = (int) (inputTime - source.samplesIn()) - (useTuneAnalysis ? chain.getLatencyBefore (tuneIndex) : 0);
        analyzer.setParams (idx (v, pKey), (Scale) idx (v, pScale), 0.0, 50.0);
        analyzer.setReference (v[pTuneRef]);
        chain.configure (v, ctx, macros, tracking, &source, inputTime, analysisOffset);
        const int latency = chain.getLatency();
        runningLatency.store (latency);
        tuneShown.store (chain.hasActiveTune());
        const int n = std::min (chunkSize, numSamples - start);
        const bool listening = chain.isListening();

        for (int i = 0; i < n; ++i)
        {
            const float a = inA[start + i];
            const float b = inB != nullptr ? inB[start + i] : a;
            inMax = std::max (inMax, std::max (std::abs (a), std::abs (b)));
            const float x0 = 0.5f * (a + b);
            rawIn[(size_t) i] = x0;
            const float beat = sideA == nullptr ? 0.0f : sideB != nullptr ? 0.5f * (sideA[start + i] + sideB[start + i]) : sideA[start + i];
            rawBeat[(size_t) i] = beat;
            beatEnv = beatCoef * beatEnv + (1.0 - beatCoef) * (double) beat * beat;
            const float x = x0 * inGain.getNextValue();

            if (! useTuneAnalysis)
            {
                float harm[PitchCorrector::numHarmonies];
                analyzer.process (x, true, harm);   // analysis only: the audio is not changed
                chain.addBreathSample (x, inputTime);
            }
            dryDelay.push (x0);
            dryRef[(size_t) i] = tracking ? x0 : dryDelay.read (1.0 + latency);

            float l = x, r = x;
            chain.process (l, r, beat, inputTime);
            ++inputTime;

            const float og = outGain.getNextValue();
            const float mix = dryWet.getNextValue();
            if (listening)
                l = r = l * og;   // LISTEN: only what the module removes or adds
            else
            {
                l = (l * og) * mix + dryRef[(size_t) i] * (1.0f - mix);
                r = (r * og) * mix + dryRef[(size_t) i] * (1.0f - mix);
            }
            scopeL.push (l);
            scopeR.push (r);
            wetL[(size_t) i] = l;
            wetR[(size_t) i] = r;
        }

        const int frames = (useTuneAnalysis ? chain.getTuneCorrector() : analyzer).takeFrames (frameBuffer.data(), (int) frameBuffer.size());
        for (int k = 0; k < frames; ++k)
        {
            frameBuffer[(size_t) k].centre += analysisOffset;   // on the input timeline
            chain.addAnalysisFrame (frameBuffer[(size_t) k]);
        }
        accumulate (rawIn.data(), rawBeat.data(), sideA != nullptr, n, frames);

        grChunk = std::max (grChunk, chain.getCompGr());
        deessChunk = std::max (deessChunk, chain.getDeessGr());
        limChunk = std::max (limChunk, chain.getLimiterGr());
        breathing |= chain.isBreathReducing();
        const auto& c = chain.getChain();
        for (int k = 0; k < c.size; ++k) grPeak[(size_t) k] = std::max (grPeak[(size_t) k], chain.getModuleGr (k));

        // Level-matched bypass.
        for (int i = 0; i < n; ++i)
        {
            const double dref = dryRef[(size_t) i];
            const double w = 0.5 * (wetL[(size_t) i] + wetR[(size_t) i]);
            if (dref * dref > 1.0e-6)
            {
                dryPow = matchCoef * dryPow + (1.0 - matchCoef) * dref * dref;
                wetPow = matchCoef * wetPow + (1.0 - matchCoef) * w * w;
            }
            if (dryPow > 1.0e-9 && wetPow > 1.0e-9)
                matchGain.setTargetValue ((float) juce::jlimit (0.063, 15.8, std::sqrt (wetPow / dryPow)));

            const float m = bypassMix.getNextValue();
            const float dm = juce::jlimit (-1.0f, 1.0f, (float) dref * matchGain.getNextValue());
            const float l = wetL[(size_t) i] * (1.0f - m) + dm * m;
            const float r = wetR[(size_t) i] * (1.0f - m) + dm * m;
            outL[start + i] = l;
            outR[start + i] = r;
            loudness.process (l, r);
            outMax = std::max (outMax, std::max (std::abs (l), std::abs (r)));
            corrLR = corrCoef * corrLR + (1.0 - corrCoef) * (double) l * r;
            corrLL = corrCoef * corrLL + (1.0 - corrCoef) * (double) l * l;
            corrRR = corrCoef * corrRR + (1.0 - corrCoef) * (double) r * r;
        }
    }

    // Display values.
    const auto& c = chain.getChain();
    for (int k = 0; k < c.size; ++k) moduleGr[(size_t) c[k].id()].store (grPeak[(size_t) k]);
    for (int inst = 0; inst < numEqInstances; ++inst)
        for (int b = 0; b < numEqBands; ++b)
        {
            eqGains[(size_t) (inst * numEqBands + b)].store (chain.getEqAppliedGain (inst, b));
            eqFreqs[(size_t) (inst * numEqBands + b)].store (chain.getEqFrequency (inst, b));
        }
    const double norm = std::sqrt (corrLL * corrRR);
    correlation.store (norm > 1.0e-12 ? (float) juce::jlimit (-1.0, 1.0, corrLR / norm) : 1.0f);
    beatPresent.store (10.0 * std::log10 (beatEnv + 1.0e-20) > -55.0);
    inPeak.store (std::max (inMax, inPeak.load()));
    outPeak.store (std::max (outMax, outPeak.load()));
    grMax.store (std::max (grChunk, grMax.load()));
    deessMax.store (std::max (deessChunk, deessMax.load()));
    limMax.store (std::max (limChunk, limMax.load()));
    breathActive.store (breathing);
    gateOpen.store (chain.isGateOpen());
}
} // namespace vs
