#pragma once

// Basslayer sound engine. Plain C++ with no JUCE dependency, so it can be tested on its own.
// Ported from the Whoop Bass Lab v3 web demo: a mono sine with a per-note pitch "whoop".

#include <algorithm>
#include <array>
#include <cmath>

#include "Lfo.h"
#include "Timbre.h"

namespace basslayer
{

enum class WhoopMode { off = 0, everyNote = 1, velocity = 2 };

struct Params
{
    float tuneCents      = 0.0f;
    WhoopMode whoopMode  = WhoopMode::velocity;
    float whoopDepth     = 12.0f;   // semitones at full amount
    float whoopTimeMs    = 150.0f;
    float whoopCurve     = 2.2f;    // low: even glide. high: sharp drop, long tail
    float whoopThreshold = 105.0f;  // velocity mode: starts here, full at 127
    bool  whoopRise      = false;   // false: starts above the note and drops. true: starts below
    float attackMs       = 3.0f;
    float decayMs        = 150.0f;
    float sustain        = 0.2f;    // 0 to 1
    float releaseMs      = 60.0f;
    float velToLevelDb   = 9.0f;

    bool  laneOn         = false;
    float slideMs        = 70.0f;
    float ratchetGate    = 0.75f;   // length of each repeat, as a share of its slot
    float ratchetFade    = 0.25f;   // how much later repeats lose in velocity

    bool  duckOn         = false;
    float duckDepthDb    = 18.0f;
    float duckHoldMs     = 30.0f;
    float duckRecoveryMs = 170.0f;

    Wave wave = Wave::sine;

    TimbreParams timbre;
    std::array<LfoParams, 2> lfos {};
};

// The settings as they stand at one moment, with both LFOs applied. The knob value is the centre of each movement.
inline Params withLfos (const Params& p, double songQuarters, double bpm)
{
    auto m = p;

    for (size_t i = 0; i < p.lfos.size(); ++i)
    {
        const auto& lfo = p.lfos[i];

        if (lfo.target == LfoTarget::off)
            continue;

        const auto amount = lfo.depth * lfoValue (lfo, songQuarters, (int) i, 0.010 * bpm / 60.0);
        const auto push = [&] (float& value) { value = (float) modulated (lfo.target, value, amount); };

        switch (lfo.target)
        {
            case LfoTarget::tone:      push (m.timbre.toneHz); break;
            case LfoTarget::cutoff:    m.timbre.cutoffShift += (float) amount; break; // applied after key tracking
            case LfoTarget::resonance: push (m.timbre.resonance); break;
            case LfoTarget::drive:     push (m.timbre.driveDb); break;
            case LfoTarget::fold:      push (m.timbre.fold); break;
            case LfoTarget::crush:     push (m.timbre.crush); break;
            case LfoTarget::noise:     push (m.timbre.noise); break;
            case LfoTarget::duck:      push (m.duckDepthDb); break;
            case LfoTarget::whoop:     push (m.whoopDepth); break;
            case LfoTarget::off:       break;
        }
    }

    return m;
}

// One step of the 16-step lane. The host's notes supply pitch, velocity, length and timing.
struct Step
{
    int  whoop  = 0;     // 0 off, 1 half, 2 full
    bool rise   = false;
    bool slide  = false;
    int  repeat = 1;     // 1 to 4

