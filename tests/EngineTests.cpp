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
        const Transport t { true, (startStep + (double) i / perStep) / 4.0, 136.0 };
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
    near ("duck 1 ms before the kick, dB", duckGainDb (p, { true, 3.0 - 0.001 * 136 / 60, 136 }), -13.5, 0.01);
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

    // Switching the section on and off must not jump, and a bed must be silent while the host is stopped
    p.timbre.noise = 1.0f; p.timbre.noiseBed = true;
    near ("noise bed while stopped", peak (render (p, {}, 0.5, sr), 0, 1u << 30), 0.0, 1e-9);
    check (peak (playSteps (p, Lane {}, {}, 4, sr), 0, 1u << 30) > 0.05, "noise bed while playing", peak (playSteps (p, Lane {}, {}, 4, sr), 0, 1u << 30), 0.3);

    p.timbre.noiseBed = false; p.timbre.sizzle = 1.0f; p.timbre.sizzleSweep = 2.0f; p.timbre.fmAmount = 1.0f; p.timbre.fmRatio = 7;
    p.timbre.harmonics = { 1.0f, 1.0f, 1.0f, 1.0f }; p.timbre.fold = 1.0f; p.timbre.driveDb = 36;
    const auto extreme = render (p, { { 0, 33, 127 }, { 0.1, 60, 127 }, { 0.2, 24, 127 }, { 0.3, 24, 0 } }, 3.0, sr);
    bool finite = true;
    for (auto v : extreme) finite = finite && std::isfinite (v);
    check (finite && peak (extreme, 0, 1u << 30) < 4, "everything at maximum stays finite", peak (extreme, 0, 1u << 30), 2);
    near ("and falls silent", peak (extreme, (size_t) (2.5 * sr), extreme.size()), 0.0, 1e-4);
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
        timbreTests (sr);
    }

    // Velocity trigger
    Params p;
    near ("whoop at velocity 104", whoopAmount (p, 104), 0.0, 1e-9);
    near ("whoop at velocity 105", whoopAmount (p, 105), 1.0 / 23.0, 1e-9);
    near ("whoop at velocity 127", whoopAmount (p, 127), 1.0, 1e-9);

    std::printf ("%s\n", failures == 0 ? "ALL PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
