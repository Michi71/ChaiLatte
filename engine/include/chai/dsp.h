// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Small building blocks shared by the engines: knob curves, band-limited
// step corrections (polyBLEP), the ADSR envelope, the modulation LFO with
// five shapes and slew, and a zero-delay-feedback state-variable filter.
// Everything here is the project's own; formulas are noted in
// docs/PROVENANCE.md.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace chai {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

// ---- knob curves (0..1 in)

// Envelope times: 1 ms .. 20 s, exponential (0.5 -> about 140 ms).
inline double envSeconds(double k) noexcept { return 0.001 * std::pow(20000.0, std::clamp(k, 0.0, 1.0)); }
// LFO rates: 0.05 .. 40 Hz, exponential (the range the Crema manual gives).
inline double lfoHz(double k) noexcept { return 0.05 * std::pow(800.0, std::clamp(k, 0.0, 1.0)); }
// Glide: 0 .. 5 s, quadratic (fine at short times).
inline double glideSeconds(double k) noexcept {
    k = std::clamp(k, 0.0, 1.0);
    return 5.0 * k * k;
}
inline double noteHz(double note, double a4 = 440.0) noexcept { return a4 * std::exp2((note - 69.0) / 12.0); }

// ---- polyBLEP: the residual of a band-limited unit step, for a phase t in
// [0, 1) that just passed (t < dt) or is about to pass (t > 1 - dt) a step.
inline float blep(double t, double dt) noexcept {
    if (t < dt) {
        t /= dt;
        return static_cast<float>(t + t - t * t - 1.0);
    }
    if (t > 1.0 - dt) {
        t = (t - 1.0) / dt;
        return static_cast<float>(t * t + t + t + 1.0);
    }
    return 0.0f;
}

// Sawtooth -1..1 rising, band-limited.
inline float sawBlep(double p, double dt) noexcept { return static_cast<float>(2.0 * p - 1.0) - blep(p, dt); }

// Pulse +1 / -1 with width w (0..1), band-limited, mean removed.
inline float pulseBlep(double p, double dt, double w) noexcept {
    float y = p < w ? 1.0f : -1.0f;
    y += blep(p, dt);
    double q = p - w;
    if (q < 0.0) q += 1.0;
    y -= blep(q, dt);
    return y - static_cast<float>(2.0 * w - 1.0);
}

// ---- ADSR. Attack rises like an RC charging toward 1.3, cut at 1 (the
// analog shape); decay and release fall exponentially, the knob time being
// where the level has dropped by 60 dB.
class Adsr {
public:
    enum class Stage : std::uint8_t { Idle, Attack, Decay, Sustain, Release };

    void setRate(double rate) noexcept { rate_ = rate; }
    // times in seconds, sustain 0..1
    void set(double a, double d, double s, double r) noexcept {
        a_ = coef(a, 1.5);
        d_ = coef(d, 6.9);
        r_ = coef(r, 6.9);
        s_ = std::clamp(s, 0.0, 1.0);
    }
    // legato: a held envelope keeps its phase
    void gate(bool on, bool legato = false) noexcept {
        if (on) {
            if (!legato || stage_ == Stage::Idle || stage_ == Stage::Release) stage_ = Stage::Attack;
        } else if (stage_ != Stage::Idle) {
            stage_ = Stage::Release;
        }
    }
    void reset() noexcept {
        stage_ = Stage::Idle;
        v_ = 0.0;
    }
    // a quick fade instead of the release (voice stealing)
    void kill() noexcept {
        stage_ = Stage::Release;
        r_ = coef(0.004, 6.9);
    }

    float tick() noexcept {
        switch (stage_) {
            case Stage::Idle: return 0.0f;
            case Stage::Attack:
                v_ += (1.3 - v_) * a_;
                if (v_ >= 1.0) {
                    v_ = 1.0;
                    stage_ = Stage::Decay;
                }
                break;
            case Stage::Decay:
                v_ += (s_ - v_) * d_;
                if (std::fabs(v_ - s_) < 1e-4) {
                    v_ = s_;
                    stage_ = Stage::Sustain;
                }
                break;
            case Stage::Sustain: v_ = s_; break;
            case Stage::Release:
                v_ -= v_ * r_;
                if (v_ < 1e-5) {
                    v_ = 0.0;
                    stage_ = Stage::Idle;
                }
                break;
        }
        return static_cast<float>(v_);
    }

    double value() const noexcept { return v_; }
    Stage stage() const noexcept { return stage_; }
    bool active() const noexcept { return stage_ != Stage::Idle; }
    bool released() const noexcept { return stage_ == Stage::Release || stage_ == Stage::Idle; }

private:
    double coef(double seconds, double k) const noexcept {
        return 1.0 - std::exp(-k / std::max(1.0, seconds * rate_));
    }