    bool operator== (const Step& o) const { return whoop == o.whoop && rise == o.rise && slide == o.slide && repeat == o.repeat; }
};

constexpr int numSteps = 16;
using Lane = std::array<Step, numSteps>;

// Where the host is at one moment. quarters counts from the start of a bar.
struct Transport
{
    bool   playing  = false;
    double quarters = 0.0;
    double bpm      = 120.0;
    double songQuarters = 0.0;  // counts from the start of the song
};

inline double noteToHz (int note, float cents)
{
    return 440.0 * std::exp2 ((note - 69 + cents / 100.0) / 12.0);
}

inline double whoopAmount (const Params& p, int velocity)
{
    switch (p.whoopMode)
    {
        case WhoopMode::off:       return 0.0;
        case WhoopMode::everyNote: return 1.0;
        case WhoopMode::velocity:  break;
    }

    return velocity >= p.whoopThreshold
             ? (velocity - p.whoopThreshold + 1.0) / (127.0 - p.whoopThreshold + 1.0)
             : 0.0;
}

// What the voices add up to for one output sample
struct VoiceSum
{
    double dry = 0.0;                                // the plain sine, used while the timbre section is off
    std::array<double, oversampling> dryWave {};     // the same for a saw or sharktooth, made at 4x
    bool hasDryWave = false;
    std::array<double, oversampling> body {}, crush {};
    double noise = 0.0;                              // summed noise envelopes
};

// Timbre settings that can move while a note sounds
struct LiveTimbre
{
    double fmDepth = 0.0, crushGain = 0.0, noiseGain = 0.0;
    double crushSteps = 4.0; // quantiser steps from zero to full level
    int crushRate = 16;
};

class Voice
{
public:
    // slideFromHz above zero glides to the note from that pitch. A whoop takes priority over a glide.
    void start (const Params& p, int midiNote, int velocity, double whoop, bool rise, double slideFromHz, double sampleRate)
    {
        sr = sampleRate;
        setPitch (p, midiNote, whoop, rise, slideFromHz);
        level = targetLevel = levelFor (p, velocity);
        levelCoef = 1.0 - coefFor (0.005);

        wave = p.wave;
        attackStep = 1.0 / std::max (1.0, p.attackMs * 0.001 * sr);
        sustain = p.sustain;
        decayCoef = coefFor (std::max (0.002, p.decayMs / 3000.0));
        releaseCoef = coefFor (std::max (0.002, p.releaseMs / 3000.0));

        const auto& t = p.timbre;
        fmRatio = t.fmRatio;
        fmSustain = t.fmSustain;
        fmCoef = coefFor (std::max (0.002, t.fmDecayMs / 3000.0));
        fmEnv = 1.0;
        fmPhase = fmOffset = 0.0;

        crushSlot = -1;
        crushHeld = 0.0;
        noiseRing.start (coefFor (std::max (0.002, t.noiseDecayMs / 3000.0)));
        ringStep = 1.0 / (0.0008 * sr);

        phase = 0.0;
        env = 0.0;
        fadeAge = -1.0;
        stage = Stage::attack;
    }

    // Move a sounding note to a new pitch and level without restarting it.
    void tie (const Params& p, int midiNote, int velocity, double whoop, bool rise)
    {
        setPitch (p, midiNote, whoop, rise, currentHz());
        targetLevel = levelFor (p, velocity);
    }

    double currentHz() const
    {
        if (std::abs (depth) > 0.0 && age < whoopSamples)
            return targetHz * std::exp2 (depth * std::pow (1.0 - age / whoopSamples, curve) / 12.0);

        if (std::abs (slideOctaves) > 0.0 && age < slideSamples)
            return targetHz * std::exp2 (slideOctaves * (1.0 - age / slideSamples));

        return targetHz;
    }

    double getTargetHz() const { return targetHz; }

    void release()
    {
        if (stage == Stage::attack || stage == Stage::decay)
            stage = Stage::release;
    }

    // A new note has taken over. The old one fades along a smooth curve: a sudden cut would click, and a long
    // overlap would let the two notes beat against each other. Noise bursts ring on, as they do in the demo.
    void choke()
    {
        release();

        if (stage != Stage::idle && fadeAge < 0.0)
            fadeAge = 0.0;
    }

    void kill()
    {
        stage = Stage::idle;
        noiseRing.level = 0.0;
        noiseRing.rising = false;
    }

    bool isActive() const      { return stage != Stage::idle; }
    bool isRinging() const     { return noiseRing.isActive(); }
    bool isHeld() const        { return stage == Stage::attack || stage == Stage::decay; }
    int  getNote() const       { return note; }

