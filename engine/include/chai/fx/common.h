// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Building blocks of the effects: delay lines with fractional reads, RBJ
// biquads, a one-pole smoother and a sine/triangle LFO. Buffers are sized in
// prepare(); nothing allocates while processing.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace chai::fx {

constexpr double kPi = 3.14159265358979323846;

class DelayLine {
public:
    void prepare(int maxSamples) {
        int n = 1;
        while (n < maxSamples + 4) n <<= 1;
        buf_.assign(static_cast<std::size_t>(n), 0.0f);
        mask_ = n - 1;
        w_ = 0;
    }
    void clear() noexcept { std::fill(buf_.begin(), buf_.end(), 0.0f); }
    void push(float x) noexcept {
        buf_[static_cast<std::size_t>(w_)] = x;
        w_ = (w_ + 1) & mask_;
    }
    // d >= 1: the sample written d pushes ago (d = 1 is the newest)
    float tap(int d) const noexcept { return buf_[static_cast<std::size_t>((w_ - d) & mask_)]; }
    // fractional, cubic Hermite (for modulated delays)
    float read(double d) const noexcept {
        d = std::max(1.0, d);
        const int i = static_cast<int>(d);
        const float f = static_cast<float>(d - i);
        const float xm1 = tap(i - 1 < 1 ? 1 : i - 1), x0 = tap(i), x1 = tap(i + 1), x2 = tap(i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    int capacity() const noexcept { return mask_ - 3; }

private:
    std::vector<float> buf_;
    int mask_ = 0, w_ = 0;
};

// Schroeder allpass around a delay line (diffusion).
class Allpass {
public:
    void prepare(int maxSamples) { d_.prepare(maxSamples); }
    void clear() noexcept { d_.clear(); }
    float process(float x, int delay, float g) noexcept {
        const float v = d_.tap(delay);
        const float w = x + g * v;
        d_.push(w);
        return v - g * w;
    }

private:
    DelayLine d_;
};

class OnePole {
public:
    void setLowpass(double hz, double rate) noexcept {
        a_ = static_cast<float>(std::exp(-2.0 * kPi * std::clamp(hz, 1.0, 0.49 * rate) / rate));
    }
    void clear() noexcept { z_ = 0.0f; }
    float lp(float x) noexcept { return z_ = (1.0f - a_) * x + a_ * z_; }
    float hp(float x) noexcept { return x - lp(x); }

private:
    float a_ = 0.0f, z_ = 0.0f;
};

// Follows a target value with a time constant (parameter smoothing).
class Smooth {
public:
    void setTime(double seconds, double rate) noexcept {
        k_ = static_cast<float>(1.0 - std::exp(-1.0 / std::max(1.0, seconds * rate)));
    }
    void jump(float v) noexcept { v_ = t_ = v; }
    void target(float v) noexcept { t_ = v; }
    float next() noexcept { return v_ += k_ * (t_ - v_); }
    float value() const noexcept { return v_; }

private:
    float k_ = 1.0f, v_ = 0.0f, t_ = 0.0f;
};

class Biquad {
public:
    enum class Type { LowShelf, HighShelf, Peak, Lowpass, Highpass };
    // RBJ audio-EQ cookbook
    void set(Type t, double hz, double q, double gainDb, double rate) noexcept {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * std::clamp(hz, 10.0, 0.49 * rate) / rate;
        const double cw = std::cos(w), sw = std::sin(w), alpha = sw / (2.0 * q);
        double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
        switch (t) {
            case Type::Peak:
                b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
                a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
                break;
            case Type::LowShelf: {
                const double s = 2 * std::sqrt(A) * alpha;
                b0 = A * ((A + 1) - (A - 1) * cw + s); b1 = 2 * A * ((A - 1) - (A + 1) * cw);
                b2 = A * ((A + 1) - (A - 1) * cw - s); a0 = (A + 1) + (A - 1) * cw + s;
                a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - s;
                break;
            }
            case Type::HighShelf: {
                const double s = 2 * std::sqrt(A) * alpha;
                b0 = A * ((A + 1) + (A - 1) * cw + s); b1 = -2 * A * ((A - 1) + (A + 1) * cw);
                b2 = A * ((A + 1) + (A - 1) * cw - s); a0 = (A + 1) - (A - 1) * cw + s;
                a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - s;
                break;
            }
            case Type::Lowpass:
                b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
                break;
            case Type::Highpass:
                b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
                break;
        }
        b0_ = static_cast<float>(b0 / a0); b1_ = static_cast<float>(b1 / a0); b2_ = static_cast<float>(b2 / a0);
        a1_ = static_cast<float>(a1 / a0); a2_ = static_cast<float>(a2 / a0);
    }
    void clear() noexcept { z1_ = z2_ = 0.0f; }
    // coefficients only, the state stays (for the second channel)
    void copyCoefficients(const Biquad& o) noexcept {
        b0_ = o.b0_; b1_ = o.b1_; b2_ = o.b2_; a1_ = o.a1_; a2_ = o.a2_;
    }
    float process(float x) noexcept {  // transposed direct form II
        const float y = b0_ * x + z1_;
        z1_ = b1_ * x - a1_ * y + z2_;
        z2_ = b2_ * x - a2_ * y;
        return y;
    }

private:
    float b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
};

class Lfo {
public:
    void reset(double phase = 0.0) noexcept { p_ = phase; }
    void setRate(double hz, double rate) noexcept { inc_ = hz / rate; }
    // advances one sample; sine -1..1 at an offset (fraction of a cycle)
    double sine(double offset = 0.0) const noexcept { return std::sin(2.0 * kPi * (p_ + offset)); }
    double triangle(double offset = 0.0) const noexcept {
        double x = p_ + offset;
        x -= std::floor(x);
        return x < 0.5 ? 4.0 * x - 1.0 : 3.0 - 4.0 * x;
    }
    void tick() noexcept {
        p_ += inc_;
        if (p_ >= 1.0) p_ -= 1.0;
    }

private:
    double p_ = 0.0, inc_ = 0.0;
};

// 0..99 knob to a range, linear or exponential
inline double lin(int k, double lo, double hi) { return lo + (hi - lo) * std::clamp(k, 0, 99) / 99.0; }
inline double expo(int k, double lo, double hi) { return lo * std::pow(hi / lo, std::clamp(k, 0, 99) / 99.0); }

}  // namespace chai::fx
