#include "BassEngine.h"
#include <cstdio>
#include <string>
#include <vector>

using namespace basslayer;

static int failures = 0;

static void check (bool ok, const std::string& name, double got, double want)
{
    std::printf ("%s  %-46s got %.4f, want %.4f\n", ok ? "PASS" : "FAIL", name.c_str(), got, want);
    failures += ok ? 0 : 1;
}

static void near (const std::string& name, double got, double want, double tol) { check (std::abs (got - want) <= tol, name, got, want); }

struct Ev { double t; int note, vel; }; // velocity 0 is note off

static std::vector<float> render (const Params& p, const std::vector<Ev>& evs, double secs, double sr)
{
    BassEngine e;
    e.prepare (sr);
    std::vector<float> out ((size_t) (secs * sr));
    size_t k = 0;
    const Lane lane {};
    const Transport stopped;

    for (size_t i = 0; i < out.size(); ++i)
    {
        while (k < evs.size() && (double) i >= evs[k].t * sr)
        {
            if (evs[k].vel > 0) e.noteOn (p, lane, stopped, evs[k].note, evs[k].vel); else e.noteOff (p, lane, stopped, evs[k].note);
            ++k;
        }
        out[i] = e.next (p, stopped);
    }
    return out;
}

// Times of upward zero crossings, interpolated between samples
static std::vector<double> crossings (const std::vector<float>& x, double sr)
{
    std::vector<double> z;
    for (size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] < 0 && x[i] >= 0)
            z.push_back ((i - 1 + x[i - 1] / (x[i - 1] - x[i])) / sr);
    return z;
}

static double peak (const std::vector<float>& x, size_t a, size_t b)
{
    double m = 0;
    for (size_t i = a; i < std::min (b, x.size()); ++i) m = std::max (m, (double) std::abs (x[i]));
    return m;
}

// Gain of the filter for a steady sine, in dB
static double filterDb (FilterMode mode, double cutoff, double resonance, double hz, double sr)
{
    ResonantFilter f;
    double top = 0;
    const auto n = (size_t) (0.6 * sr);
    for (size_t i = 0; i < n; ++i)
    {
        const auto y = f.process (std::sin (6.283185307179586 * hz * (double) i / sr), mode, std::log2 (cutoff), resonance, 0.01, sr);
        if (i > n / 2) top = std::max (top, std::abs (y));
    }
    return 20 * std::log10 (top + 1e-12);
}

static void filterTests (double sr)
{
    std::printf ("-- filter, %.0f Hz\n", sr);
    const auto low = FilterMode::lowPass, band = FilterMode::bandPass, notch = FilterMode::notch;

    near ("low-pass, well below the cutoff, dB", filterDb (low, 1000, 0, 50, sr), 0.0, 0.05);
    near ("low-pass at the cutoff, dB", filterDb (low, 1000, 0, 1000, sr), -3.0, 0.1);
    near ("low-pass an octave above, dB", filterDb (low, 1000, 0, 2000, sr), -24.1, 1.5);
    near ("full resonance peak, dB", filterDb (low, 440, 1, 440, sr), 6.6, 0.3);
    check (filterDb (low, 80, 1, 80, sr) < 0, "no boost when the cutoff sits on a low note, dB", filterDb (low, 80, 1, 80, sr), -1);
    double worst = -99;
    for (double c = 40; c < 12000; c *= 1.1) worst = std::max (worst, filterDb (low, c, 1, c, sr));
    check (worst < 7, "the peak is capped at every cutoff, dB", worst, 6.6);

    near ("band-pass at the cutoff, dB", filterDb (band, 1000, 0, 1000, sr), 0.0, 0.1);
    check (filterDb (band, 1000, 0, 60, sr) < -20, "band-pass removes the low end, dB", filterDb (band, 1000, 0, 60, sr), -25);
    check (filterDb (notch, 1000, 0.5, 1000, sr) < -50, "notch removes the cutoff, dB", filterDb (notch, 1000, 0.5, 1000, sr), -90);
    near ("notch leaves the low end, dB", filterDb (notch, 1000, 0, 60, sr), 0.0, 0.1);
}