    void next (VoiceSum& sum, bool timbre, bool needDry, const Shaper& shaper, const LiveTimbre& live)
    {
        if (stage == Stage::idle && ! (timbre && isRinging()))
            return;

        const auto hz = currentHz();
        const auto startEnv = env, startGain = env * fade();

        if (wave == Wave::sine)
            sum.dry += std::sin (phase * twoPi) * startGain * level;

        const auto startPhase = phase;
        phase += hz / sr;
        age += 1.0;
        level += (targetLevel - level) * levelCoef;
        advanceEnvelope();

        if (wave != Wave::sine && needDry)
        {
            const auto subStep = hz / sr / oversampling, gainStep = (env * fade() - startGain) / oversampling;
            sum.hasDryWave = true;

            for (int i = 0; i < oversampling; ++i)
                sum.dryWave[(size_t) i] += waveAt (wave, startPhase + i * subStep, subStep) * (startGain + i * gainStep) * level;
        }

        if (timbre)
            addTimbre (sum, shaper, live, startPhase, hz / sr, startEnv, startGain);

        phase -= std::floor (phase);
    }

private:
    enum class Stage { idle, attack, decay, release };

    void setPitch (const Params& p, int midiNote, double whoop, bool rise, double slideFromHz)
    {
        note = midiNote;
        targetHz = noteToHz (midiNote, p.tuneCents);
        depth = p.whoopDepth * whoop * (rise ? -1.0 : 1.0);
        whoopSamples = std::max (1.0, p.whoopTimeMs * 0.001 * sr);
        curve = p.whoopCurve;
        slideOctaves = slideFromHz > 0.0 ? std::log2 (slideFromHz / targetHz) : 0.0;
        slideSamples = std::max (1.0, p.slideMs * 0.001 * sr);
        age = 0.0;
    }

    static double levelFor (const Params& p, int velocity)
    {
        return std::pow (10.0, -p.velToLevelDb * (1.0 - velocity / 127.0) / 20.0);
    }

    // The short envelope behind each noise burst
    struct Ring
    {
        void start (double decayCoef) { coef = decayCoef; level = 0.0; rising = true; }
        bool isActive() const         { return rising || level > 1.0e-3; }

        void advance (double step)
        {
            if (! rising)                      level *= coef;
            else if ((level += step) >= 1.0) { level = 1.0; rising = false; }
        }

        double level = 0.0, coef = 0.0;
        bool rising = false;
    };

    double fade() const
    {
        return fadeAge < 0.0 ? 1.0 : 0.5 + 0.5 * std::cos (pi * std::min (1.0, fadeAge / (fadeSeconds * sr)));
    }

    void advanceEnvelope()
    {
        switch (stage)
        {
            case Stage::attack:
                env += attackStep;
                if (env >= 1.0) { env = 1.0; stage = Stage::decay; }
                break;
            case Stage::decay:
                env = sustain + (env - sustain) * decayCoef;
                if (env < silence) stage = Stage::idle;
                break;
            case Stage::release:
                env *= releaseCoef;
                if (env < silence) stage = Stage::idle;
                break;
            case Stage::idle:
                break;
        }

        if (fadeAge >= 0.0 && (fadeAge += 1.0) >= fadeSeconds * sr)
            stage = Stage::idle;

        if (stage == Stage::idle)
            env = 0.0;
    }

