#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Params.h"
#include "dsp/Dynamics.h"
#include "dsp/PitchCorrector.h"
#include "dsp/VocalFx.h"
#include "dsp/Spectral.h"
#include "dsp/Cleanup.h"
#include "dsp/Creative.h"
#include "dsp/ProEq.h"
#include "dsp/ProDynamics.h"
#include "dsp/GritPro.h"
#include "dsp/ProDelay.h"
#include "dsp/ProReverb.h"
#include "dsp/Motion.h"
#include "VoiceAnalysis.h"
#include <atomic>

namespace vs
{
// Host and analysis context that is not a parameter.
struct Context
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
    std::array<gs::Resonance, 3> resonances {};
};

// The BASIC macros, smoothed (0..1, 0.5 = exactly as set).
struct Macros { float clean = 0.5f, deess = 0.5f, compress = 0.5f, body = 0.5f, presence = 0.5f, air = 0.5f; };

// Lock-free single-producer/single-consumer sample FIFO for the displays.
class ScopeFifo
{
public:
    ScopeFifo() : fifo (8192) { data.resize (8192); }
    void push (float v) noexcept
    {
        int s1, n1, s2, n2;
        fifo.prepareToWrite (1, s1, n1, s2, n2);
        if (n1 > 0) data[(size_t) s1] = v;
        fifo.finishedWrite (n1 + n2);
    }
    int pull (float* dest, int max) noexcept
    {
        int s1, n1, s2, n2;
        fifo.prepareToRead (max, s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) dest[i] = data[(size_t) (s1 + i)];
        for (int i = 0; i < n2; ++i) dest[n1 + i] = data[(size_t) (s2 + i)];
        fifo.finishedRead (n1 + n2);
        return n1 + n2;
    }

private:
    juce::AbstractFifo fifo;
    std::vector<float> data;
};

// One voice of a built-in harmony style (see the table in ChainProcessor.cpp).
// interval: 0 Unison, 1-5 = 2nd..6th up, 6 = octave up, 7-11 = 2nd..6th down, 12 = octave down.
// character: 0 Natural, 1 Soft, 2 Airy, 3 Whisper.
struct HarmonyVoiceDef { bool on; int interval; float levelDb, pan, formant, detune, delayMs; int character; };
HarmonyVoiceDef harmonyStyleVoice (int style, int voice);

// The tone EQ: the EQ that also runs the tone stage (the BASIC Body / Presence / Air knobs) and the tone
// match. The first EQ with the AI Tone or AI Full role, else the first AI EQ, else the first EQ.
ModuleRef toneEqOf (const Chain&, const Values&);
// What LISTEN plays for a module: what it removes (true) or what it adds.
bool listenRemoves (MType);

namespace units
{
inline float pct (const Values& v, int p) { return v[(size_t) p] * 0.01f; }
inline bool on (const Values& v, int p) { return v[(size_t) p] > 0.5f; }
inline int idx (const Values& v, int p) { return juce::roundToInt (v[(size_t) p]); }

struct CleanEq
{
    struct Side { std::array<Biquad, 3> hpf; gs::DynamicEq mud, nasal; Biquad boxy; std::array<gs::DynamicEq, 3> tame; };
    std::array<Side, 2> side;
    double fs = 48000.0;
    int slope = -1;
    float lastHpf = -1.0f, lastBoxyF = -1.0f, lastBoxyDb = 1.0e9f;