static void lfoTests()
{
    std::printf ("-- LFOs\n");
    auto value = [] (LfoShape shape, double q, int rate = 4, int seed = 0) { return lfoValue ({ LfoTarget::tone, shape, rate, 1.0f }, q, seed); };

    near ("sine at a quarter cycle", value (LfoShape::sine, 0.25), 1, 1e-9);
    near ("triangle at a quarter cycle", value (LfoShape::triangle, 0.25), 1, 1e-9);
    near ("triangle at three quarters", value (LfoShape::triangle, 0.75), -1, 1e-9);
    near ("saw starts high", value (LfoShape::saw, 5.0), 1, 1e-9);
    near ("square, second half", value (LfoShape::square, 0.6), -1, 1e-9);
    near ("one bar rate, halfway up", value (LfoShape::saw, 2.0, 7), 0, 1e-9);
    near ("before the song start", value (LfoShape::saw, -0.25), -0.5, 1e-9);

    double most = 0, jump = 0, spread = 0;
    for (int rate = 0; rate < 10; ++rate)
        for (double q = 0.001; q < 64; q += 0.001)
        {
            const auto v = value (LfoShape::random, q, rate);
            most = std::max (most, std::abs (v));
            jump = std::max (jump, std::abs (v - value (LfoShape::random, q - 0.001, rate)));
            spread = std::max (spread, std::abs (v - value (LfoShape::random, q, rate, 1)));
        }
    check (most <= 1 && most > 0.8, "random stays in range", most, 1);
    check (jump < 0.02, "random is smooth", jump, 0.012);
    check (spread > 0.5, "the two LFOs get different random movement", spread, 1);
    near ("random repeats after 4 bars", value (LfoShape::random, 3.3, 2), value (LfoShape::random, 19.3, 2), 1e-9);

    Params p;
    p.timbre.toneHz = 1000;
    p.lfos[0] = { LfoTarget::tone, LfoShape::sine, 4, 0.5f };
    near ("tone, half depth, at the top, Hz", withLfos (p, 0.25, 136).timbre.toneHz, 1000 * std::exp2 (1.5), 0.1);
    near ("tone, half depth, at the bottom, Hz", withLfos (p, 0.75, 136).timbre.toneHz, 1000 / std::exp2 (1.5), 0.1);
    p.lfos[1] = { LfoTarget::whoop, LfoShape::square, 4, -1.0f };
    near ("negative depth flips the movement, st", withLfos (p, 0.1, 136).whoopDepth, 0, 1e-6);
    near ("both LFOs work together, st", withLfos (p, 0.6, 136).whoopDepth, 24, 1e-6);
}

// Plays notes placed in steps (0 = bar start) at 136 BPM with the transport running
static std::vector<float> playSteps (const Params& p, const Lane& lane, const std::vector<Ev>& evs, double steps, double sr, double startStep = 0.0)
{
    BassEngine e;
    e.prepare (sr);
    const double perStep = 15.0 / 136.0 * sr;
    std::vector<float> out ((size_t) (steps * perStep));
    size_t k = 0;

    for (size_t i = 0; i < out.size(); ++i)
    {
        const Transport t { true, (startStep + (double) i / perStep) / 4.0, 136.0, (startStep + (double) i / perStep) / 4.0 };
        while (k < evs.size() && (double) i >= evs[k].t * perStep)
        {
            if (evs[k].vel > 0) e.noteOn (p, lane, t, evs[k].note, evs[k].vel); else e.noteOff (p, lane, t, evs[k].note);
            ++k;
        }
        out[i] = e.next (p, t);
    }
    return out;
}

static double hzBetween (const std::vector<float>& x, double a, double b, double sr)
{
    std::vector<double> z;
    for (auto t : crossings (x, sr)) if (t >= a && t <= b) z.push_back (t);
    return z.size() < 2 ? 0.0 : (double) (z.size() - 1) / (z.back() - z.front());
}

static double biggestStep (const std::vector<float>& x)
{
    double jump = 0;
    for (size_t i = 1; i < x.size(); ++i) jump = std::max (jump, (double) std::abs (x[i] - x[i - 1]));
    return jump;
}

