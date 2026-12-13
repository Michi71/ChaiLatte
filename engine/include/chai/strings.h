// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The string machine at the heart of the Texture engine, in the way of the
// divide-down ensembles of the 1970s (not a copy of any one of them):
//
//  - DividerBank: twelve master oscillators, one per pitch class, run at the
//    top octave; every key reads its phase as the master divided by a power
//    of two. Keys of one pitch class are therefore phase-locked across the
//    octaves, and vibrato and pitch bend move the masters, i.e. every key
//    at once -- the "one big oscillator" feel of a string machine.
//  - Footages 16', 8', 4' of every key, as band-limited saw and square.
//  - Six registrations (Violin, Viola, Cello, Brass, Organ, Choir), each a
//    mix of footages into a fixed filter chain (high-pass, two peaks,
//    low-pass, or a formant bank for the choir). "Variation" morphs through
//    them in this order; between two neighbours both sound, weighted.
//  - StringPhaser: the slow four-stage phase shifter of the era, whose
//    depth, feedback and rate follow one knob.
//
// The filter frequencies are the project's own choice by ear; nothing is
// measured from or copied out of a product (docs/PROVENANCE.md).
#pragma once

#include <array>
#include <cmath>

#include "chai/dsp.h"
#include "chai/fx/common.h"

namespace chai {

class DividerBank {
public:
    static constexpr int kTopOctave = 10;   // the masters play notes 120..131
    static constexpr double kWrap = 4096.0;  // 2^12 cycles: room for 12 divisions

    void prepare(double rate) {
        rate_ = rate;
        c_.fill(0.0);
        Rng r(1234);
        for (auto& p : c_) p = r.unit() * kWrap;  // masters start apart, as free-running ones do
        set(0.0, 440.0);
    }

    // semis: bend + vibrato + fine tune, applied to all masters. drift: per
    // master offset in cents (a slight spread keeps unisons alive).
    void set(double semis, double a4, const std::array<float, 12>* driftCents = nullptr) noexcept {
        for (int pc = 0; pc < 12; ++pc) {
            const double d = driftCents ? (*driftCents)[static_cast<std::size_t>(pc)] / 100.0 : 0.0;
            inc_[static_cast<std::size_t>(pc)] = noteHz(kTopOctave * 12 + pc + semis + d, a4) / rate_;
        }
    }

    // Moves every master on by n samples.
    void advance(int n) noexcept {
        for (std::size_t i = 0; i < 12; ++i) {
            c_[i] += inc_[i] * n;
            c_[i] -= kWrap * std::floor(c_[i] / kWrap);
        }
    }