    void prepare (double sampleRate);
    void configure (const Values&, const Macros&, const std::array<gs::Resonance, 3>&);
    static inline float run (Side& s, float x) noexcept
    {
        for (auto& f : s.hpf) x = f.process (x);
        x = s.mud.process (x);
        x = s.boxy.process (x);
        x = s.nasal.process (x);
        for (auto& t : s.tame) x = t.process (x);
        return x;
    }
    inline void process (float& l, float& r, bool stereo) noexcept { l = run (side[0], l); r = stereo ? run (side[1], r) : l; }
};

struct Declick
{
    std::array<DeClicker, 2> dc;
    void prepare (double fs) { for (auto& d : dc) d.prepare (fs); }
    void configure (const Values& v) { for (auto& d : dc) d.setAmount (pct (v, pDeclick), pct (v, pDeclickSens)); }
    int latency (bool tracking) const { return tracking ? 0 : dc[0].getLatency(); }
    inline void process (float& l, float& r, bool stereo, bool tracking) noexcept
    {
        l = dc[0].process (l, tracking);
        r = stereo ? dc[1].process (r, tracking) : l;
    }
};

struct Denoise
{
    std::array<SpectralCleaner, 2> sc;
    void prepare (double fs) { for (auto& s : sc) s.prepare (fs); }
    void configure (const Values&);
    int latency (bool tracking) const { return tracking ? 0 : sc[0].getLatency(); }
    inline void process (float& l, float& r, bool stereo, bool tracking) noexcept
    {
        if (tracking) return;   // tracking: no spectral processing, no latency
        l = sc[0].process (l);
        r = stereo ? sc[1].process (r) : l;
    }
};

struct Gate
{
    ProGate g;
    void prepare (double fs) { g.prepare (fs); }
    void configure (const Values& v, int inst)
    {
        g.setParams (v[(size_t) modParam (MType::gate, inst, gThr)], v[(size_t) modParam (MType::gate, inst, gRange)],
                     v[(size_t) modParam (MType::gate, inst, gAttack)], v[(size_t) modParam (MType::gate, inst, gHold)],
                     v[(size_t) modParam (MType::gate, inst, gRelease)]);
    }
    inline void process (float& l, float& r, bool stereo) noexcept
    {
        if (stereo) g.processStereo (l, r);
        else        r = l = g.process (l);
    }
};

struct Plosive
{
    std::array<gs::DynamicEq, 2> eq;
    void prepare (double fs) { for (auto& e : eq) e.prepare (fs); }
    void configure (const Values& v, int inst)
    {
        for (auto& e : eq)
        {
            e.setParams (v[(size_t) modParam (MType::plosive, inst, plFreq)], 0.7, -2.5, pct (v, modParam (MType::plosive, inst, plAmount)) * 12.0);
            e.updateCoefficients();
        }
    }
    inline void process (float& l, float& r, bool stereo) noexcept { l = eq[0].process (l); r = stereo ? eq[1].process (r) : l; }
};

// Breaths are found from the voice analysis (unvoiced, clearly quieter than the singing, not sibilant).
// The decision needs about 30 ms of look-ahead: after the pitch engine or the denoiser it is there; at the
// front of the chain the module delays the voice by the missing part.
struct Breath
{
    BreathControl control;
    Biquad hf;
    std::array<gs::DelayLine, 2> delay;
    double pow = 0.0, hfPow = 0.0;
    int need = 1400, extra = 0;
    float lastGain = 1.0f;

    void prepare (double fs);
    void configure (const Values& v) { control.setAmount (pct (v, pBreath), pct (v, pBreathSens)); }
    int latencyFor (int latencyBefore, bool tracking) const { return tracking ? 0 : std::max (0, need - latencyBefore); }
    // Level statistics where the voice is analysed (so they are there when the analysis frames arrive).
    // t: the moment on the input timeline.
    inline void addSample (float m, int64_t t) noexcept
    {
        const float h = hf.process (m);
        pow += (double) m * m;
        hfPow += (double) h * h;
        if ((t + 1) % BreathControl::chunk == 0)
        {
            control.addChunk (t / BreathControl::chunk, (float) (10.0 * std::log10 (pow / BreathControl::chunk + 1.0e-20)),
                              (float) (hfPow / (pow + 1.0e-20)));
            pow = hfPow = 0.0;
        }
    }

