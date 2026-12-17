// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Safety limiter for the plugin's output (after the volume): a stereo-linked
// lookahead peak limiter that keeps every sample at or below the ceiling.
// The voices add up without regard to how many sound, so a chord played hard
// can go over full scale; this turns it down instead of letting the host
// clip it. The gain a peak needs is known `latency()` samples before the peak
// leaves the delay line, and a box filter of that length ramps the gain down
// in time: a peak is never clipped, only turned down smoothly. Below the
// ceiling the gain is exactly 1. The delay is always there, on or off, so
// the latency the host compensates never changes. prepare() is the only
// call that allocates. (The same limiter as in Donald D500 and Kong M100.)
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace chai::fx {

class Limiter {
public:
    static constexpr double kLookaheadSeconds = 0.0015;
    static constexpr double kReleaseSeconds = 0.08;
    static constexpr float kCeiling = 0.8912509f;  // -1 dBFS

    void prepare(double rate) {
        look_ = std::max(1, static_cast<int>(std::lround(kLookaheadSeconds * rate)));
        delayL_.assign(static_cast<std::size_t>(look_), 0.0f);
        delayR_.assign(static_cast<std::size_t>(look_), 0.0f);
        need_.assign(static_cast<std::size_t>(look_ + 1), 1.0f);
        box_.assign(static_cast<std::size_t>(look_), 1.0f);
        release_ = static_cast<float>(1.0 - std::exp(-1.0 / (kReleaseSeconds * rate)));
        clear();
    }

    void clear() noexcept {
        std::fill(delayL_.begin(), delayL_.end(), 0.0f);
        std::fill(delayR_.begin(), delayR_.end(), 0.0f);
        std::fill(need_.begin(), need_.end(), 1.0f);
        std::fill(box_.begin(), box_.end(), 1.0f);
        boxSum_ = static_cast<double>(look_);
        env_ = gain_ = 1.0f;
        pos_ = needPos_ = 0;
    }

    void setOn(bool on) noexcept { on_ = on; }
    // Latency in samples (the lookahead), the same whether on or off.
    int latency() const noexcept { return look_; }
    // The gain applied to the last sample (1: not limiting).
    float gain() const noexcept { return gain_; }

    void process(float* l, float* r, int n) noexcept {
        if (delayL_.empty()) return;  // not prepared yet: pass through
        for (int i = 0; i < n; ++i) {
            // A non-finite sample becomes silence instead of turning the gain
            // and everything after it into NaN.
            float inL = l[i], inR = r[i];
            if (!std::isfinite(inL) || !std::isfinite(inR)) inL = inR = 0.0f;
            const auto p = static_cast<std::size_t>(pos_);
            const float outL = delayL_[p], outR = delayR_[p];
            delayL_[p] = inL;
            delayR_[p] = inR;
            pos_ = pos_ + 1 == look_ ? 0 : pos_ + 1;

            // The gain this input sample needs, the least over the last
            // look_ + 1 samples, released slowly when it may rise again ...
            const float peak = std::max(std::abs(inL), std::abs(inR));
            need_[static_cast<std::size_t>(needPos_)] = on_ && peak > kCeiling ? kCeiling / peak : 1.0f;
            needPos_ = needPos_ + 1 == look_ + 1 ? 0 : needPos_ + 1;
            float least = 1.0f;
            for (const float v : need_) least = std::min(least, v);
            env_ = least < env_ ? least : env_ + release_ * (least - env_);

            // ... averaged over the lookahead: by the time a peak comes out of
            // the delay line, every sample in the average is at most its gain.
            boxSum_ += static_cast<double>(env_) - static_cast<double>(box_[p]);
            box_[p] = env_;
            gain_ = std::min(1.0f, static_cast<float>(boxSum_ / look_));

            l[i] = outL * gain_;
            r[i] = outR * gain_;
        }
    }

private:
    bool on_ = true;
    int look_ = 1, pos_ = 0, needPos_ = 0;
    std::vector<float> delayL_, delayR_, need_, box_;
    double boxSum_ = 1.0;
    float env_ = 1.0f, release_ = 0.001f, gain_ = 1.0f;
};

}  // namespace chai::fx
