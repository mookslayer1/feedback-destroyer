// Minimal stand-ins for the JUCE pieces SourceMulti/Analyzer.h uses (test only).
#pragma once
#include <cmath>
#include <complex>
#include <vector>
#include <algorithm>
#include <cstddef>
namespace juce {
template <typename T> T jmax (T a, T b) { return a > b ? a : b; }
template <typename T> T jmax (T a, T b, T c) { return jmax (jmax (a, b), c); }
template <typename T> T jmin (T a, T b) { return a < b ? a : b; }
template <typename T> T jlimit (T lo, T hi, T v) { return v < lo ? lo : (v > hi ? hi : v); }
struct Decibels { static float gainToDecibels (float g, float minus) { return g > 0 ? jmax (minus, 20.f * std::log10 (g)) : minus; } };
namespace dsp {
struct FFT {
    int n;
    explicit FFT (int order) : n (1 << order) {}
    void performFrequencyOnlyForwardTransform (float* d, bool) const {
        std::vector<std::complex<double>> x ((size_t) n);
        for (int i = 0; i < n; ++i) x[(size_t) i] = d[i];
        // iterative radix-2
        for (int i = 1, j = 0; i < n; ++i) { int b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap (x[(size_t) i], x[(size_t) j]); }
        for (int len = 2; len <= n; len <<= 1) { double a = -2 * M_PI / len; std::complex<double> wl (std::cos (a), std::sin (a));
            for (int i = 0; i < n; i += len) { std::complex<double> w (1); for (int k = 0; k < len / 2; ++k) { auto u = x[(size_t) (i + k)], v = x[(size_t) (i + k + len / 2)] * w; x[(size_t) (i + k)] = u + v; x[(size_t) (i + k + len / 2)] = u - v; w *= wl; } } }
        for (int k = 0; k <= n / 2; ++k) d[k] = (float) std::abs (x[(size_t) k]);
    }
};
template <typename F> struct WindowingFunction {
    enum Type { hann };
    static void fillWindowingTables (F* w, size_t size, Type, bool) { for (size_t i = 0; i < size; ++i) w[i] = (F) (0.5 - 0.5 * std::cos (2 * M_PI * (double) i / (double) (size - 1))); }
};
}
}