    void addTimbre (VoiceSum& sum, const Shaper& shaper, const LiveTimbre& live,
                    double startPhase, double cycles, double startEnv, double startGain)
    {
        const auto envStep = (env - startEnv) / oversampling, gainStep = (env * fade() - startGain) / oversampling;
        const auto subCycles = cycles / oversampling;
        const bool useFm = live.fmDepth > 1.0e-6, useCrush = live.crushGain > 1.0e-6;
        const auto bend = subCycles * fmRatio * live.fmDepth * fmEnv;

        const bool hasBody = startGain > 0.0 || env > 0.0; // false once only noise is ringing

        for (int i = 0; hasBody && i < oversampling; ++i)
        {
            const auto at = startPhase + i * subCycles + fmOffset;
            const auto push = useFm ? bend * fastSin (fmPhase) : 0.0;
            const auto x = fastSin (at);
            const auto w = wave == Wave::sine ? x : waveAt (wave, at, subCycles + push);

            const auto gain = (startGain + i * gainStep) * level;

            sum.body[(size_t) i] += shaper.process (w, x, startEnv + i * envStep) * gain;

            if (useCrush) // hold the wave, then round it. The holds follow the note's own cycle
            {
                const auto slot = (int) std::floor ((startPhase + i * subCycles) * live.crushRate);

                if (slot != crushSlot)
                {
                    crushSlot = slot;
                    crushHeld = std::round (shaper.crushSource (w, x) * live.crushSteps) / live.crushSteps;
                }

                sum.crush[(size_t) i] += crushHeld * gain * live.crushGain;
            }

            if (useFm) // a second sine at a whole-number ratio bends the pitch of the first
            {
                fmOffset += push;
                fmPhase += subCycles * fmRatio;
            }
        }

        fmPhase -= std::floor (fmPhase);
        fmOffset -= std::floor (fmOffset);
        fmEnv = fmSustain + (fmEnv - fmSustain) * fmCoef;

        sum.noise += noiseRing.level * level;
        noiseRing.advance (ringStep);
    }

    double coefFor (double tauSeconds) const { return std::exp (-1.0 / (tauSeconds * sr)); }

    static constexpr double twoPi = 6.283185307179586;
    static constexpr double silence = 1.0e-5; // -100 dB
    static constexpr double fadeSeconds = 0.008;

    Stage stage = Stage::idle;
    int note = -1;
    double sr = 48000.0, targetHz = 55.0, phase = 0.0, age = 0.0;
    double depth = 0.0, whoopSamples = 1.0, curve = 1.0;
    double slideOctaves = 0.0, slideSamples = 1.0;
    double targetLevel = 1.0, levelCoef = 1.0;
    double env = 0.0, level = 1.0, sustain = 0.0;
    double attackStep = 1.0, decayCoef = 0.0, releaseCoef = 0.0, fadeAge = -1.0;

