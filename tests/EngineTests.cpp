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

    for (size_t i = 0; i < out.size(); ++i)
    {
        while (k < evs.size() && (double) i >= evs[k].t * sr)
        {
            if (evs[k].vel > 0) e.noteOn (p, evs[k].note, evs[k].vel); else e.noteOff (evs[k].note);
            ++k;
        }
        out[i] = e.next();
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

    // Velocity trigger
    Params p;
    near ("whoop at velocity 104", whoopAmount (p, 104), 0.0, 1e-9);
    near ("whoop at velocity 105", whoopAmount (p, 105), 1.0 / 23.0, 1e-9);
    near ("whoop at velocity 127", whoopAmount (p, 127), 1.0, 1e-9);

    std::printf ("%s\n", failures == 0 ? "ALL PASSED" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