    Stage stage_ = Stage::Idle;
    double rate_ = 48000.0, v_ = 0.0;
    double a_ = 1.0, d_ = 1.0, r_ = 1.0, s_ = 1.0;
};

// ---- modulation LFO: Sine, Triangle, Square, Saw Up, Saw Down; slew 0..1
// rounds the edges (a one-pole after the shape). Run at control rate.
enum class LfoWave : std::uint8_t { Sine, Triangle, Square, SawUp, SawDown };

class ModLfo {
public:
    void setRate(double hz, double rate) noexcept {
        inc_ = hz / rate;
        rate_ = rate;
    }
    void setWave(LfoWave w) noexcept { wave_ = w; }
    // slew 0 = sharp; 1 = 50 ms smoothing
    void setSlew(double s) noexcept { slewSeconds_ = 0.05 * std::clamp(s, 0.0, 1.0); }
    void reset(double phase = 0.0) noexcept { p_ = phase; }
    // advances n samples; returns -1..1
    float advance(int n) noexcept {
        p_ += inc_ * n;
        p_ -= std::floor(p_);
        const double raw = shapeOf(wave_, p_);
        const double k = slewSeconds_ <= 0.0 ? 1.0 : 1.0 - std::exp(-n / (slewSeconds_ * rate_));
        y_ += (raw - y_) * k;
        return static_cast<float>(y_);
    }
    double phase() const noexcept { return p_; }
    float value() const noexcept { return static_cast<float>(y_); }

    static double shapeOf(LfoWave w, double p) noexcept {
        switch (w) {
            case LfoWave::Sine: return std::sin(kTwoPi * p);
            case LfoWave::Triangle: return p < 0.25 ? 4.0 * p : (p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0);
            case LfoWave::Square: return p < 0.5 ? 1.0 : -1.0;
            case LfoWave::SawUp: return 2.0 * p - 1.0;
            case LfoWave::SawDown: return 1.0 - 2.0 * p;
        }
        return 0.0;
    }

private:
    LfoWave wave_ = LfoWave::Sine;
    double rate_ = 48000.0, inc_ = 0.0, p_ = 0.0, y_ = 0.0, slewSeconds_ = 0.0;
};

// ---- ZDF state-variable filter (trapezoidal integration, after A. Simper's
// published design): low, band and high outputs.
class Zdf {
public:
    struct Out {
        float low, band, high;
    };
    void reset() noexcept { ic1_ = ic2_ = 0.0f; }
    // fc in Hz, res 0..1 (near 1 self-oscillates)
    void set(double fc, double res, double rate) noexcept {
        fc = std::clamp(fc, 10.0, 0.47 * rate);
        const auto g = static_cast<float>(std::tan(kPi * fc / rate));
        const auto k = static_cast<float>(2.0 - 2.0 * std::clamp(res, 0.0, 1.0) * 0.995);
        a1_ = 1.0f / (1.0f + g * (g + k));
        a2_ = g * a1_;
        a3_ = g * a2_;
        k_ = k;
    }
    Out process(float x) noexcept {
        const float v3 = x - ic2_;
        const float v1 = a1_ * ic1_ + a2_ * v3;
        const float v2 = ic2_ + a2_ * ic1_ + a3_ * v3;
        ic1_ = 2.0f * v1 - ic1_;
        ic2_ = 2.0f * v2 - ic2_;
        // keep a self-oscillating filter bounded
        if (ic1_ > 4.0f || ic1_ < -4.0f) ic1_ = std::tanh(ic1_ * 0.25f) * 4.0f;
        return {v2, v1, x - k_ * v1 - v2};
    }

private:
    float a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f, k_ = 2.0f;
    float ic1_ = 0.0f, ic2_ = 0.0f;
};

// Bipolar soft clip, unity slope at 0.
inline float softClip(float x) noexcept { return x / std::sqrt(1.0f + x * x); }

// xorshift32 noise, for drift and humanising
class Rng {
public:
    explicit Rng(std::uint32_t seed = 0x9e3779b9u) : s_(seed ? seed : 1u) {}
    std::uint32_t next() noexcept {
        s_ ^= s_ << 13;
        s_ ^= s_ >> 17;
        s_ ^= s_ << 5;
        return s_;
    }
    float bipolar() noexcept { return static_cast<float>(next() >> 8) * (2.0f / 16777216.0f) - 1.0f; }
    float unit() noexcept { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }

private:
    std::uint32_t s_;
};

}  // namespace chai
