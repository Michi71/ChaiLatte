// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The 17 wavetables of the Texture engine. None comes from elsewhere: each
// table is 16 single-cycle waves computed here from a formula (a spectrum or
// a shape in time), see recipes below and docs/PROVENANCE.md.
//
// Every wave is stored band-limited at ten mip levels: level L keeps the
// harmonics up to 512 >> L, at a table size of at least eight samples per
// period of its highest harmonic. A voice reads the level whose harmonics
// all stay below the Nyquist frequency at its pitch, and crossfades between
// two neighbouring waves for a position between them.
//
// Built once per process (about 10 MB), not real-time safe; the reads are.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "chai/dsp.h"

namespace chai {

namespace detail {

// In-place iterative radix-2 FFT (n a power of two); inverse without 1/n.
inline void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2.0 * kPi / static_cast<double>(len) * (inverse ? 1.0 : -1.0);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

}  // namespace detail

class Wavetables {
public:
    static constexpr int kTables = 17;
    static constexpr int kWaves = 16;
    static constexpr int kLevels = 10;
    static constexpr int kMaxHarmonic = 512;
    static constexpr int kSourceSize = 4096;

    static const Wavetables& instance() {
        static const Wavetables t;
        return t;
    }

    static const std::array<const char*, kTables>& names() {
        static const std::array<const char*, kTables> n{
            "Poly Saw", "Pulse Width", "Sync Sweep", "Resonant", "Formant", "Choir", "Organ", "Hollow", "Reed",
            "PD Sweep", "Fold",     "Digital",     "Bell Air",  "Spectral", "Glass",  "Air Strings", "Vibes"};
        return n;
    }

    static int levelSize(int level) noexcept {
        const int h = kMaxHarmonic >> level;
        return std::max(256, 8 * h);
    }
    static int harmonicsAt(int level) noexcept { return kMaxHarmonic >> level; }

    // The level for a note frequency: the most harmonics that stay below
    // 0.45 of the sample rate.
    static int levelFor(double hz, double rate) noexcept {
        const double hmax = 0.45 * rate / std::max(hz, 1.0);
        int l = 0;
        while (l + 1 < kLevels && harmonicsAt(l) > hmax) ++l;
        return l;
    }

    // One sample of table `t` at position 0..1 (across its 16 waves), phase
    // 0..1, mip level `level`.
    float read(int t, double position, double phase, int level) const noexcept {
        const double w = std::clamp(position, 0.0, 1.0) * (kWaves - 1);
        const int i = std::min(static_cast<int>(w), kWaves - 2);
        const auto f = static_cast<float>(w - i);
        const float a = readWave(t, i, phase, level);
        const float b = readWave(t, i + 1, phase, level);
        return a + f * (b - a);
    }

private:
    float readWave(int t, int wave, double phase, int level) const noexcept {
        const int size = levelSize(level);
        const float* d = data_.data() + offset(t, wave, level);
        const double x = phase * size;
        const int i = static_cast<int>(x);
        const auto f = static_cast<float>(x - i);
        return d[i] + f * (d[i + 1] - d[i]);  // d[size] repeats d[0]
    }

    static std::size_t perWave() {
        std::size_t n = 0;
        for (int l = 0; l < kLevels; ++l) n += static_cast<std::size_t>(levelSize(l) + 1);
        return n;
    }
    std::size_t offset(int t, int wave, int level) const noexcept {
        return (static_cast<std::size_t>(t) * kWaves + static_cast<std::size_t>(wave)) * perWave_ + levelOffset_[static_cast<std::size_t>(level)];
    }

    using Spectrum = std::vector<std::complex<double>>;  // harmonics 0..kMaxHarmonic

    Wavetables() : perWave_(perWave()) {
        std::size_t o = 0;
        for (int l = 0; l < kLevels; ++l) {
            levelOffset_[static_cast<std::size_t>(l)] = o;
            o += static_cast<std::size_t>(levelSize(l) + 1);
        }
        data_.assign(perWave_ * kTables * kWaves, 0.0f);
        for (int t = 0; t < kTables; ++t)
            for (int w = 0; w < kWaves; ++w) store(t, w, recipe(t, static_cast<double>(w) / (kWaves - 1)));
    }

    // ---- recipes: a spectrum for table t at morph position x (0..1)