    // Division of a note (0 = top octave); footage -1 = 16', 0 = 8', +1 = 4'.
    static int division(int note, int footage) noexcept {
        int k = kTopOctave - note / 12 - footage;
        return std::clamp(k, 0, 12);
    }
    // Phase 0..1 of pitch class pc at division k, i samples after the last
    // advance(). The wrap (2^12 cycles) is a multiple of every division, so
    // reading past it within a block is exact.
    double phase(int pc, int k, int i = 0) const noexcept {
        const auto s = static_cast<std::size_t>(pc);
        const double x = std::ldexp(c_[s] + inc_[s] * i, -k);
        return x - std::floor(x);
    }
    // the master counter itself (0..kWrap), for a voice that runs its own
    double counter(int pc) const noexcept { return c_[static_cast<std::size_t>(pc)]; }
    double increment(int pc, int k) const noexcept { return std::ldexp(inc_[static_cast<std::size_t>(pc)], -k); }

private:
    double rate_ = 48000.0;
    std::array<double, 12> c_{}, inc_{};
};

// ---- registrations

struct Registration {
    const char* name;
    float saw[3];  // 16', 8', 4'
    float sq[3];
    float hp;                  // Hz
    float p1, g1, q1;          // peak 1: Hz, dB, Q
    float p2, g2, q2;          // peak 2
    float lp;                  // Hz
    bool formant;              // choir: three parallel band-passes instead of the peaks
    bool brass;                // per-key swell filter
    float gain;                // level match
};

inline const std::array<Registration, 6>& registrations() {
    static const std::array<Registration, 6> r{{
        {"Violin", {0.0f, 1.0f, 0.45f}, {0, 0, 0}, 190, 2600, 5.0f, 1.2f, 850, -3.0f, 1.0f, 7800, false, false, 1.0f},
        {"Viola", {0.35f, 1.0f, 0.15f}, {0, 0, 0}, 110, 1500, 4.0f, 1.0f, 420, 2.0f, 1.0f, 5200, false, false, 1.0f},
        {"Cello", {1.0f, 0.55f, 0.0f}, {0, 0, 0}, 50, 280, 4.0f, 1.0f, 1100, 2.0f, 1.2f, 3200, false, false, 1.1f},
        {"Brass", {0.45f, 1.0f, 0.2f}, {0, 0, 0}, 90, 1300, 5.0f, 0.9f, 3200, 2.0f, 1.0f, 6500, false, true, 1.1f},
        {"Organ", {0, 0, 0}, {0.6f, 1.0f, 0.7f}, 60, 900, -2.0f, 0.8f, 2500, 1.5f, 1.0f, 6500, false, false, 0.8f},
        {"Choir", {0.25f, 0.85f, 0.0f}, {0.0f, 0.3f, 0.0f}, 150, 0, 0, 0, 0, 0, 0, 5000, true, false, 6.0f},
    }};
    return r;
}

// Which registrations sound for a Variation 0..1 and how loud: at most two
// neighbours, equal-power weighted.
struct RegMix {
    int a = 0, b = 0;
    float wa = 1.0f, wb = 0.0f;
};
inline RegMix regMix(double variation) noexcept {
    const double x = std::clamp(variation, 0.0, 1.0) * 5.0;
    RegMix m;
    m.a = std::min(4, static_cast<int>(x));
    m.b = m.a + 1;
    const double t = x - m.a;
    m.wa = static_cast<float>(std::cos(t * kPi / 2));
    m.wb = static_cast<float>(std::sin(t * kPi / 2));
    return m;
}

// The fixed filter chain of one registration, for its summed bus.
class RegFilter {
public:
    void prepare(const Registration& r, double rate) {
        r_ = &r;
        using T = fx::Biquad::Type;
        hp_.set(T::Highpass, r.hp, 0.707, 0.0, rate);
        lp_.set(T::Lowpass, r.lp, 0.707, 0.0, rate);
        if (r.formant) {
            f_[0].set(T::Peak, 730, 5.0, 14.0, rate);   // "ah"
            f_[1].set(T::Peak, 1100, 5.0, 10.0, rate);
            f_[2].set(T::Peak, 2600, 6.0, 8.0, rate);
        } else {
            f_[0].set(T::Peak, r.p1, r.q1, r.g1, rate);
            f_[1].set(T::Peak, r.p2, r.q2, r.g2, rate);
        }
        clear();
    }
    void clear() noexcept {
        hp_.clear();
        lp_.clear();
        for (auto& f : f_) f.clear();
    }
    float process(float x) noexcept {
        x = hp_.process(x);
        if (r_->formant) {
            x = f_[2].process(f_[1].process(f_[0].process(x * 0.25f)));
        } else {
            x = f_[1].process(f_[0].process(x));
        }
        return lp_.process(x) * r_->gain;
    }

private:
    const Registration* r_ = nullptr;
    fx::Biquad hp_, lp_;
    std::array<fx::Biquad, 3> f_;
};

// Four first-order allpasses swept by a slow sine, with feedback; mixed
// with the dry signal. One knob: depth 0..1 sets sweep, feedback and rate.
class StringPhaser {
public:
    void prepare(double rate) {
        rate_ = rate;
        z_.fill(0.0f);
        fb_ = 0.0f;
        lfo_.reset();
    }
    void set(double depth) noexcept {
        depth_ = std::clamp(depth, 0.0, 1.0);
        lfo_.setRate(0.15 + 0.55 * depth_, rate_);
    }
    float process(float x) noexcept {
        if (depth_ <= 0.0) return x;
        const double m = lfo_.sine();
        lfo_.tick();
        const double fc = 600.0 * std::pow(5.0, depth_ * m);
        const double t = std::tan(kPi * std::min(fc, 0.45 * rate_) / rate_);
        const auto a = static_cast<float>((t - 1.0) / (t + 1.0));
        float y = x + static_cast<float>(0.65 * depth_) * fb_;
        for (auto& s : z_) {
            const float o = a * y + s;
            s = y - a * o;
            y = o;
        }
        fb_ = y;
        const auto wet = static_cast<float>(0.5 * std::min(1.0, depth_ * 3.0));
        return x * (1.0f - wet) + y * wet;
    }

private:
    double rate_ = 48000.0, depth_ = 0.0;
    std::array<float, 4> z_{};
    float fb_ = 0.0f;
    fx::Lfo lfo_;
};

}  // namespace chai
