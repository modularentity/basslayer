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
    void start (const Params& p, int midiNote, int velocity, double sampleRate)
    {
        note = midiNote;
        sr = sampleRate;
        targetHz = noteToHz (midiNote, p.tuneCents);
        depth = p.whoopDepth * whoopAmount (p, velocity) * (p.whoopRise ? -1.0 : 1.0);
        whoopSamples = std::max (1.0, p.whoopTimeMs * 0.001 * sr);
        curve = p.whoopCurve;
        level = std::pow (10.0, -p.velToLevelDb * (1.0 - velocity / 127.0) / 20.0);

        attackStep = 1.0 / std::max (1.0, p.attackMs * 0.001 * sr);
        sustain = p.sustain;
        decayCoef = coefFor (std::max (0.002, p.decayMs / 3000.0));
        releaseCoef = coefFor (std::max (0.002, p.releaseMs / 3000.0));

        phase = 0.0;
        age = 0.0;
        env = 0.0;
        stage = Stage::attack;
    }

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

        auto hz = targetHz;

        if (std::abs (depth) > 0.0 && age < whoopSamples)
            hz *= std::exp2 (depth * std::pow (1.0 - age / whoopSamples, curve) / 12.0);

        phase += hz / sr;
        phase -= std::floor (phase);
        age += 1.0;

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

    double coefFor (double tauSeconds) const { return std::exp (-1.0 / (tauSeconds * sr)); }

    static constexpr double twoPi = 6.283185307179586;
    static constexpr double silence = 1.0e-5; // -100 dB

    Stage stage = Stage::idle;
    int note = -1;
    double sr = 48000.0, targetHz = 55.0, phase = 0.0, age = 0.0;
    double depth = 0.0, whoopSamples = 1.0, curve = 1.0;
    double env = 0.0, level = 1.0, sustain = 0.0;
    double attackStep = 1.0, decayCoef = 0.0, releaseCoef = 0.0;
};

// Mono, last note wins. The other slots only hold short fade-outs of earlier notes.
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
    }

    void noteOn (const Params& p, int note, int velocity)
    {
        for (auto& v : voices)
            v.choke();

        current = (current + 1) % (int) voices.size();
        voices[(size_t) current].start (p, note, velocity, sr);
    }

    void noteOff (int note)
    {
        auto& v = voices[(size_t) current];

        if (v.isHeld() && v.getNote() == note)
            v.release();
    }

    void allNotesOff()
    {
        voices[(size_t) current].release();
    }

    float next()
    {
        float sum = 0.0f;

        for (auto& v : voices)
            sum += v.next();

        return sum;
    }

private:
    std::array<Voice, 8> voices;
    int current = 0;
    double sr = 48000.0;
};

} // namespace basslayer