    inline void process (float& l, float& r, bool stereo, int64_t inputTime, int latencyBefore) noexcept
    {
        const int64_t t = inputTime - latencyBefore;   // the moment on the input timeline that is here now
        if (extra > 0)
        {
            delay[0].push (l);
            delay[1].push (r);
            l = delay[0].read (1.0 + extra);
            r = stereo ? delay[1].read (1.0 + extra) : l;
        }
        lastGain = control.gainAt (t - extra);
        l *= lastGain;
        r = stereo ? r * lastGain : l;
    }
};

struct Ride
{
    Leveler lev;
    void prepare (double fs) { lev.prepare (fs); }
    void configure (const Values& v) { lev.setParams (v[pRideTarget], pct (v, pRide) * 9.0, v[pRideSpeed]); }
    inline void process (float& l, float& r, bool stereo) noexcept
    {
        if (stereo) lev.processStereo (l, r);
        else        r = l = lev.process (l);
    }
};

// Tune: the pitch engine (tuning, pitch and formant shift, robot) and up to four harmony voices, which
// make the voice stereo. It works on the mono voice: a stereo signal in front of it is folded to mono.
struct Tune
{
    PitchCorrector pitch;
    struct HarmonyMix { bool on = false; float gainL = 0.0f, gainR = 0.0f; double delay = 0.0; int character = 0; };
    std::array<HarmonyMix, 4> mix {};
    std::array<gs::DelayLine, 4> hvDelay;
    std::array<Biquad, 4> hvLp, hvHp, hvShelf, hvNoise;
    std::array<double, 4> hvEnv {};
    Biquad hpL, hpR;
    juce::SmoothedValue<float> level;
    uint32_t noiseSeed = 22222;
    int lastChar[4] { -1, -1, -1, -1 };
    bool harmonyOn = false;
    double fs = 48000.0;

    void prepare (double sampleRate);
    void configure (const Values&);
    int latency (bool tracking) const { return tracking ? 0 : pitch.getLatency(); }
    void process (float& l, float& r, bool stereoIn, bool tracking) noexcept;
};

struct Eq
{
    std::array<ProEq, 2> eq;
    std::array<std::array<Biquad, 4>, 2> match;
    std::array<std::array<Biquad, 3>, 2> tone;
    std::array<float, 4> lastMatch { 99, 99, 99, 99 };
    std::array<double, 3> lastTone { 1.0e9, 1.0e9, 1.0e9 };
    std::array<float, numEqBands> freqs {};
    bool isTone = false;
    double fs = 48000.0;

    void prepare (double sampleRate);
    // follow: per band the frequency to use (Follow mode), 0 = the parameter.
    void configure (const Values&, int inst, bool toneEq, double airDb, const Macros&, const float* follow);
    static inline float run (ProEq& e, std::array<Biquad, 4>& m, std::array<Biquad, 3>& t, bool toneEq, float x) noexcept
    {
        if (toneEq) for (auto& b : m) x = b.process (x);
        x = e.process (x);
        if (toneEq) x = t[2].process (t[1].process (t[0].process (x)));
        return x;
    }
    inline void process (float& l, float& r, bool stereo) noexcept
    {
        l = run (eq[0], match[0], tone[0], isTone, l);
        r = stereo ? run (eq[1], match[1], tone[1], isTone, r) : l;
    }
};

struct Comp
{
    StyledCompressor c;
    void prepare (double fs) { c.prepare (fs); }
    void configure (const Values& v, int inst, const Macros& m)
    {
        auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::comp, inst, f)]; };
        const bool ai = juce::roundToInt (p (cRole)) != compManual;
        const double offset = ai ? -(m.compress - 0.5) * 20.0 : 0.0;   // the COMPRESS macro moves the AI's compressors
        c.setParams (juce::roundToInt (p (cStyle)), p (cThr) + offset, p (cRatio), p (cKnee), p (cAttack), p (cRelease), p (cMakeup),
                     p (cAutoMakeup) > 0.5f, 1.0, p (cScHpf));
    }
    inline void process (float& l, float& r, bool stereo) noexcept
    {
        if (stereo) c.processStereo (l, r);
        else        r = l = c.process (l);
    }
    float gr() const { return (float) c.getGainReductionDb(); }
};