static void laneTests (double sr)
{
    std::printf ("-- lane and duck, %.0f Hz\n", sr);
    const double st = 15.0 / 136.0; // seconds per step
    Params p;
    p.laneOn = true;
    p.sustain = 1.0f;
    p.velToLevelDb = 9.0f;
    auto at = [sr, st] (double s) { return (size_t) (s * st * sr); };

    // Nearest step, including early and late notes and the end of the bar
    near ("step for a note on step 6", BassEngine::nearestStep ({ true, 6 / 4.0, 136 }), 6, 0);
    near ("step for a note 0.3 late", BassEngine::nearestStep ({ true, 6.3 / 4.0, 136 }), 6, 0);
    near ("step for a note 0.3 early", BassEngine::nearestStep ({ true, 5.7 / 4.0, 136 }), 6, 0);
    near ("step just before the bar line", BassEngine::nearestStep ({ true, 15.8 / 4.0, 136 }), 0, 0);
    near ("step before the song start", BassEngine::nearestStep ({ true, -1.0 / 4.0, 136 }), 15, 0);

    // Whoop comes from the lane, not from velocity
    Lane lane {};
    lane[4].whoop = 2;
    lane[8].whoop = 1;
    lane[12].whoop = 2;
    lane[12].rise = true;
    auto firstHz = [&] (int step) { auto x = playSteps (p, lane, { { 0, 69, 127 } }, 2, sr, step); return hzBetween (x, 0.0, 0.012, sr); };
    near ("no whoop on a blank step, Hz", firstHz (0), 440.0, 0.5);
    check (firstHz (4) > 760, "full whoop starts about an octave up, Hz", firstHz (4), 880);
    check (firstHz (8) > 580 && firstHz (8) < 623, "half whoop starts about half an octave up, Hz", firstHz (8), 622);
    check (firstHz (12) < 250, "rise starts about an octave down, Hz", firstHz (12), 220);

    // Slide between notes that sit end to end: no restart, right pitch at both ends
    lane = {};
    lane[1].slide = true;
    p.slideMs = 70.0f;
    auto x = playSteps (p, lane, { { 0, 69, 127 }, { 1, 69, 0 }, { 1, 81, 127 }, { 3, 81, 0 } }, 6, sr);
    near ("pitch before the slide, Hz", hzBetween (x, 0.02, st, sr), 440.0, 0.5);
    near ("pitch after the slide, Hz", hzBetween (x, st + 0.075, 2.9 * st, sr), 880.0, 1.0);
    const auto mid = hzBetween (x, st + 0.030, st + 0.040, sr);
    check (mid > 600 && mid < 645, "halfway through the slide, Hz", mid, 622);
    double low = 1;
    for (size_t i = at (0.9); i < at (1.5); i += (size_t) (0.003 * sr)) low = std::min (low, peak (x, i, i + (size_t) (0.003 * sr)));
    check (low > 0.95, "level never dips through a tie", low, 1.0);

    // The same with a gap of 0.2 steps, as groove would leave
    x = playSteps (p, lane, { { 0, 69, 127 }, { 1, 69, 0 }, { 1.2, 81, 127 }, { 3, 81, 0 } }, 6, sr);
    low = 1;
    for (size_t i = at (0.9); i < at (1.6); i += (size_t) (0.003 * sr)) low = std::min (low, peak (x, i, i + (size_t) (0.003 * sr)));
    check (low > 0.95, "tie survives a grooved gap", low, 1.0);

    // If no note arrives, the held note still ends
    x = playSteps (p, lane, { { 0, 69, 127 }, { 1, 69, 0 } }, 8, sr);
    near ("held note ends when nothing follows", peak (x, at (6), x.size()), 0.0, 1e-4);

    // A clear gap restarts the note but still glides in pitch
    x = playSteps (p, lane, { { 0, 69, 127 }, { 0.4, 69, 0 }, { 1, 81, 127 } }, 4, sr);
    const auto early = hzBetween (x, st + 0.002, st + 0.012, sr);
    check (early < 540, "slide after a gap starts at the old pitch, Hz", early, 480);

    // Ratchets: x3 gives three evenly spaced hits, each quieter, inside one step
    lane = {};
    lane[0].repeat = 3;
    lane[0].whoop = 2;
    p.releaseMs = 5.0f;
    p.ratchetGate = 0.5f;
    x = playSteps (p, lane, { { 0, 69, 127 }, { 1, 69, 0 } }, 4, sr);
    double previous = 2;
    for (int k = 0; k < 3; ++k)
    {
        const auto hit = peak (x, at (k / 3.0), at ((k + 0.45) / 3.0));
        const auto want = std::pow (10.0, -9.0 * (1 - std::lround (127 * (1 - 0.25 * k / 3)) / 127.0) / 20);
        near ("ratchet hit " + std::to_string (k + 1) + " level", hit, want, 0.02);
        check (hit < previous, "each hit is quieter", hit, previous);
        previous = hit;
        check (peak (x, at ((k + 0.95) / 3.0), at ((k + 0.999) / 3.0)) < 0.05, "gap after the hit", peak (x, at ((k + 0.95) / 3.0), at ((k + 0.999) / 3.0)), 0);
    }
    near ("nothing after the last repeat", peak (x, at (1.3), x.size()), 0.0, 1e-3);
    near ("second repeat does not whoop, Hz", hzBetween (x, st / 3 + 0.001, st / 3 + 0.017, sr), 440.0, 1.5);

    // A new note cancels repeats that have not played yet
    lane = {};
    lane[0].repeat = 4;
    p.releaseMs = 60.0f;
    x = playSteps (p, lane, { { 0, 69, 127 }, { 0.6, 81, 127 } }, 2, sr);
    near ("new note replaces a ratchet, Hz", hzBetween (x, 0.7 * st, 1.9 * st, sr), 880.0, 1.0);

    // Clicks: a busy pattern of slides and ratchets must not jump
    for (int i = 0; i < 16; ++i) { lane[(size_t) i].slide = i % 3 == 1; lane[(size_t) i].repeat = i % 4 == 3 ? 4 : 1; lane[(size_t) i].whoop = i % 3; }
    std::vector<Ev> busy;
    for (int i = 0; i < 32; ++i) { busy.push_back ({ (double) i, 33 + (i * 5) % 12, 60 + (i * 37) % 67 }); busy.push_back ({ i + 0.97, 33 + (i * 5) % 12, 0 }); }
    p.duckOn = true;
    x = playSteps (p, lane, busy, 33, sr);
    const double limit = 6.2832 * 208 / sr * 1.5 + 1000.0 / (2.0 * sr);
    check (biggestStep (x) < limit, "largest step in a busy pattern", biggestStep (x), limit);

    // Duck: right depth on the kick, recovered later, identical every beat, off when stopped
    near ("duck on the kick, dB", duckGainDb (p, { true, 2.0, 136 }), -18, 1e-9);
    near ("duck during hold, dB", duckGainDb (p, { true, 2.0 + 0.029 * 136 / 60, 136 }), -18, 1e-9);
    near ("duck recovered, dB", duckGainDb (p, { true, 2.0 + 0.201 * 136 / 60, 136 }), 0, 1e-9);
    near ("duck halfway down, level", std::pow (10.0, duckGainDb (p, { true, 3.0 - 0.006 * 136 / 60, 136 }) / 20), (1 + std::pow (10.0, -0.9)) / 2, 0.001);
    near ("duck 13 ms before the kick, dB", duckGainDb (p, { true, 3.0 - 0.013 * 136 / 60, 136 }), 0, 1e-9);
    near ("duck while stopped, dB", duckGainDb (p, { false, 2.0, 136 }), 0, 1e-9);
    p.duckRecoveryMs = 400.0f; // longer than a beat allows
    check (std::abs (duckGainDb (p, { true, 2.99999999, 136 }) + 18) < 0.01, "long recovery still meets the next kick", duckGainDb (p, { true, 2.99999999, 136 }), -18);

    // Lane and duck off: running transport must change nothing at all
    Params plain;
    auto a = playSteps (plain, lane, busy, 33, sr);
    BassEngine e;
    e.prepare (sr);
    size_t k = 0;
    double diff = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        const Transport stopped;
        while (k < busy.size() && (double) i >= busy[k].t * st * sr)
        {
            if (busy[k].vel > 0) e.noteOn (plain, lane, stopped, busy[k].note, busy[k].vel); else e.noteOff (plain, lane, stopped, busy[k].note);
            ++k;
        }
        diff = std::max (diff, (double) std::abs (a[i] - e.next (plain, stopped)));
    }
    near ("lane and duck off change nothing", diff, 0.0, 0.0);
}

