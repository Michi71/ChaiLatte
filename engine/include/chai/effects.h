// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The effect section, laid out as the Crema manual describes its own (the
// algorithms are this project's, built from the blocks in fx/):
//
//   FX 1: 14 types -- Chorus 1-3, Flanger 1-3, Phaser 1-3, Tremolo, Drive
//         (five curves), Delay 1-3. Two knobs, Amount and Control, each
//         with a second ("Shift") function, Amount 2 and Control 2.
//   FX 2: a reverb (FDN) with shimmer: an octave-up pitch shifter in the
//         reverb's feedback, so that the tail climbs.
//
// Each part sends to FX 1, to FX 2 only, or directly to the output. Serial:
// FX 1 feeds FX 2. Parallel: the FX 1 bus goes to both side by side.
//
// Everything is allocated in prepare(); process() allocates nothing.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "chai/dsp.h"
#include "chai/fx/common.h"
#include "chai/fx/delay.h"
#include "chai/fx/modulation.h"
#include "chai/fx/reverb.h"
#include "chai/program.h"

namespace chai {

inline const std::array<const char*, kFx1Types>& fx1Names() {
    static const std::array<const char*, kFx1Types> n{"Chorus 1",  "Chorus 2",  "Chorus 3", "Flanger 1", "Flanger 2",
                                                      "Flanger 3", "Phaser 1",  "Phaser 2", "Phaser 3",  "Tremolo",
                                                      "Drive",     "Delay 1",   "Delay 2",  "Delay 3"};
    return n;
}
inline const std::array<const char*, 5>& driveCurves() {
    static const std::array<const char*, 5> n{"PNP", "Tube", "PickUp", "Diode", "Crunch"};
    return n;
}
// What the four knobs mean for a type (for the panel).
struct Fx1Labels {
    const char *amount, *control, *amount2, *control2;
};
inline Fx1Labels fx1Labels(Fx1Type t) {
    switch (t) {
        case Fx1Type::Tremolo: return {"Depth", "Speed", "Slew", "Shape"};
        case Fx1Type::Drive: return {"Mix", "Drive", "Gain", "Curve"};
        case Fx1Type::Delay1:
        case Fx1Type::Delay2:
        case Fx1Type::Delay3: return {"Mix", "Feedback", "Time", "Damping"};
        case Fx1Type::Phaser1:
        case Fx1Type::Phaser2:
        case Fx1Type::Phaser3:
        case Fx1Type::Flanger1:
        case Fx1Type::Flanger2:
        case Fx1Type::Flanger3:
        case Fx1Type::Chorus1:
        case Fx1Type::Chorus2:
        case Fx1Type::Chorus3: break;
    }
    return {"Mix", "Speed", "Depth", "Feedback"};
}

// A phaser with 4, 6 or 8 first-order allpass stages.
class MultiPhaser {
public:
    void prepare(double rate) {
        rate_ = rate;
        clear();
    }
    void clear() noexcept {
        zl_.fill(0.0f);
        zr_.fill(0.0f);
        fl_ = fr_ = 0.0f;
        lfo_.reset();
    }
    void configure(int stages, double hz, double depth, double feedback, double centre) noexcept {
        stages_ = std::clamp(stages, 2, 8);
        lfo_.setRate(hz, rate_);
        depth_ = std::clamp(depth, 0.0, 1.0);
        fb_ = static_cast<float>(std::clamp(feedback, -0.95, 0.95));
        centre_ = centre;
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        for (int i = 0; i < n; ++i) {
            const double ml = lfo_.sine(), mr = lfo_.sine(0.25);
            lfo_.tick();
            outL[i] = stage(zl_, fl_, inL[i], ml);
            outR[i] = stage(zr_, fr_, inR[i], mr);
        }
    }

private:
    float stage(std::array<float, 8>& z, float& fb, float x, double m) noexcept {
        const double fc = std::min(centre_ * std::pow(6.0, depth_ * m), 0.45 * rate_);
        const double t = std::tan(kPi * fc / rate_);
        const auto a = static_cast<float>((t - 1.0) / (t + 1.0));
        float y = x + fb_ * fb;
        for (int k = 0; k < stages_; ++k) {
            float& s = z[static_cast<std::size_t>(k)];
            const float o = a * y + s;
            s = y - a * o;
            y = o;
        }
        fb = y;
        return y;
    }
    double rate_ = 48000.0, depth_ = 0.5, centre_ = 800.0;
    int stages_ = 4;
    float fb_ = 0.0f, fl_ = 0.0f, fr_ = 0.0f;
    std::array<float, 8> zl_{}, zr_{};
    fx::Lfo lfo_;
};

// Octave-up pitch shifter: two taps sliding through a 60 ms window, faded
// with a sine window so that one is always mid-way.
class OctaveUp {
public:
    void prepare(double rate) {
        w_ = 0.06 * rate;
        line_.prepare(static_cast<int>(w_) + 8);
        line_.clear();
        p_ = 0.0;
    }
    float process(float x) noexcept {
        line_.push(x);
        p_ += 1.0 / w_;
        if (p_ >= 1.0) p_ -= 1.0;
        double q = p_ + 0.5;
        if (q >= 1.0) q -= 1.0;
        // delay falls by one sample per sample: twice the speed, an octave up
        const float a = line_.read(1.0 + w_ * (1.0 - p_)) * static_cast<float>(std::sin(kPi * p_));
        const float b = line_.read(1.0 + w_ * (1.0 - q)) * static_cast<float>(std::sin(kPi * q));
        return a + b;
    }

private:
    fx::DelayLine line_;
    double w_ = 2880.0, p_ = 0.0;
};

class Effects {
public:
    void prepare(double rate, int maxBlock) {
        rate_ = rate;
        chorus_.prepare(rate);
        phaser_.prepare(rate);
        delay_.prepare(rate);
        reverb_.prepare(rate);
        shiftL_.prepare(rate);
        shiftR_.prepare(rate);
        const auto n = static_cast<std::size_t>(maxBlock);
        for (auto* b : {&al_, &ar_, &bl_, &br_, &wl_, &wr_}) b->assign(n, 0.0f);
        trem_.reset();
        driveToneL_.clear();
        driveToneR_.clear();
        shimmerL_ = shimmerR_ = 0.0f;
        lastType_ = -1;
    }

