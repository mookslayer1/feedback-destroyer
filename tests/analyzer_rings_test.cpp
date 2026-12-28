// Freqd Out Multi analyser test (v7.1): one ring must give one notch candidate.
// Builds without JUCE using the small stand-ins in tests/analyzer_shim:
//   c++ -O2 -std=c++17 -Itests/analyzer_shim tests/analyzer_rings_test.cpp -o analyzer_rings_test
#include "JuceHeader.h"
#include "../SourceMulti/Analyzer.h"
#include <cstdio>
#include <random>
#include <map>
#include <vector>

static const double SR = 48000, PI = 3.14159265358979;
struct Tone { double f, startDb, growDbPerSec; };

// signal: tones, optionally clipped like an analogue stage (8x oversampled, filtered, decimated)
static std::vector<float> make (const std::vector<Tone>& tones, double secs, bool clip, float noise = 3e-5f)
{
    const int OS = clip ? 8 : 1;
    const size_t N = (size_t) (secs * SR);
    std::vector<double> hi (N * OS);
    std::vector<double> ph (tones.size(), 0.0);
    for (size_t i = 0; i < hi.size(); ++i)
    {
        const double t = i / (SR * OS);
        double s = 0;
        for (size_t k = 0; k < tones.size(); ++k)
        {
            ph[k] += 2 * PI * tones[k].f / (SR * OS);
            s += std::pow (10.0, (tones[k].startDb + tones[k].growDbPerSec * t) / 20.0) * std::sin (ph[k]);
        }
        hi[i] = clip ? std::tanh (3.0 * s) / 3.0 * 1.5 : s;
    }
    std::vector<float> x (N);
    // same noise on every platform (std::normal_distribution differs between Mac and Linux)
    std::mt19937 gen (1);
    auto nd = [&gen] (std::mt19937&) {
        const double u1 = (gen() + 1.0) / 4294967297.0, u2 = (gen() + 1.0) / 4294967297.0;
        return (float) (std::sqrt (-2.0 * std::log (u1)) * std::cos (2.0 * 3.14159265358979 * u2)); };
    std::mt19937& rng = gen;
    if (! clip)
    {
        for (size_t i = 0; i < N; ++i) x[i] = (float) hi[i] + noise * nd (rng);
        return x;
    }
    std::vector<double> fir (255);
    const double fc = 20000.0 / (SR * OS);
    for (int k = 0; k < 255; ++k)
    {
        const double n = k - 127, w = 0.42 - 0.5 * std::cos (2 * PI * k / 254) + 0.08 * std::cos (4 * PI * k / 254);
        fir[(size_t) k] = (n == 0 ? 2 * fc : std::sin (2 * PI * fc * n) / (PI * n)) * w;
    }
    for (size_t i = 0; i < N; ++i)
    {
        double acc = 0;
        for (int k = 0; k < 255; ++k)
        {
            const long j = (long) (i * OS) - k;
            if (j >= 0) acc += fir[(size_t) k] * hi[(size_t) j];
        }
        x[i] = (float) acc + 3e-5f * nd (rng);
    }
    return x;
}

// distinct candidate frequencies (grouped within 1%) and how many frames raised each
static std::vector<std::pair<double, int>> run (int order, int hop, int stride, double lo, double hi, float thr, const std::vector<float>& x)
{
    Analyzer a;
    a.prepare (order, hop, stride);
    std::map<int, int> seen;
    for (float s : x)
        if (a.push (s))
        {
            Candidate c[8];
            const int n = a.analyse (SR, lo, hi, thr, 1.0, c, 8);
            for (int k = 0; k < n; ++k) seen[(int) std::lround (c[k].freq)]++;
        }
    std::vector<std::pair<double, int>> g;
    for (auto& [f, c] : seen)
    {
        if (! g.empty() && f < g.back().first * 1.01) g.back().second += c;
        else g.push_back ({ (double) f, c });
    }
    return g;
}

// v7.6: when does a growing ring first show as a close note, and when as a candidate?
static int closeEvents = 0;
static std::pair<double, double> firstTimes (int order, int hop, int stride, double lo, double hi, float thr, const std::vector<float>& x, double f0)
{
    Analyzer a;
    a.prepare (order, hop, stride);
    double tNear = -1, tCand = -1, lastEv = -1e9;
    closeEvents = 0;
    for (size_t i = 0; i < x.size(); ++i)
        if (a.push (x[i]))
        {
            Candidate c[8];
            const int n = a.analyse (SR, lo, hi, thr, 1.0, c, 8);
            const double t = (double) i / SR;
            for (int k = 0; k < n; ++k) if (tCand < 0 && std::abs (c[k].freq / f0 - 1.0) < 0.01) tCand = t;
            for (int k = 0; k < a.nearCount; ++k)
                if (std::abs (a.nearOut[(size_t) k].freq / f0 - 1.0) < 0.01)
                {
                    if (tNear < 0) tNear = t;
                    if (t - lastEv > 2.0) { ++closeEvents; lastEv = t; }
                }
        }
    return { tNear, tCand };
}