// Loudest 2 ms of energy above 1 kHz, in dB: a measure of how clicky a moment is
static double clickiness (std::vector<double> x, double a, double b, double sr)
{
    for (int pass = 0; pass < 4; ++pass)
    {
        double low = 0;
        const double c = 1 - std::exp (-6.2832 * 1000 / sr);
        for (auto& v : x) { low += c * (v - low); v -= low; }
    }
    double worst = 0;
    const auto w = (size_t) (0.002 * sr);
    for (auto i = (size_t) (a * sr); i + w < std::min (x.size(), (size_t) (b * sr)); i += w / 4)
    {
        double e = 0;
        for (size_t k = 0; k < w; ++k) e += x[i + k] * x[i + k];
        worst = std::max (worst, e / (double) w);
    }
    return 10 * std::log10 (worst + 1e-20);
}

// Cutting off an overlapped note must stay well below the new note's own attack
static void overlapTest (double sr)
{
    Params p;
    p.whoopMode = WhoopMode::off;
    p.sustain = 1.0f;
    double cut = -200, attack = -200;

    for (int note : { 33, 36, 40, 45 })
        for (double cycle : { 0.0, 0.13, 0.31, 0.47, 0.62, 0.81 })
        {
            const double at = 0.11 + cycle / 55;
            const auto both = render (p, { { 0, note, 127 }, { at, note, 127 } }, 0.2, sr);
            const auto alone = render (p, { { at, note, 127 } }, 0.2, sr);
            std::vector<double> oldNote (both.size()), newNote (alone.begin(), alone.end());
            for (size_t i = 0; i < both.size(); ++i) oldNote[i] = (double) both[i] - alone[i];
            cut = std::max (cut, clickiness (oldNote, at - 0.001, at + 0.014, sr));
            attack = std::max (attack, clickiness (newNote, at - 0.001, at + 0.014, sr));
        }
    check (cut < attack - 12, "overlap click against the attack, dB", cut, attack);
}

static double harmonicDb (const std::vector<float>& x, double hz, double sr, double from, double length);

// The duck must add nothing in the click range, at any depth
static void duckClickTest (double sr)
{
    Params p;
    p.whoopMode = WhoopMode::off; p.sustain = 1.0f; p.duckHoldMs = 119; p.duckRecoveryMs = 157;
    auto& t = p.timbre;
    t.on = true; t.driveDb = 36; t.asymmetry = 0; t.follow = 0.3f; t.clean = 0; t.toneHz = 4319;
    t.filterMode = FilterMode::lowPass; t.cutoffHz = 148; t.resonance = 0.12f; t.harmonics = { 0.8f, 0.2f, 0.5f, 0.7f };
    t.duckHighDb = 5.5f; t.duckCornerHz = 193;
    const auto measure = [&] { const auto x = playSteps (p, Lane {}, { { 0, 33, 127 } }, 32, sr); return clickiness ({ x.begin(), x.end() }, 0.3, 3.4, sr); };
    const auto plain = measure();
    p.duckOn = true;
    for (float depth : { 18.0f, 28.8f, 36.0f })
    {
        p.duckDepthDb = depth;
        const auto ducked = measure();
        check (ducked < plain + 3, "duck click at " + std::to_string ((int) depth) + " dB against the bass alone, dB", ducked, plain);
    }
}

static double harmonicDb (const std::vector<float>& x, double hz, double sr, double from, double length)
{
    double re = 0, im = 0, sum = 0;
    const auto a = (size_t) (from * sr), n = (size_t) (length * sr);
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (6.283185307 * (double) i / (double) n), ph = 6.283185307 * hz * (double) i / sr;
        re += w * x[a + i] * std::cos (ph); im += w * x[a + i] * std::sin (ph); sum += w;
    }
    return 20 * std::log10 (2 * std::sqrt (re * re + im * im) / sum + 1e-12);
}