    void set(const FxParams& p) noexcept {
        const int t = static_cast<int>(p.fx1);
        if (t != lastType_) {
            chorus_.clear();
            phaser_.clear();
            delay_.clear();
            lastType_ = t;
        }
        p_ = p;
        configure();
    }

    // fx1 / fx2: the send buses (stereo, read and overwritten); out: added to.
    void process(float* fx1L, float* fx1R, float* fx2L, float* fx2R, float* outL, float* outR, int n) noexcept {
        // FX 1
        if (p_.fx1On) runFx1(fx1L, fx1R, n);
        if (p_.parallel) {
            for (int i = 0; i < n; ++i) {
                outL[i] += fx1L[i];
                outR[i] += fx1R[i];
            }
        } else {
            for (int i = 0; i < n; ++i) {
                fx2L[i] += fx1L[i];
                fx2R[i] += fx1R[i];
            }
        }
        // FX 2
        if (p_.fx2On) runFx2(fx2L, fx2R, n);
        for (int i = 0; i < n; ++i) {
            outL[i] += fx2L[i];
            outR[i] += fx2R[i];
        }
    }

private:
    void configure() noexcept {
        const double c = p_.fx1Control, a2 = p_.fx1Amount2, c2 = p_.fx1Control2;
        const double speed = 0.05 * std::pow(160.0, c);  // 0.05 .. 8 Hz
        fx::Chorus::Spec s;
        switch (p_.fx1) {
            case Fx1Type::Chorus1: s = {speed, 0.007, 0.0005 + 0.006 * a2, 0.7 * c2, 1, true}; break;
            case Fx1Type::Chorus2: s = {speed, 0.012, 0.001 + 0.008 * a2, 0.6 * c2, 2, true}; break;
            case Fx1Type::Chorus3: s = {speed * 0.7, 0.009, 0.001 + 0.006 * a2, 0.5 * c2, 3, true}; break;
            case Fx1Type::Flanger1: s = {speed * 0.5, 0.001, 0.0002 + 0.003 * a2, 1.8 * c2 - 0.9, 1, true}; break;
            case Fx1Type::Flanger2: s = {speed * 0.5, 0.0025, 0.0005 + 0.004 * a2, 1.8 * c2 - 0.9, 1, false}; break;
            case Fx1Type::Flanger3: s = {speed * 0.3, 0.0005, 0.0002 + 0.0018 * a2, 0.92 * c2, 2, true}; break;
            case Fx1Type::Phaser1: phaser_.configure(4, speed, a2, 0.9 * c2, 700.0); break;
            case Fx1Type::Phaser2: phaser_.configure(6, speed, a2, 0.9 * c2, 1000.0); break;
            case Fx1Type::Phaser3: phaser_.configure(8, speed * 0.5, a2, -0.9 * c2, 500.0); break;
            case Fx1Type::Tremolo:
                trem_.setRate(0.2 * std::pow(60.0, c), rate_);
                trem_.setWave(static_cast<LfoWave>(std::clamp(static_cast<int>(c2 * 4.999), 0, 4)));
                trem_.setSlew(a2);
                break;
            case Fx1Type::Drive:
                driveToneL_.setLowpass(2500.0 + 10000.0 * (1.0 - 0.6 * c), rate_);
                driveToneR_.setLowpass(2500.0 + 10000.0 * (1.0 - 0.6 * c), rate_);
                break;
            case Fx1Type::Delay1:
            case Fx1Type::Delay2:
            case Fx1Type::Delay3: {
                const double t = 0.01 + 1.49 * a2 * a2;
                const bool cross = p_.fx1 == Fx1Type::Delay3;
                const double tr = p_.fx1 == Fx1Type::Delay2 ? t * 0.75 : t;
                delay_.configure(t, tr, 0.95 * c, 16000.0 * std::pow(0.06, c2), cross, cross);
                break;
            }
        }
        if (p_.fx1 <= Fx1Type::Flanger3) chorus_.configure(s);

        fx::Fdn::Spec r;
        r.t60 = 0.4 * std::pow(30.0, p_.fx2Decay);
        r.size = 0.6 + 0.9 * p_.fx2Decay;
        r.damping = 1800.0 * std::pow(8.0, p_.fx2Tone);
        r.preDelay = 0.015;
        r.diffusion = 0.7;
        r.modDepth = 0.0004;
        r.lowCut = 90.0;
        reverb_.configure(r);
    }

