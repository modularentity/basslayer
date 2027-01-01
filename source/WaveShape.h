#pragma once

#include <vector>
#include "BassEngine.h"

namespace basslayer
{

// Two cycles of the sound as a held note strikes, for the display. It plays the real engine, so what you see
// is what the settings do. Movement is left out: whoop, slides, LFOs, duck, punch and noise.
inline std::vector<float> renderWaveShape (Params p, int note)
{
    constexpr double sampleRate = 48000.0;

    p.tuneCents = 0.0f;
    p.whoopMode = WhoopMode::off;
    p.laneOn = p.duckOn = false;
    p.attackMs = 0.5f;
    p.sustain = 1.0f;
    p.velToLevelDb = 0.0f;
    p.timbre.noise = 0.0f;
    p.timbre.topPunchDb = 0.0f;
    p.timbre.fmSustain = 1.0f;
    p.lfos = {};

    BassEngine engine;
    engine.prepare (sampleRate);
    engine.noteOn (p, Lane {}, Transport {}, note, 127);

    const auto cycle = sampleRate / noteToHz (note, 0.0f);
    const auto settle = (int) std::lround (cycle * std::ceil (0.1 * sampleRate / cycle)); // whole cycles, about 0.1 s
    const auto length = (int) std::lround (cycle * 2.0);
    std::vector<float> wave;
    wave.reserve ((size_t) length);

    for (int i = 0; i < settle + length; ++i)
    {
        const auto y = engine.next (p, Transport {});

        if (i >= settle)
            wave.push_back (y);
    }

    return wave;
}

} // namespace basslayer
