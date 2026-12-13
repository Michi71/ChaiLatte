// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Reverbs:
//  - Fdn: pre-delay, four input allpass diffusers, an 8-line feedback delay
//    network with a Hadamard mixing matrix, per-line damping and gains set
//    from the decay time (T60), slow modulation of two lines against
//    metallic ringing (more of it for the "ensemble" types).
//  - EarlyRef: a multi-tap delay; the tap pattern (generated from a fixed
//    seed per type) gives hall, room, gated and reverse characters.
#pragma once

#include <array>

#include "chai/fx/common.h"

namespace chai::fx {

class Fdn {
public:
    struct Spec {
        double t60 = 2.0;        // seconds
        double preDelay = 0.02;  // seconds
        double damping = 6000;   // Hz, low-pass in the loop
        double size = 1.0;       // 0.3 .. 1.6, scales the line lengths
        double diffusion = 0.7;  // input allpass gain
        double modDepth = 0.0003; // seconds
        double lowCut = 80.0;    // Hz, on the input
    };

    static constexpr double kMaxSize = 1.6;

    void prepare(double rate) {
        rate_ = rate;
        pre_.prepare(static_cast<int>(0.25 * rate));
        for (std::size_t i = 0; i < 4; ++i) ap_[i].prepare(static_cast<int>(kAp[i] * 0.001 * rate * kMaxSize) + 4);
        for (std::size_t i = 0; i < 8; ++i) line_[i].prepare(static_cast<int>((kLine[i] * kMaxSize + 2.0) * 0.001 * rate) + 8);
        lfo_.setRate(0.37, rate);
        clear();
    }

    void clear() noexcept {
        pre_.clear();
        for (auto& a : ap_) a.clear();
        for (auto& l : line_) l.clear();
        for (auto& d : damp_) d.clear();
        lowCut_.clear();
    }

    void configure(const Spec& s) noexcept {
        spec_ = s;
        const double size = std::clamp(s.size, 0.3, kMaxSize);
        for (std::size_t i = 0; i < 8; ++i) {
            len_[i] = kLine[i] * size * 0.001 * rate_;
            gain_[i] = static_cast<float>(std::pow(10.0, -3.0 * len_[i] / (std::max(0.05, s.t60) * rate_)));
            damp_[i].setLowpass(s.damping, rate_);
        }
        for (std::size_t i = 0; i < 4; ++i) apLen_[i] = std::max(1, static_cast<int>(kAp[i] * size * 0.001 * rate_));
        preLen_ = std::clamp(static_cast<int>(s.preDelay * rate_), 1, pre_.capacity());
        mod_ = s.modDepth * rate_;
        lowCut_.setLowpass(s.lowCut, rate_);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        const auto g = static_cast<float>(spec_.diffusion);
        for (int i = 0; i < n; ++i) {
            pre_.push(0.5f * (inL[i] + inR[i]));
            float x = lowCut_.hp(pre_.tap(preLen_));
            for (std::size_t k = 0; k < 4; ++k) x = ap_[k].process(x, apLen_[k], g);

            std::array<float, 8> v{};
            const double m = lfo_.sine();
            lfo_.tick();
            for (std::size_t k = 0; k < 8; ++k) {
                double d = len_[k];
                if (k == 1) d += mod_ * m;
                if (k == 6) d -= mod_ * m;
                if (k == 3) d += 0.6 * mod_ * lfo_.sine(0.25);
                v[k] = damp_[k].lp(line_[k].read(d)) * gain_[k];
            }
            // outputs before mixing
            const float l = v[0] - v[2] + v[4] - v[6] + 0.5f * (v[1] + v[5]);
            const float r = v[1] - v[3] + v[5] - v[7] + 0.5f * (v[2] - v[4]);
            hadamard(v);
            for (std::size_t k = 0; k < 8; ++k) line_[k].push(v[k] + ((k & 1) ? -x : x));
            outL[i] = 0.35f * l;
            outR[i] = 0.35f * r;
        }
    }

private:
    static void hadamard(std::array<float, 8>& v) noexcept {
        for (std::size_t h = 1; h < 8; h <<= 1)
            for (std::size_t i = 0; i < 8; i += 2 * h)
                for (std::size_t j = i; j < i + h; ++j) {
                    const float a = v[j], b = v[j + h];
                    v[j] = a + b;
                    v[j + h] = a - b;
                }
        for (auto& x : v) x *= 0.35355339f;  // 1/sqrt(8): energy preserving
    }

    // ms at size 1: mutually prime-ish lengths
    static constexpr std::array<double, 8> kLine{29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1};
    static constexpr std::array<double, 4> kAp{4.77, 3.59, 12.73, 9.30};