    void runFx1(float* l, float* r, int n) noexcept {
        const auto mix = static_cast<float>(p_.fx1Amount);
        float* wl = wl_.data();
        float* wr = wr_.data();
        switch (p_.fx1) {
            case Fx1Type::Chorus1:
            case Fx1Type::Chorus2:
            case Fx1Type::Chorus3:
            case Fx1Type::Flanger1:
            case Fx1Type::Flanger2:
            case Fx1Type::Flanger3: chorus_.process(l, r, wl, wr, n); break;
            case Fx1Type::Phaser1:
            case Fx1Type::Phaser2:
            case Fx1Type::Phaser3: phaser_.process(l, r, wl, wr, n); break;
            case Fx1Type::Delay1:
            case Fx1Type::Delay2:
            case Fx1Type::Delay3: delay_.process(l, r, wl, wr, n); break;
            case Fx1Type::Tremolo: {
                // amount = depth (no dry / wet); left and right in opposition
                for (int i = 0; i < n; ++i) {
                    const float m = trem_.advance(1);
                    l[i] *= 1.0f - mix * 0.5f * (1.0f + m);
                    r[i] *= 1.0f - mix * 0.5f * (1.0f - m);
                }
                return;
            }
            case Fx1Type::Drive: {
                const double k = 1.0 + 30.0 * p_.fx1Control * p_.fx1Control;
                const int curve = std::clamp(static_cast<int>(p_.fx1Control2 * 4.999), 0, 4);
                const auto gain = static_cast<float>(0.25 + 1.5 * p_.fx1Amount2);
                for (int i = 0; i < n; ++i) {
                    wl[i] = driveToneL_.lp(shape(curve, l[i] * k)) * gain;
                    wr[i] = driveToneR_.lp(shape(curve, r[i] * k)) * gain;
                }
                break;
            }
        }
        for (int i = 0; i < n; ++i) {
            l[i] += mix * (wl[i] - l[i]);
            r[i] += mix * (wr[i] - r[i]);
        }
    }

    static float shape(int curve, double x) noexcept {
        switch (curve) {
            case 0: return static_cast<float>(x >= 0 ? 1.0 - std::exp(-x) : -0.6 * (1.0 - std::exp(1.6 * x)));  // PNP
            case 1: return static_cast<float>(std::tanh(x + 0.25) - std::tanh(0.25));                         // Tube
            case 2: return static_cast<float>(std::tanh(x + 0.35 * x * x));                                    // PickUp
            case 3: return static_cast<float>(x >= 0 ? std::tanh(x) : 0.3 * std::tanh(3.0 * x));                // Diode
            default: return static_cast<float>(std::sin(std::clamp(x, -12.0, 12.0) * 0.9));                    // Crunch
        }
    }

    void runFx2(float* l, float* r, int n) noexcept {
        float* wl = wl_.data();
        float* wr = wr_.data();
        const auto sh = static_cast<float>(0.6 * p_.fx2Shimmer);
        // in chunks of 32, so the shimmer feedback is never more than 32 samples late
        for (int s = 0; s < n; s += 32) {
            const int m = std::min(32, n - s);
            for (int i = 0; i < m; ++i) {
                al_[static_cast<std::size_t>(i)] = l[s + i] + shimmerL_;
                ar_[static_cast<std::size_t>(i)] = r[s + i] + shimmerR_;
            }
            reverb_.process(al_.data(), ar_.data(), wl + s, wr + s, m);
            if (sh > 0.0f) {
                for (int i = 0; i < m; ++i) {
                    shimmerL_ = sh * shiftL_.process(wl[s + i]);
                    shimmerR_ = sh * shiftR_.process(wr[s + i]);
                }
            } else {
                shimmerL_ = shimmerR_ = 0.0f;
            }
        }
        const auto mix = static_cast<float>(p_.fx2Mix);
        for (int i = 0; i < n; ++i) {
            l[i] = l[i] * (1.0f - 0.5f * mix) + wl[i] * mix * 1.4f;
            r[i] = r[i] * (1.0f - 0.5f * mix) + wr[i] * mix * 1.4f;
        }
    }

    double rate_ = 48000.0;
    FxParams p_;
    int lastType_ = -1;
    fx::Chorus chorus_;
    MultiPhaser phaser_;
    fx::StereoDelay delay_;
    ModLfo trem_;
    fx::OnePole driveToneL_, driveToneR_;
    fx::Fdn reverb_;
    OctaveUp shiftL_, shiftR_;
    float shimmerL_ = 0.0f, shimmerR_ = 0.0f;
    std::vector<float> al_, ar_, bl_, br_, wl_, wr_;
};

}  // namespace chai