struct MultibandUnit
{
    std::array<Multiband, 2> mb;
    void prepare (double fs) { for (auto& m : mb) m.prepare (fs); }
    void configure (const Values& v, int inst)
    {
        auto p = [&v, inst] (int f) { return (double) v[(size_t) modParam (MType::multiband, inst, f)]; };
        for (auto& m : mb)
            m.setParams (p (mbLowX), p (mbHighX), { p (mbLThr), p (mbMThr), p (mbHThr) }, { p (mbLRatio), p (mbMRatio), p (mbHRatio) },
                         { p (mbLGain), p (mbMGain), p (mbHGain) });
    }
    inline void process (float& l, float& r, bool stereo) noexcept { l = mb[0].process (l); r = stereo ? mb[1].process (r) : l; }
    float gr() const { return (float) std::max ({ mb[0].getGainReductionDb (0), mb[0].getGainReductionDb (1), mb[0].getGainReductionDb (2) }); }
};

// De-esser, with an optional air stage (a second, higher band that tames the sizzle an air boost adds).
struct Deess
{
    DeEsser main, air;
    bool airOn = false;
    double fs = 48000.0;
    void prepare (double sampleRate) { fs = sampleRate; main.prepare (fs); air.prepare (fs); }
    void configure (const Values&, int inst, const Macros&, double airDb);
    inline void process (float& l, float& r, bool stereo) noexcept
    {
        if (stereo)
        {
            main.processStereo (l, r);
            if (airOn) air.processStereo (l, r);
            return;
        }
        l = main.process (l);
        if (airOn) l = air.process (l);
        r = l;
    }
    float gr() const { return (float) (main.getReductionDb() + (airOn ? air.getReductionDb() : 0.0)); }
};

struct Saturation
{
    std::array<GritPro, 2> g;
    void prepare (double fs) { for (auto& x : g) x.prepare (fs); }
    void configure (const Values&, int inst);
    inline void process (float& l, float& r, bool stereo) noexcept { l = g[0].process (l); r = stereo ? g[1].process (r) : l; }
};

struct Air
{
    std::array<Exciter, 2> ex;
    void prepare (double fs) { for (auto& e : ex) e.prepare (fs); }
    void configure (const Values& v, int inst)
    {
        auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::air, inst, f)]; };
        for (auto& e : ex) e.set (p (aAmount) * 0.01, p (aFreq), juce::roundToInt (p (aMode)), p (aDrive) * 0.01);
    }
    inline void process (float& l, float& r, bool stereo) noexcept { l = ex[0].process (l); r = stereo ? ex[1].process (r) : l; }
};

struct Modulation
{
    ProModulation mod;
    void prepare (double fs) { mod.prepare (fs); }
    void configure (const Values&, int inst, const Context&);
    inline void process (float& l, float& r) noexcept
    {
        float ol, or_;
        mod.process (l, r, ol, or_);
        l = ol;
        r = or_;
    }
};

struct Doubler
{
    DoublerPro dbl;
    WidthTools width;
    void prepare (double fs) { dbl.prepare (fs); width.prepare (fs); }
    void configure (const Values& v, int inst)
    {
        auto p = [&v, inst] (int f) { return v[(size_t) modParam (MType::doubler, inst, f)]; };
        dbl.set (p (dAmount) * 0.01, juce::roundToInt (p (dVoices)) == 1 ? 4 : 2, p (dSpread) * 0.01, p (dDelay), p (dDetune), p (dTight) * 0.01);
        width.set (p (dMicroShift) * 0.01, p (dHaas), 1.0);
    }
    inline void process (float& l, float& r, bool stereoIn) noexcept
    {
        const float x = stereoIn ? 0.5f * (l + r) : l;
        float dl, dr;
        dbl.process (x, dl, dr);
        l += dl;
        r += dr;
        width.process (x, l, r);
    }
};

struct FanUnit
{
    Fan fan;
    void prepare (double fs) { fan.prepare (fs); }
    void configure (const Values&, const Context&);
    inline void process (float& l, float& r) noexcept { fan.process (l, r); }
};

struct StutterUnit
{
    Stutter st;
    void prepare (double fs) { st.prepare (fs); }
    void configure (const Values& v, const Context& ctx)
    {
        st.setParams (pct (v, pStutter), idx (v, pStutterRate), ctx.bpm, idx (v, pStutterMode), 1.0, pct (v, pStutterVar));
    }
    inline void process (float& l, float& r) noexcept { st.process (l, r); }
};