    Wave wave = Wave::sine;
    int fmRatio = 1;
    double fmPhase = 0.0, fmOffset = 0.0, fmEnv = 0.0, fmSustain = 0.0, fmCoef = 0.0;
    double ringStep = 1.0, crushHeld = 0.0;
    int crushSlot = -1;
    Ring noiseRing;
};

// Where the kick duck is between open (0) and fully down (1), in even steps of dB, for a kick on every beat.
// It depends only on the song position, so every pass of a loop is identical.
//
// The way down is a smooth curve in level, not in dB. A deep dip in dB would do nearly all of its work in the
// first millisecond, which clicks.
inline double duckAmount (const Params& p, const Transport& t)
{
    if (! p.duckOn || ! t.playing)
        return 0.0;

    constexpr double leadMs = 12.0, curve = 1.2; // the dip is complete as the kick lands

    const auto beatMs = 60000.0 / t.bpm;
    const auto sinceMs = (t.quarters - std::floor (t.quarters)) * beatMs;
    const auto u = std::clamp ((sinceMs - p.duckHoldMs) / p.duckRecoveryMs, 0.0, 1.0);
    const auto recovering = 1.0 - std::pow (u, curve);
    const auto x = 1.0 - (beatMs - sinceMs) / leadMs;

    if (x <= 0.0)
        return recovering;

    const auto bottomDb = std::max (1.0, (double) p.duckDepthDb);
    const auto bottom = std::pow (10.0, -bottomDb / 20.0);
    const auto gain = 1.0 - (1.0 - bottom) * x * x * x * (10.0 + x * (6.0 * x - 15.0));

    return std::max (recovering, -20.0 * std::log10 (gain) / bottomDb);
}

inline double duckGainDb (const Params& p, const Transport& t) { return -p.duckDepthDb * duckAmount (p, t); }

// Everything after the voices: filters, the two-band duck and the noise. Runs at the host rate.
class TimbreSection
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        glideCoef = 1.0 - std::exp (-1.0 / (0.005 * sr));
        fadeCoef = 1.0 - std::exp (-1.0 / (0.020 * sr));
        reset();
    }

    void reset()
    {
        for (auto* f : { &subCut1, &subCut2, &tone1, &tone2, &toneGentle, &shelf, &crushLow1, &crushLow2, &crushHigh1, &crushHigh2, &noiseHigh, &noiseLow }) f->reset();
        filter.reset();
        top.reset();
        bodyDown.reset();
        crushDown.reset();
        noise.reset (sr);
        subCut1.setHighPass (25.0, sr);
        subCut2.setHighPass (25.0, sr);
        duck = bed = 0.0;
        fresh = true;
    }

    void noteStarted (const TimbreParams& p) { top.noteStarted (p.topPunchMs, sr); }

    // Called every few samples. Everything set here glides, so automation does not step.
    void update (const TimbreParams& p, bool playing, double noteHz)
    {
        topOctaves = std::log2 (p.topHz);
        gentleTarget = p.gentleTone ? 1.0 : 0.0;
        const auto cutoff = p.keyTrack ? p.trackHarmonic * noteHz : (double) p.cutoffHz;
        cutoffOctaves = std::log2 (modulated (LfoTarget::cutoff, cutoff, p.cutoffShift));
        shaper.setTarget (p);
        toneTarget = std::log2 (p.toneHz);
        cornerTarget = std::log2 (p.duckCornerHz);
        noiseHighTarget = std::log2 (p.noiseHpHz);
        noiseLowTarget = std::log2 (p.noiseLpHz);
        crushLowTarget = std::log2 (p.crushLowHz);
        crushHighTarget = std::log2 (p.crushHighHz);
        liveTarget = { 4.0 * std::pow (p.fmAmount, 1.4), p.crush * p.crush * crushScale, p.noiseBed ? 0.0 : p.noise * noiseScale,
                       std::exp2 (p.crushBits - 1.0), p.crushRate };
        live.crushSteps = liveTarget.crushSteps;
        live.crushRate = liveTarget.crushRate;
        bedTarget = p.noiseBed && playing ? p.noise * noiseScale : 0.0; // a bed must not hiss while Live is stopped

        if (fresh)
        {
            fresh = false;
            shaper.snap();
            gentle = gentleTarget;
            live = liveTarget;
            toneNow = toneTarget; cornerNow = cornerTarget; crushLowNow = crushLowTarget; crushHighNow = crushHighTarget;
            noiseHighNow = noiseHighTarget; noiseLowNow = noiseLowTarget;
            setFilters();
        }
    }

    bool isReady() const               { return ! fresh; }
    const Shaper& getShaper() const    { return shaper; }
    const LiveTimbre& getLive() const  { return live; }
    bool isBedSounding() const         { return bed > 1.0e-6 || bedTarget > 0.0; }

    double process (const VoiceSum& in, const Params& p, double duckTarget)
    {
        const auto& t = p.timbre;

        shaper.glide (glideCoef);
        live.fmDepth += (liveTarget.fmDepth - live.fmDepth) * glideCoef;
        live.crushGain += (liveTarget.crushGain - live.crushGain) * glideCoef;
        live.noiseGain += (liveTarget.noiseGain - live.noiseGain) * glideCoef;
        bed += (bedTarget - bed) * fadeCoef;

        // Only the filters that move are worked out again
        const bool cornerMoved = glideTo (cornerNow, cornerTarget);

        if (glideTo (toneNow, toneTarget))
            setToneFilter();

        if (glideTo (crushLowNow, crushLowTarget) | glideTo (crushHighNow, crushHighTarget))
            setCrushFilters();

        if (glideTo (noiseHighNow, noiseHighTarget))
            noiseHigh.setHighPass (std::exp2 (noiseHighNow), sr);

        if (glideTo (noiseLowNow, noiseLowTarget))
            noiseLow.setLowPass (std::exp2 (noiseLowNow), sr);

        // Low band dips by Depth, everything else by High Depth. The limit only acts when the position jumps.
        const auto maxMove = 1.0 / (0.0015 * sr);
        const auto before = duck;
        duck += std::clamp (duckTarget - duck, -maxMove, maxMove);

        if (cornerMoved || std::abs (duck - before) > 0.0 || std::abs (duck) > 0.0)
            shelf.setLowShelf (std::exp2 (cornerNow), sr, -(p.duckDepthDb - t.duckHighDb) * duck);

        const auto highGain = 1.0 - (1.0 - std::pow (10.0, -t.duckHighDb / 20.0)) * duck;
        const auto noiseGain = 1.0 - (1.0 - std::pow (10.0, -t.noiseDuckDb / 20.0)) * duck;

        const auto raw = subCut2.process (subCut1.process (bodyDown.process (in.body)));
        auto body = 0.0;

        // Tone: one slope or the other, crossfaded when switched
        gentle += (gentleTarget - gentle) * glideCoef;
        if (std::abs (gentleTarget - gentle) < 1.0e-5) gentle = gentleTarget;

        if (gentle < 1.0) body += (1.0 - gentle) * tone2.process (tone1.process (raw));
        if (gentle > 0.0) body += gentle * toneGentle.process (raw);

        if (! filter.skip (t.filterMode))
            body = filter.process (body, t.filterMode, cutoffOctaves, t.resonance, glideCoef, sr);

        const auto crush = crushHigh2.process (crushHigh1.process (crushLow2.process (crushLow1.process (crushDown.process (in.crush)))));
        const auto hiss = in.noise * live.noiseGain + bed;
        const auto noiseIn = hiss > 1.0e-7 ? noise.next (t.noiseType) * hiss : 0.0;

        const auto shaped = top.process (shelf.process (body) + crush, t.topShelfDb, t.topPunchDb, topOctaves, glideCoef, sr);

        return shaped * highGain + noiseLow.process (noiseHigh.process (noiseIn)) * noiseGain;
    }