    static Spectrum fromAmplitudes(const std::function<double(int)>& amp, double phaseSpread = 0.0, std::uint32_t seed = 1) {
        Spectrum s(kMaxHarmonic + 1);
        Rng rng(seed);
        for (int n = 1; n <= kMaxHarmonic; ++n) {
            const double ph = phaseSpread * kPi * rng.bipolar();
            // sine phase: x(t) = sum a_n sin(2 pi n t + ph)
            s[static_cast<std::size_t>(n)] = std::polar(amp(n), ph - kPi / 2);
        }
        return s;
    }

    static Spectrum fromTime(const std::function<double(double)>& f) {
        std::vector<std::complex<double>> a(kSourceSize);
        for (int i = 0; i < kSourceSize; ++i) a[static_cast<std::size_t>(i)] = f(static_cast<double>(i) / kSourceSize);
        detail::fft(a, false);
        Spectrum s(kMaxHarmonic + 1);
        for (int n = 1; n <= kMaxHarmonic; ++n) s[static_cast<std::size_t>(n)] = a[static_cast<std::size_t>(n)] * (2.0 / kSourceSize);
        return s;
    }

    // a vowel's spectral envelope as harmonic weights, for a 110 Hz voice
    static double vowel(int n, double f1, double f2, double f3) {
        const double f = 110.0 * n;
        auto peak = [f](double c, double bw, double g) { return g / (1.0 + std::pow((f - c) / bw, 2.0)); };
        return 0.04 + peak(f1, 90.0, 1.0) + peak(f2, 120.0, 0.6) + peak(f3, 200.0, 0.25);
    }