static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++fails; }
static bool has (const std::vector<std::pair<double, int>>& g, double f) { for (auto& [x, c] : g) if (std::abs (x / f - 1.0) < 0.01) return true; return false; }

int main()
{
    struct A { const char* n; int o, h, s; double lo, hi; float thr; };
    const A low { "low", 15, 8192, 1, 80, 400, 18 }, mainA { "main", 13, 2048, 1, 400, 16000, 18 }, fast { "fast", 11, 256, 4, 500, 16000, 14 };
    auto both = [&] (const std::vector<float>& x) { return std::make_pair (run (mainA.o, mainA.h, mainA.s, mainA.lo, mainA.hi, mainA.thr, x),
                                                                          run (fast.o, fast.h, fast.s, fast.lo, fast.hi, fast.thr, x)); };

    {
        auto x = make ({ { 1100, -50, 12 } }, 3.5, false);
        auto [m, f] = both (x);
        check (m.size() == 1 && f.size() == 1 && has (m, 1100), "a clean ring gives one candidate");
    }
    {
        auto x = make ({ { 1100, -40, 14 } }, 3.5, true);
        auto [m, f] = both (x);
        std::printf ("      clipping howl: main %zu, fast %zu distinct\n", m.size(), f.size());
        check (m.size() == 1 && f.size() == 1 && has (m, 1100) && has (f, 1100), "a clipping howl gives one candidate, at its own pitch (no distortion products)");
    }
    {
        auto x = make ({ { 1600, -50, 12 }, { 1750, -52, 11 } }, 3.5, false);
        auto [m, f] = both (x);
        check (has (m, 1600) && has (m, 1750) && has (f, 1600) && has (f, 1750), "two real rings 1.5 semitones apart are both caught");
    }
    {
        auto x = make ({ { 550, -50, 12 }, { 110, -30, 0 }, { 220, -36, 0 }, { 330, -42, 0 } }, 3.5, false);
        auto [m, f] = both (x);
        check (has (m, 550) && has (f, 550), "a real ring at 5x a steady bass note is still caught");
    }
    {
        auto x = make ({ { 1640, -50, 12 }, { 820, -35, 0 } }, 3.5, false);
        auto [m, f] = both (x);
        check (has (m, 1640) && has (f, 1640), "a real ring at 2x a steady room tone is still caught");
    }
    {
        auto x = make ({ { 220, -40, 6 }, { 440, -44, 6 }, { 660, -48, 6 }, { 880, -50, 6 }, { 1100, -54, 6 }, { 1320, -58, 6 }, { 1540, -60, 6 } }, 3.5, false);
        auto [m, f] = both (x);
        check (m.empty() && f.empty(), "a swelling sung note's partials raise no candidates");
    }
    {
        auto x = make ({ { 250, -50, 12 } }, 3.5, false);
        auto g = run (low.o, low.h, low.s, low.lo, low.hi, low.thr, x);
        check (g.size() == 1 && has (g, 250), "a low ring (250 Hz) gives one candidate on the low analyser");
    }

        {
        auto x = make ({ { 2200, -95, 12 } }, 8.0, false, 1e-2f);   // a slow ring rising out of a noisy room
        auto [tn, tc] = firstTimes (13, 2048, 1, 400, 16000, 18, x, 2200);
        std::printf ("      close note first at %.2f s, notch candidate at %.2f s\n", tn, tc);
        check (tn >= 0 && tc > 0 && tn < tc, "a growing ring shows as a close note before it becomes a candidate");
        auto y = make ({ { 2200, -62, 0 }, { 3100, -58, 0 }, { 5400, -64, 0 } }, 12.0, false, 1e-2f);  // a steady tone never counts as a close note
        int ev = 0;
        for (double f : { 2200.0, 3100.0, 5400.0 }) { firstTimes (13, 2048, 1, 400, 16000, 18, y, f); ev += closeEvents; }
        std::printf ("      steady tones: %d close-note events in 3 x 12 s\n", ev);
        check (ev <= 1, "steady tones in a noisy room give (almost) no close notes: at most 1 in 3 x 12 s");
    }
std::printf ("\n%s (%d failures)\n", fails ? "SOME TESTS FAILED" : "ALL TESTS PASSED", fails);
    return fails ? 1 : 0;
}