struct FilterUnit
{
    FilterSweep f;
    void prepare (double fs) { f.prepare (fs); }
    void configure (const Values&, int inst, const Context&);
    inline void process (float& l, float& r) noexcept { f.process (l, r); }
};

struct Imager
{
    StereoImager img;
    WidthTools width;
    void prepare (double fs) { img.prepare (fs); width.prepare (fs); }
    void configure (const Values&, int inst);
    inline void process (float& l, float& r) noexcept
    {
        width.applyWidth (l, r);
        img.process (l, r);
    }
};

struct Sit
{
    std::array<Unmasker, 2> um;
    void prepare (double fs, int maxDelay) { for (auto& u : um) u.prepare (fs, maxDelay); }
    void configure (const Values& v, int beatDelay)
    {
        for (auto& u : um)
        {
            u.setParams (pct (v, pSit), beatDelay, v[pSitLow], v[pSitHigh], v[pSitMaxBoost], v[pSitSpeed]);
            u.update();
        }
    }
    inline void process (float& l, float& r, bool stereo, float beat) noexcept
    {
        l = um[0].process (l, beat);
        r = stereo ? um[1].process (r, beat) : l;
    }
};

struct Delay
{
    ProDelay dl;
    Ducker duck;
    juce::SmoothedValue<float> level;
    void prepare (double fs) { dl.prepare (fs); duck.prepare (fs); level.reset (fs, 0.05); }
    void configure (const Values&, int inst, const Context&);
    inline void process (float& l, float& r, bool stereoIn) noexcept
    {
        const float send = stereoIn ? 0.5f * (l + r) : l;
        const float g = level.getNextValue() * duck.gainFor (send);
        float el, er;
        dl.process (send, el, er);
        l += el * g;
        r += er * g;
    }
};

struct Reverb
{
    ProReverb rv;
    Ducker duck;
    juce::SmoothedValue<float> level;
    void prepare (double fs) { rv.prepare (fs); duck.prepare (fs); level.reset (fs, 0.05); }
    void configure (const Values&, int inst, const Context&);
    inline void process (float& l, float& r, bool stereoIn) noexcept
    {
        const float send = stereoIn ? 0.5f * (l + r) : l;
        const float g = level.getNextValue() * duck.gainFor (send);
        float rl, rr;
        rv.process (send, rl, rr);
        l += rl * g;
        r += rr * g;
    }
};

struct Reverse
{
    ReverseVerb rv;
    void prepare (double fs) { rv.prepare (fs); }
    void configure (const Values& v, const Context& ctx)
    {
        static constexpr double beats[] = { 1.0, 2.0, 4.0, 8.0 };
        rv.setParams (pct (v, pReverse), ctx.bpm, beats[juce::jlimit (0, 3, idx (v, pReverseLength))], v[pReverseDecay]);
    }
    inline void process (float& l, float& r, bool stereoIn) noexcept
    {
        const float send = stereoIn ? 0.5f * (l + r) : l;
        float ql = 0.0f, qr = 0.0f;
        rv.process (send, ql, qr);
        l += ql;
        r += qr;
    }
};

struct Limiter
{
    LookaheadLimiter lim;
    void prepare (double fs) { lim.prepare (fs); }
    void configure (const Values& v, bool tracking)
    {
        lim.setParams (v[pLimCeiling], on (v, pLimTruePeak), tracking, v[pLimDrive], v[pLimRelease], on (v, pLimAutoRelease),
                       v[pLimLookahead], idx (v, pLimStyle), pct (v, pLimLink));
    }
    int latency (bool tracking) const { return tracking ? 0 : lim.getLatency(); }
    inline void process (float& l, float& r) noexcept { lim.process (l, r); }
    float gr() const { return (float) lim.getGainReductionDb(); }
};
} // namespace units

