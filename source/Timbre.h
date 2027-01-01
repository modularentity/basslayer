#pragma once

// Building blocks for the timbre section. The curves and scalings come from the Whoop Bass Lab v3 demo.
// Everything that adds harmonics runs at 4x the host rate, then goes through the Decimator.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace basslayer
{

constexpr int oversampling = 4;
constexpr double pi = 3.141592653589793;

// sin (2 pi cycles), several times faster than std::sin and accurate to about -140 dB
inline double fastSin (double cycles)
{
    auto x = cycles - std::floor (cycles + 0.5);                        // -0.5 to 0.5
    x = x > 0.25 ? 0.5 - x : (x < -0.25 ? -0.5 - x : x);                // fold to a quarter cycle
    const auto a = x * 2.0 * pi, b = a * a;
    return a * (1.0 + b * (-1.0 / 6.0 + b * (1.0 / 120.0 + b * (-1.0 / 5040.0 + b * (1.0 / 362880.0 - b / 39916800.0)))));
}

enum class NoiseType { white = 0, pink = 1, blue = 2, crackle = 3, digital = 4 };

enum class FilterMode { off = 0, lowPass = 1, bandPass = 2, notch = 3 };

struct TimbreParams
{
    bool  on           = false;
    float driveDb      = 12.0f;
    float asymmetry    = 0.2f;     // amounts are 0 to 1
    float fold         = 0.0f;
    float follow       = 0.6f;     // how far the drive falls with the envelope
    float clean        = 0.35f;
    float toneHz       = 1800.0f;
    bool  gentleTone   = false;    // 12 dB per octave with no overshoot, instead of 24
    std::array<float, 4> harmonics { 0.0f, 0.0f, 0.0f, 0.0f }; // 2nd to 5th

    float fmAmount     = 0.0f;
    int   fmRatio      = 2;
    float fmDecayMs    = 90.0f;
    float fmSustain    = 0.25f;

    float crush        = 0.0f;
    float crushBits    = 3.0f;
    int   crushRate    = 16;       // steps per cycle of the note, so the grit stays in key
    float crushLowHz   = 400.0f;
    float crushHighHz  = 6000.0f;

    float bright       = 0.0f;
    float brightHz     = 2500.0f;

    float noise        = 0.0f;
    NoiseType noiseType = NoiseType::white;
    bool  noiseBed     = false;    // false: a burst on each note
    float noiseDecayMs = 60.0f;
    float noiseHpHz    = 2500.0f;
    float noiseLpHz    = 12000.0f;

    FilterMode filterMode = FilterMode::off;
    float cutoffHz     = 12000.0f;
    float resonance    = 0.0f;
    bool  keyTrack     = false;    // cutoff follows the note, at trackHarmonic times its pitch
    float trackHarmonic = 6.0f;
    float cutoffShift  = 0.0f;     // -1 to 1, set by the LFOs

    float noiseDuckDb  = 12.0f;
    float duckHighDb   = 4.0f;
    float duckCornerHz = 160.0f;
};

// Second-order filter that stays stable while its settings move (trapezoidal state variable filter).
class Filter
{
public:
    void reset() { ic1 = ic2 = 0.0; }

    void setLowPass (double hz, double sr, double q = 0.70710678118654752) { k = 1.0 / q; setCoefs (hz, sr, 1.0); m0 = 0.0; m1 = 0.0; m2 = 1.0; }
    void setHighPass (double hz, double sr) { setCoefs (hz, sr, 1.0); m0 = 1.0; m1 = -k; m2 = -1.0; }

    void setHighShelf (double hz, double sr, double gainDb)
    {
        const auto a = std::pow (10.0, gainDb / 40.0);
        k = 1.4142135623730951;
        setCoefs (hz, sr, std::sqrt (a));
        m0 = a * a; m1 = k * (1.0 - a) * a; m2 = 1.0 - a * a;
    }

    void setLowShelf (double hz, double sr, double gainDb)
    {
        const auto a = std::pow (10.0, gainDb / 40.0);
        setCoefs (hz, sr, 1.0 / std::sqrt (a));
        m0 = 1.0; m1 = k * (a - 1.0); m2 = a * a - 1.0;
    }

    double process (double x)
    {
        const auto v3 = x - ic2;
        const auto v1 = a1 * ic1 + a2 * v3;
        const auto v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return m0 * x + m1 * v1 + m2 * v2;
    }

private:
    void setCoefs (double hz, double sr, double scale)
    {
        const auto g = std::tan (pi * std::min (hz, 0.45 * sr) / sr) * scale;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    double k = 1.4142135623730951; // Butterworth
    double ic1 = 0.0, ic2 = 0.0, a1 = 1.0, a2 = 0.0, a3 = 0.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;
};

// Brings the 4x signal back to the host rate. 8th-order elliptic: flat to 0.42 of the host rate, 80 dB down
// from 0.585, so nothing folds back below 0.415. It delays the bass by under 2 samples, so none is reported.
class Decimator
{
public:
    void reset() { state = {}; }

    // One host-rate sample in, four out: the same filter, used to fill in between samples
    std::array<double, oversampling> expand (double x)
    {
        std::array<double, oversampling> out {};

        for (size_t i = 0; i < out.size(); ++i)
            out[i] = step (i == 0 ? x * oversampling : 0.0);

        return out;
    }

    double process (const std::array<double, oversampling>& in)
    {
        double y = 0.0;

        for (auto x : in)
            y = step (x);

        return y;
    }

private:
    double step (double y)
    {
        for (size_t s = 0; s < sections.size(); ++s)
        {
            const auto& c = sections[s];
            auto& z = state[s];
            const auto out = c[0] * y + z[0];
            z[0] = c[1] * y - c[3] * out + z[1];
            z[1] = c[2] * y - c[4] * out;
            y = out;
        }

        return y;
    }

    static constexpr std::array<std::array<double, 5>, 4> sections { {
        { 0.0006619592268399111, 0.000866063007769484, 0.0006619592268399111, -1.46769471634756, 0.5564396057989268 },
        { 1.0, -0.4320479106216048, 1.0, -1.464213348645141, 0.6701565779522528 },
        { 1.0, -1.020669999157964, 1.0, -1.471208401220845, 0.8150573459591519 },
        { 1.0, -1.193995961120898, 1.0, -1.507568372218792, 0.9413597710136297 } } };

    std::array<std::array<double, 2>, 4> state {};
};

// The feature-line filter. Low-pass is 24 dB per octave, band-pass and notch are 12.
//
// Resonance is held in check in two ways, because a strong peak near the fundamental sounds woofy:
// its maximum falls when the cutoff goes below 200 Hz, and the low-pass gives back half of the peak's gain.
class ResonantFilter
{
public:
    void reset()
    {
        ic1 = ic2 = 0.0;
        second.reset();
        fresh = true;
    }

    // True when the filter is off and has finished fading out, so it can be skipped
    bool skip (FilterMode mode)
    {
        if (mode != FilterMode::off || (dry < 1.0 && ! fresh))
            return false;

        fresh = false;
        resting = true;
        dry = 1.0;
        low = band = notch = 0.0;
        return true;
    }

    // Targets: the cutoff in octaves (log2 of Hz) and resonance from 0 to 1. Everything glides, the mode included.
    double process (double x, FilterMode mode, double octaves, double resonance, double coef, double sr)
    {
        const auto isLow = mode == FilterMode::lowPass;
        const auto target = [mode] (FilterMode m) { return mode == m ? 1.0 : 0.0; };

        if (fresh)
        {
            octavesNow = octaves;
            resonanceNow = resonance;
            dry = target (FilterMode::off);
            low = target (FilterMode::lowPass);
            band = target (FilterMode::bandPass);
            notch = target (FilterMode::notch);
            fresh = false;
            dirty = true;
        }
        else if (resting) // switched on while playing: start clean at the right cutoff and fade in
        {
            octavesNow = octaves;
            resonanceNow = resonance;
            ic1 = ic2 = 0.0;
            second.reset();
            dirty = true;
        }

        resting = false;

        if (mode != FilterMode::off && (std::abs (octaves - octavesNow) > 1.0e-6 || std::abs (resonance - resonanceNow) > 1.0e-6))
        {
            octavesNow += (octaves - octavesNow) * coef;
            resonanceNow += (resonance - resonanceNow) * coef;
            dirty = true;
        }

        if (isLow != wasLow && mode != FilterMode::off)
        {
            wasLow = isLow;
            dirty = true;
        }

        if (dirty)
            update (sr);

        const auto step = [coef] (double& v, double goal) { v += (goal - v) * coef; if (std::abs (goal - v) < 1.0e-5) v = goal; };
        step (dry, target (FilterMode::off));
        step (low, target (FilterMode::lowPass));
        step (band, target (FilterMode::bandPass));
        step (notch, target (FilterMode::notch));

        const auto v3 = x - ic2;
        const auto v1 = a1 * ic1 + a2 * v3;
        const auto v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;

        return dry * x + low * lowGain * second.process (v2) + band * bandGain * k * v1 + notch * (x - k * v1);
    }

private:
    void update (double sr)
    {
        const auto hz = std::exp2 (octavesNow);
        const auto place = std::clamp (std::log2 (hz / 80.0) / std::log2 (200.0 / 80.0), 0.0, 1.0);
        const auto most = 2.0 * std::pow (6.0, place);                 // highest Q: 2 at 80 Hz, 12 from 200 Hz up
        const auto least = wasLow ? 1.3065630 : 0.70710678;            // no resonance: a flat Butterworth
        const auto q = least * std::pow (most / least, resonanceNow);

        k = 1.0 / q;
        const auto g = std::tan (pi * std::min (hz, 0.45 * sr) / sr);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        second.setLowPass (hz, sr, 0.54119610);
        lowGain = std::sqrt (1.3065630 / q);
        bandGain = std::pow (q / 0.70710678, 0.35);                    // a narrow band passes less, so lift it a little
        dirty = false;
    }

    Filter second;
    double ic1 = 0.0, ic2 = 0.0, a1 = 1.0, a2 = 0.0, a3 = 0.0, k = 1.4142;
    double octavesNow = 13.0, resonanceNow = 0.0, lowGain = 1.0, bandGain = 1.0;
    double dry = 1.0, low = 0.0, band = 0.0, notch = 0.0;
    bool wasLow = true, dirty = true, fresh = true, resting = false;
};

// Adds highs at the end of the chain. A high shelf alone has nothing to lift in a low, filtered bass, so this first
// makes new harmonics by clipping the sound very hard, keeps only their top end, then lifts everything up there.
//
// The clipping works on the sound divided by its own level and is scaled back afterwards, so quiet notes get
// the same brightness as loud ones. It leans slightly to one side, which gives even as well as odd harmonics.
class Brightener
{
public:
    void reset()
    {
        for (auto* f : { &cut1, &cut2, &shelf }) f->reset();
        up.reset();
        down.reset();
        level = amountNow = 0.0;
        octavesNow = -1.0;
    }

    // Returns only what is added to the sound. octaves is log2 of the start frequency.
    double process (double x, double amount, double octaves, double noteHz, double coef, double sr)
    {
        if (amount <= 0.0 && amountNow < 1.0e-5)
        {
            if (amountNow > 0.0 || level > 0.0)
                reset();

            return 0.0;
        }

        const auto before = amountNow;
        amountNow += (amount - amountNow) * coef;

        if (octavesNow < 0.0)
            octavesNow = octaves;

        const auto moved = std::abs (octaves - octavesNow) > 1.0e-6;
        octavesNow += (octaves - octavesNow) * coef;

        if (moved || std::abs (amountNow - before) > 1.0e-7)
        {
            const auto hz = std::exp2 (octavesNow);
            cut1.setHighPass (hz, sr);
            cut2.setHighPass (hz, sr);
            shelf.setHighShelf (hz, sr, 12.0 * amountNow);
        }

        // The level of the last cycle or so
        level = std::max (std::abs (x), level * std::exp (-1.0 / (0.03 * sr)));

        // Steeper edges for low notes, so every note reaches about the same height
        const auto hardness = std::clamp (200.0 * 55.0 / std::max (20.0, noteHz), 20.0, 400.0);
        auto fine = up.expand (x);

        for (auto& v : fine)
            v = std::tanh (hardness * (v / (level + 0.003) + 0.2)) * level;

        const auto added = cut2.process (cut1.process (down.process (fine))) * 0.6 * amountNow * amountNow;
        const auto extra = shelf.process (x + added) - x;

        // The new highs are short spikes. Round off any that would stand far above the bass itself.
        const auto ceiling = 1.2 * level + 1.0e-9, knee = 0.5 * ceiling;
        const auto size = std::abs (extra);

        if (size <= knee)
            return extra;

        return std::copysign (knee + (ceiling - knee) * std::tanh ((size - knee) / (ceiling - knee)), extra);
    }

private:
    Filter cut1, cut2, shelf;
    Decimator up, down;
    double level = 0.0, amountNow = 0.0, octavesNow = -1.0;
};

// Drive, asymmetry, fold and the harmonic mixer as one curve. The values glide, so automation is smooth.
class Shaper
{
public:
    void setTarget (const TimbreParams& p)
    {
        const auto drive = std::pow (10.0, p.driveDb / 20.0), bias = p.asymmetry * 0.9;
        const auto offset = std::tanh (bias);
        const auto peak = std::max ({ std::abs (std::tanh (drive + bias) - offset),
                                      std::abs (std::tanh (-drive + bias) - offset), 1.0e-6 });
        double sum = 0.0;

        for (size_t i = 0; i < 4; ++i)
        {
            target[i] = 0.6 * p.harmonics[i];
            sum += p.harmonics[i];
        }

        target[4] = drive;
        target[5] = bias;
        target[6] = offset;
        target[7] = 1.0 / peak;
        target[8] = (1.0 + 5.0 * p.fold) / 4.0;
        target[9] = std::min (1.0, p.fold * 2.0);
        target[10] = 1.0 / (1.0 + 0.3 * sum);
        target[11] = p.clean;
        target[12] = p.follow;
    }

    void snap()               { now = target; }
    void glide (double coef)  { for (size_t i = 0; i < now.size(); ++i) now[i] += (target[i] - now[i]) * coef; }

    // x is the raw sine, env the note's envelope. The result still needs multiplying by the envelope.
    double process (double sine, double env) const
    {
        const auto x = sine * (1.0 - now[12] + now[12] * env);
        const auto y = (std::tanh (now[4] * x + now[5]) - now[6]) * now[7];
        auto v = now[9] > 1.0e-6 ? (1.0 - now[9]) * y + now[9] * fastSin (y * now[8]) : y;

        // Chebyshev polynomials turn a sine into its pure 2nd to 5th harmonics
        const auto x2 = x * x;
        v += now[0] * (2.0 * x2)
           + now[1] * (4.0 * x2 - 3.0) * x
           + now[2] * (8.0 * x2 - 8.0) * x2
           + now[3] * ((16.0 * x2 - 20.0) * x2 + 5.0) * x;

        return v * now[10] + now[11] * sine;
    }

    // What the bitcrusher works on: the sine and the harmonic mixer, without the drive. A heavily driven wave is
    // nearly square already, and crushing a square changes nothing.
    double crushSource (double x) const
    {
        const auto x2 = x * x;
        return (x + now[0] * (2.0 * x2 - 1.0) + now[1] * (4.0 * x2 - 3.0) * x + now[2] * ((8.0 * x2 - 8.0) * x2 + 1.0)
                  + now[3] * ((16.0 * x2 - 20.0) * x2 + 5.0) * x) * now[10];
    }

private:
    std::array<double, 13> now {}, target {};
};

// Repeatable noise: it restarts from the same seed, so two bounces of a set match.
class Noise
{
public:
    void reset (double sampleRate)
    {
        seed = 0x9e3779b9u;
        pink = {};
        last = held = echo = 0.0;
        ratio = 48000.0 / sampleRate;
        counter = 1.0;
    }

    double next (NoiseType type)
    {
        const auto w = random();

        switch (type)
        {
            case NoiseType::white:
                return 0.606 * w;

            case NoiseType::pink:
            {
                auto& b = pink;
                b[0] = 0.99886 * b[0] + w * 0.0555179;
                b[1] = 0.99332 * b[1] + w * 0.0750759;
                b[2] = 0.96900 * b[2] + w * 0.1538520;
                b[3] = 0.86650 * b[3] + w * 0.3104856;
                b[4] = 0.55000 * b[4] + w * 0.5329522;
                b[5] = -0.7616 * b[5] - w * 0.0168980;
                const auto out = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362;
                b[6] = w * 0.115926;
                return 0.11 * pinkScale * out;
            }

            case NoiseType::blue:
            {
                const auto out = (w - last) * 0.5;
                last = w;
                return blueScale * out;
            }

            case NoiseType::crackle:
            {
                const auto out = echo;
                echo = 0.0;

                if (0.5 * (random() + 1.0) < 0.006 * ratio)
                {
                    echo = -0.5 * w;
                    return w;
                }

                return out;
            }

            case NoiseType::digital:
                if ((counter -= ratio) <= 0.0)
                {
                    counter += 5.0; // a new value about 9,600 times a second
                    held = w;
                }
                return 0.606 * held;
        }

        return 0.0;
    }

    // Set so every type has about the same loudness as in the demo
    static constexpr double pinkScale = 1.311, blueScale = 0.857;

private:
    double random() // -1 to 1
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed / 2147483648.0 - 1.0;
    }

    std::uint32_t seed = 1;
    std::array<double, 7> pink {};
    double last = 0.0, held = 0.0, echo = 0.0, ratio = 1.0, counter = 1.0;
};

} // namespace basslayer
