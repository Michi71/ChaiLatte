// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Saturation: tanh with first-order antiderivative anti-aliasing (ADAA),
// used for the exciter (on the highs only), overdrive (symmetric, gentle)
// and distortion (asymmetric, harder, with pre-emphasis). Also the
// three-band EQ.
#pragma once

#include "chai/fx/common.h"

namespace chai::fx {

// tanh with ADAA: y = (F(x) - F(x1)) / (x - x1), F = log cosh
class SoftClip {
public:
    void clear() noexcept { x1_ = 0.0; }
    float process(float in) noexcept {
        const double x = in;
        double y;
        if (std::fabs(x - x1_) > 1e-5) y = (logcosh(x) - logcosh(x1_)) / (x - x1_);
        else y = std::tanh(0.5 * (x + x1_));
        x1_ = x;
        return static_cast<float>(y);
    }

private:
    static double logcosh(double x) {
        const double a = std::fabs(x);
        return a + std::log1p(std::exp(-2.0 * a)) - 0.69314718055994531;
    }
    double x1_ = 0.0;
};

class Drive {
public:
    enum class Kind { Exciter, Overdrive, Distortion };

    void prepare(double rate) {
        rate_ = rate;
        glide_ = 1.0 - std::exp(-1.0 / (0.02 * rate));
        clear();
    }
    void clear() noexcept {
        for (auto* c : {&cl_, &cr_}) c->clear();
        for (auto* b : {&pl_, &pr_, &tl_, &tr_, &dcl_, &dcr_}) b->clear();
        snap();
    }
    // Amount and level are where they were set, without the glide.
    void snap() noexcept { amount_ = amountTo_; level_ = levelTo_; }
    // amount 0..1, tone 0..1, level 0..1. Amount and level glide to a new
    // value (20 ms), so they can be moved while a sound passes.
    void configure(Kind k, double amount, double tone, double level) noexcept {
        kind_ = k;
        amountTo_ = std::clamp(amount, 0.0, 1.0);
        levelTo_ = std::clamp(level, 0.0, 1.0);
        switch (k) {
            case Kind::Exciter:
                pl_.set(Biquad::Type::Highpass, expo(static_cast<int>(tone * 99), 1500, 8000), 0.7071, 0, rate_);
                break;
            case Kind::Overdrive:
                pl_.set(Biquad::Type::Highpass, 40.0, 0.7071, 0, rate_);
                break;
            case Kind::Distortion:
                pl_.set(Biquad::Type::Peak, 900.0, 0.7, 8.0, rate_);  // pre-emphasis of the mids
                break;
        }
        pr_.copyCoefficients(pl_);
        tl_.set(Biquad::Type::Lowpass, kind_ == Kind::Exciter ? 18000.0 : expo(static_cast<int>(tone * 99), 1200, 14000),
                0.7071, 0, rate_);
        tr_.copyCoefficients(tl_);
        dcl_.set(Biquad::Type::Highpass, 20.0, 0.7071, 0, rate_);
        dcr_.copyCoefficients(dcl_);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        for (int i = 0; i < n; ++i) {
            amount_ += glide_ * (amountTo_ - amount_);
            level_ += glide_ * (levelTo_ - level_);
            outL[i] = one(inL[i], cl_, pl_, tl_, dcl_);
            outR[i] = one(inR[i], cr_, pr_, tr_, dcr_);
        }
    }

private:
    float one(float x, SoftClip& c, Biquad& pre, Biquad& tone, Biquad& dc) noexcept {
        switch (kind_) {
            case Kind::Exciter: {
                const float h = pre.process(x);
                const auto g = static_cast<float>(1.0 + 20.0 * amount_);
                const float sat = c.process(g * h) / g * 3.0f;
                return x + static_cast<float>(amount_) * tone.process(sat - h);
            }
            case Kind::Overdrive: {
                const auto g = static_cast<float>(std::pow(10.0, amount_ * 36.0 / 20.0));
                const float y = c.process(g * pre.process(x)) * static_cast<float>(0.3 + 0.7 * level_);
                return dc.process(tone.process(y));
            }
            case Kind::Distortion: {
                const auto g = static_cast<float>(std::pow(10.0, (6.0 + amount_ * 42.0) / 20.0));
                const float y = c.process(g * pre.process(x) + 0.25f) * static_cast<float>(0.25 + 0.6 * level_);
                return dc.process(tone.process(y));
            }
        }
        return x;
    }

    double rate_ = 48000.0, glide_ = 1.0, amount_ = 0.5, level_ = 0.7, amountTo_ = 0.5, levelTo_ = 0.7;
    Kind kind_ = Kind::Overdrive;
    SoftClip cl_, cr_;
    Biquad pl_, pr_, tl_, tr_, dcl_, dcr_;
};

class ThreeBandEq {
public:
    void prepare(double rate) { rate_ = rate; clear(); }
    void clear() noexcept {
        for (auto* b : {&l1_, &l2_, &l3_, &r1_, &r2_, &r3_}) b->clear();
        snap();
    }
    // The gains are where they were set, without the glide.
    void snap() noexcept {
        db_ = to_;
        count_ = 0;
        update();
    }
    // The gains glide to a new value (400 dB a second, in steps every 16
    // samples), so they can be moved while a sound passes.
    void configure(double lowDb, double midDb, double highDb, double midHz = 1500.0) noexcept {
        to_ = {lowDb, midDb, highDb};
        if (std::fabs(midHz - midHz_) > 1e-9) { midHz_ = midHz; update(); }
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        for (int i = 0; i < n; ++i) {
            if (--count_ <= 0) {
                count_ = kEvery;
                if (db_ != to_) {
                    const double step = 400.0 * kEvery / rate_;
                    for (std::size_t k = 0; k < 3; ++k) db_[k] += std::clamp(to_[k] - db_[k], -step, step);
                    update();
                }
            }
            outL[i] = l3_.process(l2_.process(l1_.process(inL[i])));
            outR[i] = r3_.process(r2_.process(r1_.process(inR[i])));
        }
    }

private:
    static constexpr int kEvery = 16;
    void update() noexcept {
        l1_.set(Biquad::Type::LowShelf, 200.0, 0.7071, db_[0], rate_);
        l2_.set(Biquad::Type::Peak, midHz_, 0.8, db_[1], rate_);
        l3_.set(Biquad::Type::HighShelf, 6000.0, 0.7071, db_[2], rate_);
        r1_.copyCoefficients(l1_); r2_.copyCoefficients(l2_); r3_.copyCoefficients(l3_);
    }

    double rate_ = 48000.0, midHz_ = 1500.0;
    std::array<double, 3> db_{}, to_{};
    int count_ = 0;
    Biquad l1_, l2_, l3_, r1_, r2_, r3_;
};

}  // namespace chai::fx