static void timbreTests (double sr)
{
    std::printf ("-- timbre, %.0f Hz\n", sr);
    Params p;
    p.whoopMode = WhoopMode::off;
    p.sustain = 1.0f;
    p.timbre.on = true;
    p.timbre.toneHz = 12000;
    p.timbre.driveDb = 0; p.timbre.asymmetry = 0; p.timbre.clean = 0;
    auto level = [&] (int harmonic) { return harmonicDb (render (p, { { 0, 45, 127 } }, 1.0, sr), 110.0 * harmonic, sr, 0.4, 0.5); };

    // Each harmonic knob adds its own harmonic at 0.6 / 1.3 of full level and leaves the other even or odd ones alone
    for (int h = 2; h <= 5; ++h)
    {
        p.timbre.harmonics = {};
        const auto before = std::pow (10.0, level (h) / 20);
        p.timbre.harmonics[(size_t) h - 2] = 1.0f;
        const auto after = std::pow (10.0, level (h) / 20);
        check (std::abs (after - 0.6 / 1.3) < before + 0.01, "harmonic " + std::to_string (h) + " level", after, 0.6 / 1.3);
    }
    p.timbre.harmonics = {};

    // Drive alone is odd only. Asymmetry brings in the second.
    p.timbre.driveDb = 18;
    check (level (3) > -20 && level (2) < -80, "drive adds odd harmonics only, 2nd in dB", level (2), -90);
    p.timbre.asymmetry = 0.5f;
    check (level (2) > -30, "asymmetry adds the second, dB", level (2), -20);

    // Nothing folds back: a bright, folded A at 220 Hz has almost no energy between its harmonics
    p.timbre.driveDb = 24; p.timbre.fold = 0.4f;
    const auto x = render (p, { { 0, 57, 127 } }, 1.0, sr);
    double stray = -200;
    for (int n = 1; n <= 4; ++n) // folded harmonics can only land at these offsets
        for (double hz = std::fmod (n * sr, 220.0); hz < 16000; hz += 220)
            if (hz > 40)
                stray = std::max (stray, harmonicDb (x, hz, sr, 0.4, 0.5));
    check (stray < -75, "loudest folded harmonic, dB", stray, -90);

    // The bitcrusher stays in key at every rate, and leaves the low end alone
    {
        Params c;
        c.whoopMode = WhoopMode::off; c.sustain = 1.0f;
        c.timbre.on = true; c.timbre.driveDb = 0; c.timbre.asymmetry = 0;
        const auto clean = render (c, { { 0, 45, 127 } }, 1.0, sr);
        for (int rate : { 4, 7, 16, 33, 64 })
        {
            c.timbre.crush = 1.0f; c.timbre.crushRate = rate; c.timbre.crushBits = 2.3f; c.timbre.crushHighHz = 16000;
            const auto y = render (c, { { 0, 45, 127 } }, 1.0, sr);
            double added = -200, off = -200;
            for (int k = 4; k < 100; ++k)
            {
                added = std::max (added, harmonicDb (y, 110.0 * k, sr, 0.4, 0.5));
                for (double d : { 0.2, 0.364, 0.5, 0.727 }) off = std::max (off, harmonicDb (y, 110.0 * (k + d), sr, 0.4, 0.5));
            }
            check (added > -30 && off < added - 35, "crush x" + std::to_string (rate) + ": loudest out-of-key part, dB", off, added);
            near ("crush leaves the fundamental alone, dB", harmonicDb (y, 110, sr, 0.4, 0.5), harmonicDb (clean, 110, sr, 0.4, 0.5), 0.6);
        }
    }

    // Top end: lifts the highs by the amount shown, leaves the lows, and adds nothing new
    {
        Params b;
        b.whoopMode = WhoopMode::off; b.sustain = 1.0f;
        auto& bt = b.timbre;
        bt.on = true; bt.driveDb = 30; bt.toneHz = 12000; bt.topHz = 1500;
        const auto plain = render (b, { { 0, 45, 127 } }, 1.0, sr);
        bt.topShelfDb = 12;
        const auto lifted = render (b, { { 0, 45, 127 } }, 1.0, sr);
        const auto change = [&] (int k) { return harmonicDb (lifted, 110.0 * k, sr, 0.4, 0.5) - harmonicDb (plain, 110.0 * k, sr, 0.4, 0.5); };
        near ("shelf at 12 dB, change at 7.6 kHz, dB", change (69), 12, 0.3);
        near ("shelf change at 110 Hz, dB", change (1), 0, 0.02);

        // A bare sine must stay a bare sine, whatever the top end does
        bt.driveDb = 0; bt.asymmetry = 0; bt.clean = 1.0f; bt.topShelfDb = 0;
        const auto sine = render (b, { { 0, 45, 127 } }, 1.0, sr);
        bt.topShelfDb = 12; bt.topPunchDb = 12; bt.topPunchMs = 300; bt.topHz = 300;
        const auto pushed = render (b, { { 0, 45, 127 } }, 1.0, sr);
        double added = -200;
        for (int k = 8; k < 90; ++k)
            added = std::max (added, harmonicDb (pushed, 110.0 * k, sr, 0.4, 0.5) - std::max (-110.0, harmonicDb (sine, 110.0 * k, sr, 0.4, 0.5) + 19));
        check (added < 1, "shelf and punch add no harmonics, dB", added, 0);

        // Punch: louder highs at the start of a note, back to normal after it
        bt.driveDb = 30; bt.toneHz = 12000; bt.topHz = 1500; bt.topShelfDb = 0; bt.topPunchDb = 12; bt.topPunchMs = 60;
        const auto punchy = render (b, { { 0, 45, 127 } }, 1.0, sr);
        bt.topPunchDb = 0;
        const auto flat = render (b, { { 0, 45, 127 } }, 1.0, sr);
        const auto highs = [&] (const std::vector<float>& x, double from, double to) { return clickiness ({ x.begin(), x.end() }, from, to, sr); };
        check (highs (punchy, 0.002, 0.012) > highs (flat, 0.002, 0.012) + 5, "punch lifts the start, dB", highs (punchy, 0.002, 0.012), highs (flat, 0.002, 0.012));
        near ("punch is gone later, dB", highs (punchy, 0.4, 0.8), highs (flat, 0.4, 0.8), 0.1);

        // Retriggering while the punch is still up must not step
        bt.driveDb = 0; bt.clean = 0; bt.topPunchDb = 12; bt.topPunchMs = 300; bt.topHz = 300;
        std::vector<Ev> roll;
        for (int i = 0; i < 20; ++i) roll.push_back ({ i * 0.0537, 33, 127 });
        const auto x = render (b, roll, 1.2, sr);
        bt.topPunchDb = 0;
        const auto y = render (b, roll, 1.2, sr);
        check (clickiness ({ x.begin(), x.end() }, 0.01, 1.1, sr) < clickiness ({ y.begin(), y.end() }, 0.01, 1.1, sr) + 13, "punch retrigger adds no click beyond its own lift, dB",
               clickiness ({ x.begin(), x.end() }, 0.01, 1.1, sr), clickiness ({ y.begin(), y.end() }, 0.01, 1.1, sr));
    }

    // Tone slopes: the gentle one is 12 dB per octave and does not overshoot
    {
        Filter f;
        f.setLowPass (1000, sr, 0.5);
        double top = 0;
        for (int i = 0; i < (int) (0.1 * sr); ++i) top = std::max (top, f.process (1.0));
        check (top <= 1.0 + 1e-9, "gentle tone does not overshoot", top, 1);
    }

    // Switching the section on and off must not jump, and a bed must be silent while the host is stopped
    p.timbre.noise = 1.0f; p.timbre.noiseBed = true;
    near ("noise bed while stopped", peak (render (p, {}, 0.5, sr), 0, 1u << 30), 0.0, 1e-9);
    check (peak (playSteps (p, Lane {}, {}, 4, sr), 0, 1u << 30) > 0.05, "noise bed while playing", peak (playSteps (p, Lane {}, {}, 4, sr), 0, 1u << 30), 0.3);

    p.timbre.noiseBed = false; p.timbre.crush = 1.0f; p.timbre.crushBits = 1.0f; p.timbre.topShelfDb = 12; p.timbre.topPunchDb = 12; p.timbre.fmAmount = 1.0f; p.timbre.fmRatio = 7;
    p.timbre.harmonics = { 1.0f, 1.0f, 1.0f, 1.0f }; p.timbre.fold = 1.0f; p.timbre.driveDb = 36;
    const auto extreme = render (p, { { 0, 33, 127 }, { 0.1, 60, 127 }, { 0.2, 24, 127 }, { 0.3, 24, 0 } }, 3.0, sr);
    bool finite = true;
    for (auto v : extreme) finite = finite && std::isfinite (v);
    check (finite && peak (extreme, 0, 1u << 30) < 24, "everything at maximum stays finite", peak (extreme, 0, 1u << 30), 2);
    near ("and falls silent", peak (extreme, (size_t) (2.5 * sr), extreme.size()), 0.0, 1e-4);
}

