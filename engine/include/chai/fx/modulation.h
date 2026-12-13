// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Modulation effects: chorus / ensemble / flanger (modulated delay taps),
// phaser (six swept first-order allpasses with feedback), tremolo and
// auto-pan.
#pragma once

#include <array>

#include "chai/fx/common.h"

namespace chai::fx {

class Chorus {
public:
    // voices: taps per side (1 = chorus, 3 = ensemble); stereo: quadrature
    struct Spec {
        double rate = 0.8;       // Hz
        double baseDelay = 0.007; // s
        double depth = 0.003;    // s
        double feedback = 0.0;   // -0.95 .. 0.95 (flanger)
        int voices = 1;
        bool stereo = true;
    };

    void prepare(double rate) {
        rate_ = rate;
        l_.prepare(static_cast<int>(0.05 * rate));
        r_.prepare(static_cast<int>(0.05 * rate));
        clear();
    }
    void clear() noexcept { l_.clear(); r_.clear(); fbl_ = fbr_ = 0.0f; lfo_.reset(); }
    void configure(const Spec& s) noexcept {
        s_ = s;
        lfo_.setRate(s.rate, rate_);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        const double base = s_.baseDelay * rate_, depth = s_.depth * rate_;
        const int v = std::clamp(s_.voices, 1, 3);
        const auto fb = static_cast<float>(std::clamp(s_.feedback, -0.95, 0.95));
        for (int i = 0; i < n; ++i) {
            l_.push(inL[i] + fb * fbl_);
            r_.push(inR[i] + fb * fbr_);
            float yl = 0, yr = 0;
            for (int k = 0; k < v; ++k) {
                const double off = static_cast<double>(k) / v;
                const double ml = lfo_.triangle(off);
                const double mr = s_.stereo ? lfo_.triangle(off + 0.25) : ml;
                yl += l_.read(base + depth * 0.5 * (1.0 + ml));
                yr += r_.read(base + depth * 0.5 * (1.0 + mr));
            }
            lfo_.tick();
            yl /= static_cast<float>(v);
            yr /= static_cast<float>(v);
            fbl_ = yl;
            fbr_ = yr;
            outL[i] = yl;
            outR[i] = yr;
        }
    }

private:
    double rate_ = 48000.0;
    Spec s_;
    DelayLine l_, r_;
    Lfo lfo_;
    float fbl_ = 0, fbr_ = 0;
};

class Phaser {
public:
    void prepare(double rate) { rate_ = rate; clear(); }
    void clear() noexcept { zl_.fill(0); zr_.fill(0); fl_ = fr_ = 0; lfo_.reset(); }
    void configure(double rateHz, double depth, double feedback, bool stereo) noexcept {
        lfo_.setRate(rateHz, rate_);
        depth_ = std::clamp(depth, 0.0, 1.0);
        fb_ = static_cast<float>(std::clamp(feedback, -0.9, 0.9));
        stereo_ = stereo;
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        for (int i = 0; i < n; ++i) {
            const double ml = lfo_.sine();
            const double mr = stereo_ ? lfo_.sine(0.5) : ml;
            lfo_.tick();
            outL[i] = stage(zl_, fl_, inL[i], ml);
            outR[i] = stage(zr_, fr_, inR[i], mr);
        }
    }

private:
    float stage(std::array<float, 6>& z, float& fbState, float x, double m) noexcept {
        // sweep 200 Hz .. 4 kHz exponentially around the centre
        const double fc = 900.0 * std::pow(4.5, depth_ * m);
        const double t = std::tan(kPi * fc / rate_);
        const auto a = static_cast<float>((t - 1.0) / (t + 1.0));
        float y = x + fb_ * fbState;
        for (auto& s : z) {  // first-order allpass, direct form
            const float o = a * y + s;
            s = y - a * o;
            y = o;
        }
        fbState = y;
        return y;
    }

    double rate_ = 48000.0, depth_ = 0.5;
    float fb_ = 0.0f, fl_ = 0, fr_ = 0;
    bool stereo_ = false;
    std::array<float, 6> zl_{}, zr_{};
    Lfo lfo_;
};

class Tremolo {
public:
    void prepare(double rate) { rate_ = rate; clear(); }
    void clear() noexcept { lfo_.reset(); }
    // shape 0 = sine .. 1 = nearly square; pan: left/right in opposition
    void configure(double rateHz, double depth, double shape, bool pan) noexcept {
        lfo_.setRate(rateHz, rate_);
        depth_ = std::clamp(depth, 0.0, 1.0);
        shape_ = std::clamp(shape, 0.0, 1.0);
        pan_ = pan;
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        const double drive = 1.0 + 12.0 * shape_;
        const double norm = std::tanh(drive);
        for (int i = 0; i < n; ++i) {
            const double m = std::tanh(drive * lfo_.sine()) / norm;  // -1..1
            lfo_.tick();
            const auto gl = static_cast<float>(1.0 - depth_ * 0.5 * (1.0 + m));
            const auto gr = static_cast<float>(1.0 - depth_ * 0.5 * (1.0 + (pan_ ? -m : m)));
            outL[i] = inL[i] * gl;
            outR[i] = inR[i] * gr;
        }
    }

private:
    double rate_ = 48000.0, depth_ = 0.5, shape_ = 0.0;
    bool pan_ = false;
    Lfo lfo_;
};

}  // namespace chai::fx