    double rate_ = 48000.0;
    Spec spec_;
    DelayLine pre_;
    std::array<Allpass, 4> ap_;
    std::array<int, 4> apLen_{};
    std::array<DelayLine, 8> line_;
    std::array<double, 8> len_{};
    std::array<float, 8> gain_{};
    std::array<OnePole, 8> damp_;
    OnePole lowCut_;
    Lfo lfo_;
    int preLen_ = 1;
    double mod_ = 0.0;
};

class EarlyRef {
public:
    enum class Pattern { Hall, Room, Gated, Reverse };
    static constexpr int kTaps = 24;

    void prepare(double rate) {
        rate_ = rate;
        line_.prepare(static_cast<int>(0.6 * rate));
        fadeStep_ = static_cast<float>(1.0 / (0.015 * rate));
        clear();
    }
    void clear() noexcept { line_.clear(); dl_.clear(); dr_.clear(); snap(); }
    // The taps are where they were set, without the crossfade.
    void snap() noexcept {
        tap_ = want_;
        fade_ = 1.0f;
    }

    // length: seconds the pattern spans; preDelay seconds; damping Hz. Taps
    // that move are crossfaded to (15 ms a move), so the length can be
    // changed while a sound passes.
    void configure(Pattern p, double length, double preDelay, double damping) noexcept {
        std::uint32_t seed = 0x1234567u + static_cast<std::uint32_t>(p) * 7919u;
        auto rnd = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return (seed >> 8) / static_cast<double>(1u << 24);
        };
        const int maxTap = line_.capacity() - 1;
        for (int k = 0; k < kTaps; ++k) {
            const double pos = (k + 0.2 + 0.6 * rnd()) / kTaps;  // 0..1, jittered
            double t = 0.0;
            double g = 0.0;
            switch (p) {
                case Pattern::Hall: t = pos * pos; g = std::pow(1.0 - pos, 1.5); break;
                case Pattern::Room: t = pos; g = std::exp(-3.0 * pos); break;
                case Pattern::Gated: t = pos; g = 0.8; break;
                case Pattern::Reverse: t = pos; g = 0.15 + 0.85 * pos; break;
            }
            want_[static_cast<std::size_t>(k)] = std::clamp(static_cast<int>((preDelay + t * length) * rate_), 1, maxTap);
            const double sign = rnd() < 0.5 ? -1.0 : 1.0;
            const bool left = (k % 2) == 0;
            gl_[static_cast<std::size_t>(k)] = static_cast<float>(left ? g * sign : 0.35 * g * sign);
            gr_[static_cast<std::size_t>(k)] = static_cast<float>(left ? 0.35 * g * sign : g * sign);
        }
        double norm = 0;
        for (int k = 0; k < kTaps; ++k) norm += gl_[static_cast<std::size_t>(k)] * gl_[static_cast<std::size_t>(k)];
        norm = 0.8 / std::sqrt(std::max(norm, 1e-9));
        for (int k = 0; k < kTaps; ++k) {
            gl_[static_cast<std::size_t>(k)] *= static_cast<float>(norm);
            gr_[static_cast<std::size_t>(k)] *= static_cast<float>(norm);
        }
        dl_.setLowpass(damping, rate_);
        dr_.setLowpass(damping, rate_);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        for (int i = 0; i < n; ++i) {
            line_.push(0.5f * (inL[i] + inR[i]));
            if (fade_ >= 1.0f && tap_ != want_) {  // the next move
                next_ = want_;
                fade_ = 0.0f;
            }
            float l = 0, r = 0;
            for (std::size_t k = 0; k < kTaps; ++k) {
                const float x = line_.tap(tap_[k]);
                l += gl_[k] * x;
                r += gr_[k] * x;
            }
            if (fade_ < 1.0f) {
                float nl = 0, nr = 0;
                for (std::size_t k = 0; k < kTaps; ++k) {
                    const float x = line_.tap(next_[k]);
                    nl += gl_[k] * x;
                    nr += gr_[k] * x;
                }
                fade_ = std::min(1.0f, fade_ + fadeStep_);
                l += fade_ * (nl - l);
                r += fade_ * (nr - r);
                if (fade_ >= 1.0f) tap_ = next_;
            }
            outL[i] = dl_.lp(l);
            outR[i] = dr_.lp(r);
        }
    }

private:
    double rate_ = 48000.0;
    DelayLine line_;
    std::array<int, kTaps> tap_{}, next_{}, want_{};  // sounding, faded to, set
    float fade_ = 1.0f, fadeStep_ = 1.0f;
    std::array<float, kTaps> gl_{}, gr_{};
    OnePole dl_, dr_;
};

}  // namespace chai::fx