static void movingFilterTests (double sr)
{
    std::printf ("-- filter and LFOs in use, %.0f Hz\n", sr);
    const double st = 15.0 / 136.0;
    Params p;
    p.whoopMode = WhoopMode::off;
    p.sustain = 1.0f;
    p.velToLevelDb = 0;
    auto& t = p.timbre;
    t.on = true; t.toneHz = 12000; t.driveDb = 24;
    const std::vector<Ev> longNote { { 0, 33, 127 } };

    // Key tracking: with resonance up, the tracked harmonic stands out, whatever the note
    t.filterMode = FilterMode::bandPass; t.resonance = 1.0f; t.keyTrack = true; t.trackHarmonic = 5;
    for (int note : { 33, 40 })
    {
        const auto x = render (p, { { 0, note, 127 } }, 1.0, sr);
        const auto hz = noteToHz (note, 0);
        const auto fifth = harmonicDb (x, hz * 5, sr, 0.4, 0.5);
        const auto others = std::max (harmonicDb (x, hz * 3, sr, 0.4, 0.5), harmonicDb (x, hz * 7, sr, 0.4, 0.5));
        check (fifth > others + 6, "key track rings the 5th harmonic of note " + std::to_string (note) + ", dB", fifth, others);
    }
    t.keyTrack = false;

    // The hardest LFO case for clicks: a full-depth square wave on every target while a clean sine plays
    t.driveDb = 0; t.asymmetry = 0; t.clean = 0; t.noise = 0; t.resonance = 0.6f; t.cutoffHz = 400;
    for (auto mode : { FilterMode::lowPass, FilterMode::bandPass, FilterMode::notch })
        for (auto target : { LfoTarget::tone, LfoTarget::cutoff, LfoTarget::resonance, LfoTarget::drive, LfoTarget::fold })
        {
            t.filterMode = mode;
            t.toneHz = 1500;
            t.resonance = target == LfoTarget::cutoff ? 0.0f : 0.6f; // a resonant filter rings when swept fast, and should
            p.lfos[0] = { target, LfoShape::square, 2, 1.0f };
            const auto x = playSteps (p, Lane {}, longNote, 16, sr);
            bool finite = true;
            for (auto v : x) finite = finite && std::isfinite (v);

            // Compare the energy above 1 kHz with the steady sound at each end of the movement, and with -50 dB
            double steady = -50;
            for (double end : { -1.0, 1.0 })
            {
                auto q = p;
                q.lfos[0].target = LfoTarget::off;
                auto push = [&] (float& v) { v = (float) modulated (target, v, end); };
                if (target == LfoTarget::tone)      push (q.timbre.toneHz);
                if (target == LfoTarget::cutoff)    push (q.timbre.cutoffHz);
                if (target == LfoTarget::resonance) push (q.timbre.resonance);
                if (target == LfoTarget::drive)     push (q.timbre.driveDb);
                if (target == LfoTarget::fold)      push (q.timbre.fold);
                const auto y = playSteps (q, Lane {}, longNote, 16, sr);
                steady = std::max (steady, clickiness ({ y.begin(), y.end() }, 0.1, 1.7, sr));
            }
            const auto jump = clickiness ({ x.begin(), x.end() }, 0.1, 1.7, sr), limit = steady + 3;
            if (! finite || peak (x, 0, 1u << 30) > 3 || jump > limit)
                check (false, "square LFO, mode " + std::to_string ((int) mode) + ", target " + std::to_string ((int) target), jump, limit);
        }
    std::printf ("      square LFO tried on 5 targets in 3 filter modes; any click would be listed above\n");

    // Turning the filter on and off during a note fades
    p.lfos[0].target = LfoTarget::off;
    t.toneHz = 12000; t.filterMode = FilterMode::off;
    BassEngine e;
    e.prepare (sr);
    std::vector<float> x;
    const Transport stopped;
    e.noteOn (p, Lane {}, stopped, 33, 127);
    for (int i = 0; i < (int) sr; ++i)
    {
        t.filterMode = (i / (int) (sr / 20)) % 2 ? FilterMode::bandPass : FilterMode::off;
        x.push_back (e.next (p, stopped));
    }
    check (biggestStep (x) < 250 / sr * 6, "largest step when switching the filter", biggestStep (x), 250 / sr * 6);

    // Tremolo-style duck: the LFO changes the duck depth
    Params d;
    d.whoopMode = WhoopMode::off; d.sustain = 1.0f; d.velToLevelDb = 0; d.duckOn = true; d.duckDepthDb = 12;
    d.lfos[0] = { LfoTarget::duck, LfoShape::square, 6, 0.5f }; // half-bar cycle: beat 1 deeper, beat 2 shallower
    const auto y = playSteps (d, Lane {}, { { 0, 69, 127 } }, 16, sr);
    auto dip = [&] (double step) { return 20 * std::log10 (peak (y, (size_t) (step * st * sr) + (size_t) (0.022 * sr), (size_t) (step * st * sr) + (size_t) (0.029 * sr))); };
    near ("duck with the LFO up, dB", dip (8), -21, 0.5);
    near ("duck with the LFO down, dB", dip (4), -3, 0.5);
}