// The chain of modules. Runs one sample at a time, reconfigured once per chunk of 32 samples.
//  - Any order: the voice enters mono and becomes stereo at the first module that makes stereo; from
//    there every module runs on both sides (dynamics linked).
//  - Latency: only the modules in the chain count. A module that is switched off still delays by its
//    latency, so switching never changes the plugin latency.
//  - MIX: every module can be blended with the signal in front of it (time-aligned).
class ChainProcessor
{
public:
    static constexpr int chunkSize = 32;

    // onlyThese: prepare just these modules (offline runs of a part of the chain); null = all of them.
    void prepare (double sampleRate, const Chain* onlyThese = nullptr);
    int getMaxLatency() const { return maxLatency; }
    // The meters of the chunk that just finished (configure calls it too).
    void updateMeters();

    // Once per chunk. analyzer: the voice analysis (EQ Follow); its timeline is `analysisOffset` samples behind
    // the chain input (0 for an analysis of the input, the latency in front of Tune for Tune's own analysis).
    void configure (const Values&, const Context&, const Macros&, bool tracking, const PitchCorrector* analyzer, int64_t inputTime,
                    int analysisOffset = 0);
    // Offline runs of a part of the chain: the tone EQ of the whole chain (the tone stage stays where it is).
    void setToneEq (ModuleRef m) { toneOverride = m; hasToneOverride = true; }
    bool isModuleOn (int index) const { return index >= 0 && index < chain.size && slots[(size_t) index].on; }
    void startBlock (double ppq, bool playing);
    void addAnalysisFrame (const PitchFrame& f) { breath.control.addFrame (f); }
    // The breath statistics come from the input (analysis of the input) or from Tune's input (Tune's analysis).
    void addBreathSample (float x, int64_t inputTime) noexcept { breath.addSample (x, inputTime); }
    void setTuneAnalysis (bool on) { tuneAnalysis = on; }

    // One sample through the chain (l == r for the mono voice). beat: the sidechain; inputTime: the input
    // sample count (the moment entering the chain).
    void process (float& l, float& r, float beat, int64_t inputTime) noexcept;

    const Chain& getChain() const { return chain; }
    int getLatency() const { return totalLatency; }
    int getLatencyBefore (int index) const { return index >= 0 && index < chain.size ? slots[(size_t) index].latencyBefore : totalLatency; }

    // Offline (AI): the mono signal entering module `index` is appended to dest; with stopThere the rest
    // of the chain is skipped (the output is silent).
    void setTap (std::vector<float>* dest, bool stopThere, int index) { tap = dest; tapOnly = stopThere; tapIndex = index; }

    // LISTEN: hear only what one module removes or adds (0 = off), or one EQ band (eqSolo 1..64).
    void setListen (int moduleId) { listenId = moduleId; }
    bool isListening() const { return listenSlot >= 0 || soloSlot >= 0; }

    // The EQ shown in the editor feeds the spectrum display.
    void setScope (ScopeFifo* in, ScopeFifo* out, int eqInstance) { scopeIn = in; scopeOut = out; scopeEq = eqInstance; }

    // Meters, per chunk.
    float getModuleGr (int index) const { return index >= 0 && index < chain.size ? slots[(size_t) index].gr : 0.0f; }
    float getCompGr() const { return compGr; }
    float getDeessGr() const { return deessGr; }
    float getLimiterGr() const { return limiterGr; }
    float getCleanupReduction() const { return denoise.sc[0].reductionDb.load(); }
    bool isBreathReducing() const { return breathReducing; }
    bool isGateOpen() const { return gateOpen; }
    float getCorrelation() const { return correlation; }
    float getEqAppliedGain (int inst, int band) const { return eqs[(size_t) inst].eq[0].getAppliedGain (band); }
    float getEqFrequency (int inst, int band) const { return eqs[(size_t) inst].freqs[(size_t) band]; }
    SpectralCleaner& getSpectral() { return denoise.sc[0]; }
    void setNoiseProfile (const std::vector<float>& p) { for (auto& s : denoise.sc) s.setProfile (p); }
    const PitchCorrector& getTuneCorrector() const { return tune.pitch; }
    PitchCorrector& getTuneCorrector() { return tune.pitch; }
    bool hasActiveTune() const { const int i = chain.indexOf ({ MType::tune, 0 }); return i >= 0 && slots[(size_t) i].on; }
    // Latency of the chain in the given state (any thread: only reads what prepare set).
    int latencyFor (const Values&) const;

private:
    struct Slot
    {
        ModuleRef m;
        bool on = true, stereoIn = false, stereoOut = false;
        bool active = true;   // runs: switched on, or still fading out after being switched off
        int latency = 0, latencyBefore = 0;
        float mixFrom = 1.0f, mixTo = 1.0f;
        float gr = 0.0f;
    };