private:
    bool glideTo (double& value, double goal)
    {
        if (std::abs (goal - value) < 1.0e-6)
            return false;

        value += (goal - value) * glideCoef;
        return true;
    }

    void setFilters()
    {
        setToneFilter();
        shelf.setLowShelf (std::exp2 (cornerNow), sr, 0.0);
        noiseHigh.setHighPass (std::exp2 (noiseHighNow), sr);
        noiseLow.setLowPass (std::exp2 (noiseLowNow), sr);
        setCrushFilters();
    }

    void setToneFilter()
    {
        tone1.setLowPass (std::exp2 (toneNow), sr);
        tone2.setLowPass (std::exp2 (toneNow), sr);
        toneGentle.setLowPass (std::exp2 (toneNow), sr, 0.5);
    }

    void setCrushFilters()
    {
        for (auto* f : { &crushLow1, &crushLow2 })   f->setHighPass (std::exp2 (crushLowNow), sr);
        for (auto* f : { &crushHigh1, &crushHigh2 }) f->setLowPass (std::exp2 (crushHighNow), sr);
    }

    static constexpr double noiseScale = 0.3, crushScale = 2.8;

    Shaper shaper;
    LiveTimbre live, liveTarget;
    Noise noise;
    Decimator bodyDown, crushDown;
    ResonantFilter filter;
    TopEnd top;
    double topOctaves = 11.0, gentle = 0.0, gentleTarget = 0.0;
    double cutoffOctaves = 13.5;
    Filter subCut1, subCut2, tone1, tone2, toneGentle, shelf, crushLow1, crushLow2, crushHigh1, crushHigh2, noiseHigh, noiseLow;

    double sr = 48000.0, glideCoef = 1.0, fadeCoef = 1.0;
    double toneNow = 0.0, toneTarget = 0.0, cornerNow = 0.0, cornerTarget = 0.0, crushLowNow = 0.0, crushLowTarget = 0.0,
           crushHighNow = 0.0, crushHighTarget = 0.0;
    double noiseHighNow = 0.0, noiseHighTarget = 0.0, noiseLowNow = 0.0, noiseLowTarget = 0.0;
    double duck = 0.0, bed = 0.0, bedTarget = 0.0;
    bool fresh = true;
};

