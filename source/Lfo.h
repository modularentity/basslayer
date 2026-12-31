#pragma once

// Two tempo-synced LFOs. Each one is worked out from the song position alone, never from a running clock,
// so the same bar always moves in the same way.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace basslayer
{

// Saved in Live sets by position: never reorder or add to these lists.
enum class LfoTarget { off = 0, tone, cutoff, resonance, drive, fold, sizzle, noise, duck, whoop };
enum class LfoShape  { sine = 0, triangle, saw, square, random };

// 1/16, 1/8 triplet, 1/8, 3/16, 1/4, 3/8, 1/2, 1 bar, 2 bars, 4 bars
constexpr std::array<double, 10> lfoQuarters { 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0, 4.0, 8.0, 16.0 };

struct LfoParams
{
    LfoTarget target = LfoTarget::off;
    LfoShape  shape  = LfoShape::sine;
    int       rate   = 6;      // index into lfoQuarters
    float     depth  = 0.5f;   // -1 to 1
};

// A repeatable random value from -1 to 1
inline double lfoRandom (std::int64_t index, int seed)
{
    auto h = static_cast<std::uint64_t> (index) * UINT64_C (0x9e3779b97f4a7c15) + static_cast<std::uint64_t> (seed + 1) * UINT64_C (0xbf58476d1ce4e5b9);
    h = (h ^ (h >> 30)) * UINT64_C (0xbf58476d1ce4e5b9);
    h = (h ^ (h >> 27)) * UINT64_C (0x94d049bb133111eb);
    h ^= h >> 31;
    return (double) (h >> 11) / 4503599627370496.0 - 1.0;
}

// -1 to 1. songQuarters counts from the start of the song.
//
// Square and saw jump, and a big filter jump ticks. Their edges are rounded over edgeQuarters (10 ms of song time),
// starting early so that, with the glide on each setting, the move still lands on the beat.
inline double lfoValue (const LfoParams& p, double songQuarters, int seed, double edgeQuarters = 0.0)
{
    const auto period = lfoQuarters[(size_t) std::clamp (p.rate, 0, (int) lfoQuarters.size() - 1)];
    const bool jumps = p.shape == LfoShape::square || p.shape == LfoShape::saw;
    const auto edge = jumps ? std::min (0.25, edgeQuarters / period) : 0.0;
    const auto cycles = songQuarters / period + 0.8 * edge;
    const auto whole = std::floor (cycles);
    const auto x = cycles - whole;
    const auto rounded = [] (double u) { return u * u * u * (10.0 + u * (6.0 * u - 15.0)); };

    switch (p.shape)
    {
        case LfoShape::sine:     return std::sin (x * 6.283185307179586);
        case LfoShape::triangle: return x < 0.25 ? 4.0 * x : (x < 0.75 ? 2.0 - 4.0 * x : 4.0 * x - 4.0);
        case LfoShape::saw:      return x < edge ? (1.0 - 2.0 * edge) * (2.0 * rounded (x / edge) - 1.0) - 2.0 * edge * (1.0 - rounded (x / edge))
                                                 : 1.0 - 2.0 * x; // starts high and falls. Negative depth makes it rise
        case LfoShape::square:
        {
            const auto half = x < 0.5 ? x : x - 0.5;
            const auto v = half < edge ? 2.0 * rounded (half / edge) - 1.0 : 1.0;
            return x < 0.5 ? v : -v;
        }
        case LfoShape::random:
        {
            // Repeats every 4 bars, or every 4 cycles when a cycle is too long for that to vary
            const auto length = (std::int64_t) std::max (4.0, std::round (16.0 / period));
            const auto index = (((std::int64_t) whole % length) + length) % length;
            const auto a = lfoRandom (index, seed), b = lfoRandom ((index + 1) % length, seed);
            return a + (b - a) * x * x * (3.0 - 2.0 * x);
        }
    }

    return 0.0;
}

// Where a setting ends up when an LFO pushes it. amount is LFO value times depth, so -1 to 1.
// Frequencies move by up to 3 octaves, levels by their full range.
inline double modulated (LfoTarget target, double base, double amount)
{
    switch (target)
    {
        case LfoTarget::tone:      return std::clamp (base * std::exp2 (3.0 * amount), 150.0, 12000.0);
        case LfoTarget::cutoff:    return std::clamp (base * std::exp2 (3.0 * amount), 40.0, 12000.0);
        case LfoTarget::resonance:
        case LfoTarget::fold:
        case LfoTarget::sizzle:
        case LfoTarget::noise:     return std::clamp (base + amount, 0.0, 1.0);
        case LfoTarget::drive:
        case LfoTarget::duck:      return std::clamp (base + 18.0 * amount, 0.0, 36.0);
        case LfoTarget::whoop:     return std::clamp (base + 12.0 * amount, 0.0, 24.0);
        case LfoTarget::off:       break;
    }

    return base;
}

} // namespace basslayer