    void processModule (Slot&, int index, float& l, float& r, float beat, int64_t inputTime) noexcept;
    int latencyOf (ModuleRef, int latencyBefore, bool trackingMode) const;

    double fs = 48000.0;
    bool tracking = false;
    Chain chain;
    std::array<Slot, numChainSlots> slots {};
    int totalLatency = 0, maxLatency = 0, maxModuleLatency = 0, stereoFrom = numChainSlots, rampPos = 0;
    std::array<float, maxModuleId + 1> mixState {};
    // Switching a module on or off fades it in or out (about 10 ms) instead of jumping: no click.
    // Per module: 0 = off, 1 = on, negative = not known yet (the first chunk after prepare takes the state as it is).
    std::array<float, maxModuleId + 1> onFade {};
    float fadeStep = 1.0f;
    bool fadeKnown = false;

    // Dry copies for the MIX of modules with latency (and for switched-off ones), per chain slot.
    std::array<std::array<gs::DelayLine, 2>, numChainSlots> dry;

    // Listening and band solo.
    int listenId = 0, listenSlot = -1, soloSlot = -1, soloInstance = 0, soloBand = -1;
    float soloFreq = -1.0f, soloQ = -1.0f;
    Biquad soloFilter;
    gs::DelayLine deltaDelay;
    float delta = 0.0f;
    int deltaLatency = 0;

    // Taps and scopes.
    std::vector<float>* tap = nullptr;
    bool tapOnly = false;
    int tapIndex = 0;
    ScopeFifo* scopeIn = nullptr;
    ScopeFifo* scopeOut = nullptr;
    int scopeEq = 0;
    bool scoped = false, tuneAnalysis = false, hasToneOverride = false;
    ModuleRef toneOverride;

    // EQ Follow: the last frequency of each band (kept while the voice is unvoiced).
    std::array<std::array<float, numEqBands>, numEqInstances> followFreq {};

    // Meters.
    float compGr = 0.0f, deessGr = 0.0f, limiterGr = 0.0f, correlation = 1.0f;
    bool breathReducing = false, gateOpen = false;

    // The modules.
    units::CleanEq cleanEq;
    units::Declick declick;
    units::Denoise denoise;
    std::array<units::Gate, maxInstancesOf (MType::gate)> gates;
    std::array<units::Plosive, maxInstancesOf (MType::plosive)> plosives;
    units::Breath breath;
    units::Ride ride;
    units::Tune tune;
    std::array<units::Eq, maxInstancesOf (MType::eq)> eqs;
    std::array<units::Comp, maxInstancesOf (MType::comp)> comps;
    std::array<units::MultibandUnit, maxInstancesOf (MType::multiband)> multibands;
    std::array<units::Deess, maxInstancesOf (MType::deesser)> deessers;
    std::array<units::Saturation, maxInstancesOf (MType::saturation)> sats;
    std::array<units::Air, maxInstancesOf (MType::air)> airs;
    std::array<units::Modulation, maxInstancesOf (MType::modulation)> mods;
    std::array<units::Doubler, maxInstancesOf (MType::doubler)> doublers;
    units::FanUnit fan;
    units::StutterUnit stutter;
    std::array<units::FilterUnit, maxInstancesOf (MType::filter)> filters;
    std::array<units::Imager, maxInstancesOf (MType::imager)> imagers;
    units::Sit sit;
    std::array<units::Delay, maxInstancesOf (MType::delay)> delays;
    std::array<units::Reverb, maxInstancesOf (MType::reverb)> reverbs;
    units::Reverse reverse;
    units::Limiter limiter;
};
} // namespace vs