    static Spectrum recipe(int t, double x) {
        switch (t) {
            case 0:  // Poly Saw: a saw through a comb that sweeps (a flanged saw)
                return fromAmplitudes([x](int n) {
                    return (1.0 / n) * (0.35 + 0.65 * std::fabs(std::cos(kPi * n * x * 0.12)));
                });
            case 1:  // Pulse Width: 50 % down to 4 %
                return fromTime([x](double p) { return p < 0.5 - 0.46 * x ? 1.0 : -1.0; });
            case 2:  // Sync Sweep: a saw restarted 1 to 8 times per period, faded at the restart
                return fromTime([x](double p) {
                    const double r = 1.0 + 7.0 * x;
                    const double s = p * r;
                    return (2.0 * (s - std::floor(s)) - 1.0) * (1.0 - p);
                });
            case 3:  // Resonant: a saw under a resonant peak that climbs from the 2nd to the 64th harmonic
                return fromAmplitudes([x](int n) {
                    const double c = 2.0 * std::pow(32.0, x);
                    const double d = std::log2(n / c);
                    const double lp = n <= c ? 1.0 : std::pow(c / n, 2.0);
                    return (1.0 / n) * (lp + 3.0 * std::exp(-d * d * 18.0));
                });
            case 4: {  // Formant: a - e - i - o - u
                static const double F[5][3] = {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240}};
                const double v = x * 4.0;
                const int i = std::min(3, static_cast<int>(v));
                const double f = v - i;
                double fm[3];
                for (int k = 0; k < 3; ++k) fm[k] = F[i][k] + f * (F[i + 1][k] - F[i][k]);
                return fromAmplitudes([fm](int n) { return vowel(n, fm[0], fm[1], fm[2]) / std::sqrt(n); });
            }
            case 5: {  // Choir: "aah" to "ooh", the harmonics with scattered phases
                const double f1 = 730 - 330 * x, f2 = 1090 - 220 * x, f3 = 2440 - 200 * x;
                return fromAmplitudes([=](int n) { return vowel(n, f1, f2, f3) / n; }, 1.0, 77);
            }
            case 6: {  // Organ: drawbar settings from flute to full
                static const int H[6] = {1, 2, 3, 4, 6, 8};
                const double lv[6] = {1.0, 0.2 + 0.8 * x, 0.5 * x, 0.1 + 0.6 * x, 0.45 * x * x, 0.35 * x * x};
                return fromAmplitudes([lv](int n) {
                    for (int k = 0; k < 6; ++k)
                        if (H[k] == n) return lv[k];
                    return 0.0;
                });
            }
            case 7:  // Hollow: square to saw, the even harmonics fading in
                return fromAmplitudes([x](int n) { return (n % 2 ? 1.0 : x) / n; });
            case 8:  // Reed: a sine driven into an asymmetric saturation
                return fromTime([x](double p) {
                    const double d = 1.0 + 11.0 * x * x;
                    return std::tanh(d * (std::sin(kTwoPi * p) + 0.3 * x)) - std::tanh(d * 0.3 * x);
                });
            case 9:  // PD Sweep: phase distortion, the knee moving toward the start
                return fromTime([x](double p) {
                    const double k = 0.5 - 0.47 * x;
                    const double q = p < k ? 0.5 * p / k : 0.5 + 0.5 * (p - k) / (1.0 - k);
                    return -std::cos(kTwoPi * q);
                });
            case 10:  // Fold: a sine folded back on itself 1 to 7 times
                return fromTime([x](double p) { return std::sin(kPi * (0.5 + 3.0 * x) * std::sin(kTwoPi * p)); });
            case 11:  // Digital: a sine quantised to fewer and fewer steps
                return fromTime([x](double p) {
                    const double q = std::pow(2.0, 5.0 - 4.0 * x);
                    return std::round(std::sin(kTwoPi * p) * q) / q;
                });
            case 12:  // Bell Air: the fundamental, then partials 5, 9, 13, 17 rising in turn
                return fromAmplitudes([x](int n) {
                    if (n == 1) return 1.0;
                    if ((n - 1) % 4 != 0 || n > 21) return 0.0;
                    const double c = 1.0 + 20.0 * x;
                    return 0.7 * std::exp(-std::pow((n - c) / 5.0, 2.0));
                });
            case 13:  // Spectral: harmonics added one by one, up to 32
                return fromAmplitudes([x](int n) {
                    const double top = 1.0 + 31.0 * x;
                    return n <= top ? 1.0 / std::sqrt(n) : (n < top + 1.0 ? (top + 1.0 - n) / std::sqrt(n) : 0.0);
                });
            case 14:  // Glass: sparse partials whose weights turn over
                return fromAmplitudes([x](int n) {
                    static const int P[6] = {1, 4, 7, 11, 16, 22};
                    for (int k = 0; k < 6; ++k)
                        if (P[k] == n) return 0.3 + 0.7 * std::fabs(std::sin(kPi * (x * 1.5 + 0.17 * k)));
                    return 0.0;
                });
            case 15:  // Air Strings: a saw whose harmonics are scattered in level and phase, brighter along the table
                return fromAmplitudes([x](int n) {
                    Rng r(static_cast<std::uint32_t>(n) * 2654435761u);
                    const double j = 0.55 + 0.45 * r.unit();
                    return j / n * std::exp(-n / (4.0 + 60.0 * x * x));
                }, 0.6, 5);
            case 16:  // Vibes: a sine with the 4th and 10th harmonics, ringing in and out
            default:
                return fromAmplitudes([x](int n) {
                    if (n == 1) return 1.0;
                    if (n == 4) return 0.5 * std::sin(kPi * x);
                    if (n == 10) return 0.25 * x;
                    return 0.0;
                });
        }
    }

    void store(int t, int w, const Spectrum& s) {
        // level 0 first: its peak sets the scale for every level of this wave
        double scale = 0.0;
        for (int l = 0; l < kLevels; ++l) {
            const int size = levelSize(l), h = harmonicsAt(l);
            std::vector<std::complex<double>> a(static_cast<std::size_t>(size));
            for (int n = 1; n <= h && n < size / 2; ++n) {
                // real signal: a_n e^{i...} + conj at -n; x = sum Re(c_n e^{i 2 pi n t})
                a[static_cast<std::size_t>(n)] = s[static_cast<std::size_t>(n)] * 0.5;
                a[static_cast<std::size_t>(size - n)] = std::conj(s[static_cast<std::size_t>(n)]) * 0.5;
            }
            detail::fft(a, true);
            if (l == 0) {
                double peak = 0.0;
                for (const auto& v : a) peak = std::max(peak, std::fabs(v.real()));
                scale = peak > 0.0 ? 1.0 / peak : 1.0;
            }
            float* d = data_.data() + offset(t, w, l);
            for (int i = 0; i < size; ++i) d[i] = static_cast<float>(a[static_cast<std::size_t>(i)].real() * scale);
            d[size] = d[0];
        }
    }

    std::size_t perWave_;
    std::array<std::size_t, kLevels> levelOffset_{};
    std::vector<float> data_;
};

}  // namespace chai
