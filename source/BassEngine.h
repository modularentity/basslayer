#pragma once

// Basslayer sound engine. Plain C++ with no JUCE dependency, so it can be tested on its own.
// Ported from the Whoop Bass Lab v3 web demo: a mono sine with a per-note pitch "whoop".

#include <algorithm>
#include <array>
#include <cmath>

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
};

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

        attackStep = 1.0 / std::max (1.0, p.attackMs * 0.001 * sr);
        sustain = p.sustain;
        decayCoef = coefFor (std::max (0.002, p.decayMs / 3000.0));
        releaseCoef = coefFor (std::max (0.002, p.releaseMs / 3000.0));

        phase = 0.0;
        env = 0.0;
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

    // A new note has taken over: fade quickly, so two sines never beat against each other.
    void choke()
    {
        if (stage != Stage::idle)
        {
            stage = Stage::release;
            releaseCoef = std::min (releaseCoef, coefFor (0.002));
        }
    }

    void kill()                { stage = Stage::idle; }
    bool isActive() const      { return stage != Stage::idle; }
    bool isHeld() const        { return stage == Stage::attack || stage == Stage::decay; }
    int  getNote() const       { return note; }

    float next()
    {
        if (stage == Stage::idle)
            return 0.0f;

        const auto out = std::sin (phase * twoPi) * env * level;

        phase += currentHz() / sr;
        phase -= std::floor (phase);
        age += 1.0;
        level += (targetLevel - level) * levelCoef;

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

        return (float) out;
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

    double coefFor (double tauSeconds) const { return std::exp (-1.0 / (tauSeconds * sr)); }

    static constexpr double twoPi = 6.283185307179586;
    static constexpr double silence = 1.0e-5; // -100 dB

    Stage stage = Stage::idle;
    int note = -1;
    double sr = 48000.0, targetHz = 55.0, phase = 0.0, age = 0.0;
    double depth = 0.0, whoopSamples = 1.0, curve = 1.0;
    double slideOctaves = 0.0, slideSamples = 1.0;
    double targetLevel = 1.0, levelCoef = 1.0;
    double env = 0.0, level = 1.0, sustain = 0.0;
    double attackStep = 1.0, decayCoef = 0.0, releaseCoef = 0.0;
};

// How far the bass is dipped for a kick on every beat, in dB (0 or negative).
// It depends only on the song position, so every pass of a loop is identical.
inline double duckGainDb (const Params& p, const Transport& t)
{
    if (! p.duckOn || ! t.playing)
        return 0.0;

    constexpr double leadMs = 4.0, curve = 1.2; // the dip lands just before the kick

    const auto beatMs = 60000.0 / t.bpm;
    const auto sinceMs = (t.quarters - std::floor (t.quarters)) * beatMs;
    const auto u = std::clamp ((sinceMs - p.duckHoldMs) / p.duckRecoveryMs, 0.0, 1.0);
    const auto recovering = 1.0 - std::pow (u, curve);
    const auto approaching = 1.0 - (beatMs - sinceMs) / leadMs;

    return -p.duckDepthDb * std::max (recovering, approaching);
}

// Mono, last note wins. The other voices only hold short fade-outs of earlier notes.
class BassEngine
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        reset();
    }

    void reset()
    {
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

    void noteOn (const Params& p, const Lane& lane, const Transport& t, int note, int velocity)
    {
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

    float next (const Params& p, const Transport& t)
    {
        runTimers();

        float sum = 0.0f;

        for (auto& v : voices)
            sum += v.next();

        // The limit is faster than any normal dip. It only acts when the position jumps or ducking is switched.
        const auto maxMove = 24.0 / (0.001 * sr);
        duckDb += std::clamp (duckGainDb (p, t) - duckDb, -maxMove, maxMove);

        return std::abs (duckDb) > 0.0 ? sum * (float) std::pow (10.0, duckDb / 20.0) : sum;
    }

private:
    static constexpr double tieWindow = 0.25; // in steps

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

    std::array<Voice, 8> voices;
    int currentIndex = 0;
    double sr = 48000.0, lastHz = 0.0, duckDb = 0.0;
    int startStep = -1;
    double releaseTimer = -1.0;

    Params repeatParams;
    int repeatVelocity = 0, repeatCount = 1, repeatsLeft = 0;
    double slotSamples = 0.0, repeatTimer = 0.0, gateTimer = -1.0;
};

} // namespace basslayer