static void waveTests (double sr)
{
    std::printf ("-- waves, %.0f Hz\n", sr);
    Params p;
    p.whoopMode = WhoopMode::off;
    p.sustain = 1.0f;
    auto level = [&] (int note, double harmonic) { return harmonicDb (render (p, { { 0, note, 127 } }, 1.0, sr), noteToHz (note, 0) * harmonic, sr, 0.4, 0.5); };

    // A saw's harmonics fall as 1/n. A sharktooth's follow from its saw and triangle halves.
    p.wave = Wave::saw;
    for (int n : { 1, 2, 3, 10, 50 })
        near ("saw harmonic " + std::to_string (n) + ", dB", level (45, n), 20 * std::log10 (2 / (pi * n)), 0.3);
    p.wave = Wave::sharktooth;
    near ("sharktooth harmonic 1, dB", level (45, 1), 20 * std::log10 ((2 / pi + 8 / (pi * pi)) * 2 / 3), 0.1);
    near ("sharktooth harmonic 2, dB", level (45, 2), 20 * std::log10 (1 / pi * 2 / 3), 0.1);

    for (auto wave : { Wave::sharktooth, Wave::saw })
    {
        p.wave = wave;
        const std::string name = wave == Wave::saw ? "saw" : "sharktooth";

        // Folded harmonics, with the timbre off, driven hard, and on a high note
        for (int setting = 0; setting < 3; ++setting)
        {
            p.timbre = {};
            p.timbre.on = setting > 0;
            p.timbre.toneHz = 12000;
            p.timbre.driveDb = setting == 2 ? 24.0f : 0.0f;
            const int note = 57;
            const auto x = render (p, { { 0, note, 127 } }, 1.0, sr);
            double stray = -200;
            for (int n = 1; n <= 4; ++n)
                for (double hz = std::fmod (n * sr, 220.0); hz < 16000; hz += 220)
                    if (hz > 40) stray = std::max (stray, harmonicDb (x, hz, sr, 0.4, 0.5));
            check (stray < -55, name + ", loudest folded harmonic, setting " + std::to_string (setting) + ", dB", stray, -80);
        }
        p.timbre = {};

        const auto x = render (p, { { 0, 33, 127 } }, 0.1, sr);
        check (peak (x, 0, (size_t) (0.0005 * sr)) < 0.02, name + " starts quietly", peak (x, 0, (size_t) (0.0005 * sr)), 0);
        const auto ended = render (p, { { 0, 33, 127 }, { 0.2, 33, 0 } }, 1.5, sr);
        near (name + " ends in silence", peak (ended, (size_t) (1.0 * sr), ended.size()), 0, 1e-5);

        // Harmonics bars and Clean Sine still work from a sine: each bar adds the same amount to its harmonic
        p.timbre.on = true; p.timbre.driveDb = 0; p.timbre.asymmetry = 0; p.timbre.clean = 0; p.timbre.toneHz = 12000;
        const auto fundamental = std::pow (10.0, level (45, 1) / 20);
        p.timbre.clean = 1.0f;
        near ("Clean Sine adds fully to the " + name, std::pow (10.0, level (45, 1) / 20) - fundamental, 1.0, 0.06);
        p.timbre = {};
    }

    // Overlapping notes: the cut must not click beyond the wave's own edges
    p.wave = Wave::saw;
    std::vector<Ev> roll;
    for (int i = 0; i < 20; ++i) roll.push_back ({ i * 0.0537, 33, 127 });
    const auto rolled = render (p, roll, 1.1, sr), held = render (p, { { 0, 33, 127 } }, 1.1, sr);
    const auto a = clickiness ({ rolled.begin(), rolled.end() }, 0.02, 1.0, sr), b = clickiness ({ held.begin(), held.end() }, 0.02, 1.0, sr);
    check (a < b + 4, "overlapping saws against one held saw, dB", a, b);
}

