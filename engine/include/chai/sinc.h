// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Band-limited interpolation: a Kaiser-windowed sinc, 32 taps, as a
// polyphase table (256 phases, linear between neighbouring phases) for a
// set of cutoffs. A voice that plays a sample faster than its native rate
// lowers the cutoff so the content above the new Nyquist is removed instead
// of folding back. Everything is computed here; no table comes from elsewhere.
#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

namespace chai {

class Sinc {
public:
    static constexpr int kTaps = 32;     // samples x[i-15] .. x[i+16]
    static constexpr int kBefore = 15;   // taps before the read point
    static constexpr int kPhases = 256;
    static constexpr int kCutoffs = 12;  // cutoff 1.0 down to 0.45 in equal steps
    static constexpr double kMinCutoff = 0.45;
    static constexpr double kBeta = 8.0; // Kaiser window shape: about 80 dB stop band
    // Half the transition band of this kernel, as a fraction of Nyquist
    // (Kaiser's estimate (A - 8) / (2.285 (N - 1)) for A = 80 dB, halved).
    static constexpr double kHalfTransition = 0.14;

    static const Sinc& table() {
        static const Sinc t;
        return t;
    }

    static double cutoffOf(int index) { return 1.0 - (1.0 - kMinCutoff) * index / (kCutoffs - 1); }

    // Cutoff for a read step (source frames per output sample): the stop band
    // starts where a component would fold back below 0.8 of the output
    // Nyquist; what folds above that (beyond 17.6 kHz at 44.1 kHz) is left
    // to the transition band in exchange for a wider pass band.
    static double cutoffForStep(double step) {
        if (step <= 1.0) return 1.0;
        const double c = 1.2 / step - kHalfTransition;
        return c > 1.0 ? 1.0 : c;
    }

    // The smallest table index whose cutoff does not exceed `cutoff`
    // (cutoff as a fraction of the source Nyquist, 1 = full band).
    static int indexFor(double cutoff) {
        if (cutoff >= 1.0) return 0;
        const int i = static_cast<int>(std::ceil((1.0 - cutoff) / (1.0 - kMinCutoff) * (kCutoffs - 1) - 1e-9));
        return i < 0 ? 0 : (i >= kCutoffs ? kCutoffs - 1 : i);
    }

    // Windowed sinc at distance d (in source samples) for a given cutoff.
    static double value(double d, double cutoff) {
        const double half = kTaps / 2.0;
        if (std::fabs(d) >= half) return 0.0;
        const double x = cutoff * d;
        const double s = std::fabs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
        const double r = d / half;
        return cutoff * s * besselI0(kBeta * std::sqrt(1.0 - r * r)) / besselI0(kBeta);
    }

    // x points at the sample at floor(pos); frac = pos - floor(pos).
    // x[-kBefore] .. x[kTaps - kBefore - 1] must be readable.
    float interpolate(const float* x, double frac, int cutoffIndex) const noexcept {
        const double p = frac * kPhases;
        int ph = static_cast<int>(p);
        if (ph >= kPhases) ph = kPhases - 1;
        const float t = static_cast<float>(p - ph);
        const float* a = row(cutoffIndex, ph);
        const float* b = a + kTaps;
        const float* s = x - kBefore;
        float acc = 0.0f;
        for (int k = 0; k < kTaps; ++k) acc += s[k] * (a[k] + t * (b[k] - a[k]));
        return acc;
    }

    const float* row(int cutoffIndex, int phase) const noexcept {
        return &h_[(static_cast<std::size_t>(cutoffIndex) * (kPhases + 1) + static_cast<std::size_t>(phase)) * kTaps];
    }

    static constexpr double kPi = 3.14159265358979323846;

private:
    Sinc() : h_(static_cast<std::size_t>(kCutoffs) * (kPhases + 1) * kTaps) {
        for (int c = 0; c < kCutoffs; ++c) {
            const double cut = cutoffOf(c);
            for (int ph = 0; ph <= kPhases; ++ph) {
                const double frac = static_cast<double>(ph) / kPhases;
                double w[kTaps];
                double sum = 0.0;
                for (int k = 0; k < kTaps; ++k) {
                    w[k] = value(static_cast<double>(k - kBefore) - frac, cut);
                    sum += w[k];
                }
                float* out = &h_[(static_cast<std::size_t>(c) * (kPhases + 1) + static_cast<std::size_t>(ph)) * kTaps];
                for (int k = 0; k < kTaps; ++k) out[k] = static_cast<float>(w[k] / sum);  // unity at DC
            }
        }
    }

    static double besselI0(double x) {
        double sum = 1.0, term = 1.0;
        const double q = x * x / 4.0;
        for (int k = 1; k < 64; ++k) {
            term *= q / (static_cast<double>(k) * k);
            sum += term;
            if (term < 1e-12 * sum) break;
        }
        return sum;
    }

    std::vector<float> h_;
};

}  // namespace chai