// Mono, last note wins. The other voices only hold short fade-outs of earlier notes.
class BassEngine
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        timbre.prepare (sampleRate);
        depthCoef = 1.0 - std::exp (-1.0 / (0.005 * sr));
        reset();
    }

    void reset()
    {
        timbre.reset();
        mix = freeQuarters = 0.0;
        waveDown.reset();
        waveTail = 0;
        untilUpdate = 0;
        started = false;

        for (auto& v : voices)
            v.kill();

        repeatsLeft = 0;
        gateTimer = releaseTimer = -1.0;
        lastHz = 0.0;
        startStep = -1;
        duckDb = 0.0;
    }

    // Notes use the nearest step, so groove that pushes a note early or late still finds the right one.
    static int nearestStep (const Transport& t)
    {
        const auto n = (long long) std::floor (t.quarters * 4.0 + 0.5);
        return (int) (((n % numSteps) + numSteps) % numSteps);
    }

    void noteOn (const Params& settings, const Lane& lane, const Transport& t, int note, int velocity)
    {
        const auto p = withLfos (settings, songPosition (t), t.bpm);
        const bool useLane = p.laneOn && t.playing;
        const auto step = useLane ? lane[(size_t) nearestStep (t)] : Step {};
        const auto whoop = useLane ? step.whoop * 0.5 : whoopAmount (p, velocity);
        const auto rise = useLane ? step.rise : p.whoopRise;
        const bool slide = step.slide && step.repeat <= 1;
        const bool wasRepeating = gateTimer >= 0.0 || repeatsLeft > 0;

        repeatsLeft = 0;
        gateTimer = releaseTimer = -1.0;
        startStep = useLane ? nearestStep (t) : -1;

        if (slide && current().isHeld() && ! wasRepeating)
        {
            current().tie (p, note, velocity, whoop, rise);
        }
        else
        {
            startVoice (p, note, velocity, whoop, rise, slide ? previousHz() : 0.0);

            if (step.repeat > 1)
            {
                repeatParams = p;
                repeatVelocity = velocity;
                repeatCount = step.repeat;
                repeatsLeft = step.repeat - 1;
                slotSamples = stepSamples (t) / step.repeat;
                repeatTimer = slotSamples;
                gateTimer = gateSamples();
            }
        }

        lastHz = current().getTargetHz();
    }

    void noteOff (const Params& p, const Lane& lane, const Transport& t, int note)
    {
        // Repeats have their own length and always fill their step.
        if (gateTimer >= 0.0 || repeatsLeft > 0 || ! current().isHeld() || current().getNote() != note)
            return;

        // A note ending close to a slide step is held until that step's note can arrive, so notes that
        // sit end to end tie cleanly even when groove leaves a small gap between them.
        if (p.laneOn && t.playing)
        {
            const auto index = nearestStep (t);
            const auto& step = lane[(size_t) index];
            const auto pos = t.quarters * 4.0;
            const auto offset = pos - std::floor (pos + 0.5);

            if (step.slide && step.repeat <= 1 && index != startStep && std::abs (offset) <= tieWindow)
            {
                releaseTimer = (tieWindow - offset) * stepSamples (t);
                return;
            }
        }

        current().release();
    }

    void allNotesOff()
    {
        repeatsLeft = 0;
        gateTimer = releaseTimer = -1.0;
        current().release();
    }

    float next (const Params& settings, const Transport& t)
    {
        runTimers();

        // While the host is stopped the LFOs run on at its tempo, so they can be heard when playing by hand.
        freeQuarters = t.playing ? t.songQuarters : freeQuarters + t.bpm / (60.0 * sr);

        const bool refresh = --untilUpdate < 0;

        if (refresh)
        {
            now = withLfos (settings, freeQuarters, t.bpm);
            depthTarget = now.duckDepthDb;
            untilUpdate = 15;
        }

        if (! started)
            depthNow = depthTarget;

        depthNow += (depthTarget - depthNow) * depthCoef;
        now.duckDepthDb = (float) depthNow;

        const auto& p = now;

        // Switching the timbre section crossfades over 10 ms. While it is fully off it costs nothing.
        const auto mixTarget = p.timbre.on ? 1.0 : 0.0;

        if (! started)
        {
            started = true;
            mix = mixTarget;
        }

        const bool starting = mix <= 0.0 && mixTarget > 0.0;

        if (starting)
            timbre.reset();

        mix += std::clamp (mixTarget - mix, -1.0 / (0.010 * sr), 1.0 / (0.010 * sr));
        const bool useTimbre = mix > 0.0;

        if (useTimbre && (refresh || starting || ! timbre.isReady()))
            timbre.update (p.timbre, t.playing, previousHz() > 0.0 ? previousHz() : 55.0);

        VoiceSum sum;

        for (auto& v : voices)
            v.next (sum, useTimbre, mix < 1.0, timbre.getShaper(), timbre.getLive());

        // The limit is faster than any normal dip. It only acts when the position jumps or ducking is switched.
        const auto maxMove = 24.0 / (0.001 * sr);
        duckDb += std::clamp (duckGainDb (p, t) - duckDb, -maxMove, maxMove);

        // The 4x waves come down to the host rate here, and the filter gets time to ring out after the last one
        if (sum.hasDryWave)
            waveTail = 200;

        if (waveTail > 0 && --waveTail == 0)
            waveDown.reset();

        const auto plain = (float) (waveTail > 0 ? sum.dry + waveDown.process (sum.dryWave) : sum.dry);
        const auto dry = std::abs (duckDb) > 0.0 ? plain * (float) std::pow (10.0, duckDb / 20.0) : plain;

        return useTimbre ? (float) (dry * (1.0 - mix) + timbre.process (sum, p, duckAmount (p, t)) * mix) : dry;
    }