int main()
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("-- %.0f Hz\n", sr);
        Params p;
        p.sustain = 1.0f;
        p.whoopMode = WhoopMode::off;

        // Tuning: MIDI 33 is 55 Hz. Live shows it as A0.
        auto z = crossings (render (p, { { 0, 33, 127 } }, 2.0, sr), sr);
        near ("A at 55 Hz", (z.size() - 1) / (z.back() - z.front()), 55.0, 0.001);

        p.tuneCents = -9.5f;
        z = crossings (render (p, { { 0, 33, 127 } }, 2.0, sr), sr);
        near ("tuned to the 54.7 Hz kick", (z.size() - 1) / (z.back() - z.front()), 54.7, 0.01);
        p.tuneCents = 0.0f;

        // Whoop: cycles counted during the whoop must match the integral of the demo's pitch formula.
        for (bool rise : { false, true })
        {
            p.whoopMode = WhoopMode::everyNote;
            p.whoopRise = rise;
            z = crossings (render (p, { { 0, 45, 100 } }, 0.5, sr), sr);
            const double end = z.back(), T = 0.15;
            double cycles = 0;
            const int n = 200000;
            for (int i = 0; i < n; ++i)
            {
                const double t = (i + 0.5) / n * end;
                cycles += 110.0 * (t < T ? std::exp2 ((rise ? -12.0 : 12.0) * std::pow (1 - t / T, 2.2f) / 12.0) : 1.0) * end / n;
            }
            near (rise ? "whoop rise, cycles" : "whoop drop, cycles", (double) z.size(), cycles, 0.02);
        }
        p.whoopRise = false;

        // Velocity: level follows, and a loud note starts a louder one by exactly the set range.
        p.whoopMode = WhoopMode::off;
        const auto loud = peak (render (p, { { 0, 45, 127 } }, 0.3, sr), 0, 1u << 30);
        const auto soft = peak (render (p, { { 0, 45, 64 } }, 0.3, sr), 0, 1u << 30);
        near ("velocity 64 against 127, dB", 20 * std::log10 (soft / loud), -9.0 * (1 - 64 / 127.0), 0.02);
        near ("full velocity peak", loud, 1.0, 0.005);

        // Release: silent after the note ends.
        auto x = render (p, { { 0, 45, 127 }, { 0.2, 45, 0 } }, 1.0, sr);
        near ("silent after release", peak (x, (size_t) (0.7 * sr), x.size()), 0.0, 1e-9);

        // Fast overlapping retriggers must not jump. A clean 110 Hz sine moves at most 2*pi*110/sr per sample.
        std::vector<Ev> roll;
        for (int i = 0; i < 40; ++i) roll.push_back ({ i * 0.0137, 45, 127 });
        x = render (p, roll, 0.7, sr);
        double jump = 0;
        for (size_t i = 1; i < x.size(); ++i) jump = std::max (jump, (double) std::abs (x[i] - x[i - 1]));
        const double limit = 6.2832 * 110 / sr * 1.5 + 1000.0 / (2.0 * sr); // sine slope plus the 2 ms fade slope
        check (jump < limit, "largest step while retriggering", jump, limit);
        check (peak (x, 0, x.size()) < 1.5, "peak while retriggering", peak (x, 0, x.size()), 1.5);

        // A stale note off must not cut the newer note.
        x = render (p, { { 0, 45, 127 }, { 0.1, 47, 127 }, { 0.15, 45, 0 } }, 0.6, sr);
        check (peak (x, (size_t) (0.5 * sr), x.size()) > 0.9, "old note off ignored", peak (x, (size_t) (0.5 * sr), x.size()), 1.0);
    }

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        laneTests (sr);
        overlapTest (sr);
        duckClickTest (sr);
        timbreTests (sr);
        waveTests (sr);
        filterTests (sr);
        movingFilterTests (sr);
    }

    lfoTests();

    // Velocity trigger
    Params p;
    near ("whoop at velocity 104", whoopAmount (p, 104), 0.0, 1e-9);
    near ("whoop at velocity 105", whoopAmount (p, 105), 1.0 / 23.0, 1e-9);
    near ("whoop at velocity 127", whoopAmount (p, 127), 1.0, 1e-9);

    std::printf ("%s\n", failures == 0 ? "ALL PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
