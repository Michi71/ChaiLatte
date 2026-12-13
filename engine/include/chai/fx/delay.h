// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Stereo delay: two lines with their own times, feedback through a
// high-frequency damping filter, optionally crossed (ping-pong). Time
// changes glide instead of jumping.
#pragma once

#include "chai/fx/common.h"

namespace chai::fx {

class StereoDelay {
public:
    static constexpr double kMaxSeconds = 2.0;

    void prepare(double rate) {
        rate_ = rate;
        l_.prepare(static_cast<int>(kMaxSeconds * rate) + 8);
        r_.prepare(static_cast<int>(kMaxSeconds * rate) + 8);
        tl_.setTime(0.08, rate);
        tr_.setTime(0.08, rate);
        clear();
    }
    void clear() noexcept {
        l_.clear(); r_.clear(); dl_.clear(); dr_.clear();
        first_ = true;
    }

    void configure(double timeL, double timeR, double feedback, double damping, bool cross, bool monoIn) noexcept {
        const float a = static_cast<float>(std::clamp(timeL, 0.001, kMaxSeconds) * rate_);
        const float b = static_cast<float>(std::clamp(timeR, 0.001, kMaxSeconds) * rate_);
        if (first_) { tl_.jump(a); tr_.jump(b); first_ = false; }
        tl_.target(a);
        tr_.target(b);
        fb_ = static_cast<float>(std::clamp(feedback, 0.0, 0.95));
        cross_ = cross;
        monoIn_ = monoIn;
        dl_.setLowpass(damping, rate_);
        dr_.setLowpass(damping, rate_);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n) noexcept {
        for (int i = 0; i < n; ++i) {
            const float yl = dl_.lp(l_.read(tl_.next()));
            const float yr = dr_.lp(r_.read(tr_.next()));
            float xl = inL[i], xr = inR[i];
            if (monoIn_) { xl = 0.5f * (xl + xr); xr = 0.0f; }
            if (cross_) {
                l_.push(xl + fb_ * yr);
                r_.push(xr + fb_ * yl);
            } else {
                l_.push(xl + fb_ * yl);
                r_.push(xr + fb_ * yr);
            }
            outL[i] = yl;
            outR[i] = yr;
        }
    }

private:
    double rate_ = 48000.0;
    DelayLine l_, r_;
    Smooth tl_, tr_;
    OnePole dl_, dr_;
    float fb_ = 0.0f;
    bool cross_ = false, monoIn_ = false, first_ = true;
};

}  // namespace chai::fx