private:
    static constexpr double tieWindow = 0.25; // in steps

    double songPosition (const Transport& t) const { return t.playing ? t.songQuarters : freeQuarters; }

    Voice& current()                             { return voices[(size_t) currentIndex]; }
    double stepSamples (const Transport& t) const { return 15.0 / t.bpm * sr; }
    double gateSamples() const                   { return std::max (0.008 * sr, repeatParams.ratchetGate * slotSamples); }
    double previousHz()                          { return current().isActive() ? current().currentHz() : lastHz; }

    void startVoice (const Params& p, int note, int velocity, double whoop, bool rise, double slideFromHz)
    {
        for (auto& v : voices)
            v.choke();

        currentIndex = (currentIndex + 1) % (int) voices.size();
        current().start (p, note, velocity, whoop, rise, slideFromHz, sr);
        timbre.noteStarted (p.timbre);
    }

    void runTimers()
    {
        if (releaseTimer >= 0.0 && (releaseTimer -= 1.0) < 0.0)
            current().release();

        if (gateTimer >= 0.0 && (gateTimer -= 1.0) < 0.0)
            current().release();

        if (repeatsLeft > 0 && (repeatTimer -= 1.0) < 0.0)
        {
            const auto k = repeatCount - repeatsLeft;
            const auto velocity = std::max (1, (int) std::lround (repeatVelocity * (1.0 - repeatParams.ratchetFade * k / repeatCount)));

            // Only the first repeat whoops
            startVoice (repeatParams, current().getNote(), velocity, 0.0, false, 0.0);
            repeatTimer += slotSamples;
            gateTimer = gateSamples();
            --repeatsLeft;
        }
    }

    std::array<Voice, 16> voices; // enough for long noise tails under fast ratchets
    TimbreSection timbre;
    Decimator waveDown;
    int waveTail = 0;
    Params now;                  // the settings with the LFOs applied, refreshed every 16 samples
    double mix = 0.0, freeQuarters = 0.0, depthNow = 0.0, depthTarget = 0.0, depthCoef = 1.0;
    int untilUpdate = 0;
    bool started = false;
    int currentIndex = 0;
    double sr = 48000.0, lastHz = 0.0, duckDb = 0.0;
    int startStep = -1;
    double releaseTimer = -1.0;

    Params repeatParams;
    int repeatVelocity = 0, repeatCount = 1, repeatsLeft = 0;
    double slotSamples = 0.0, repeatTimer = 0.0, gateTimer = -1.0;
};

} // namespace basslayer
