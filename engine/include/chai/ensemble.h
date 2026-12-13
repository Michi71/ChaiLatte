// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The ensemble: what turns a buzzing divider organ into a string section.
// Mono in, stereo out. Three taps of one delay line, each swept by a slow
// and a fast LFO (here 0.63 Hz and 5.9 Hz) at 120 degrees to each other --
// the general recipe of the 1970s string ensembles, with this project's own
// times and depths. Three flavours:
//   Strings  the three taps, left / centre / right
//   Str+Ch   plus two slower, deeper chorus taps for width and depth
//   Wide     the taps' LFOs mirrored between the sides, a short Haas offset
// Amount is depth and wet level together; the dry signal fades out to 30 %.
#pragma once

#include <algorithm>
#include <cmath>

#include "chai/dsp.h"
#include "chai/fx/common.h"

namespace chai {

class Ensemble {
public:
    void prepare(double rate) {
        rate_ = rate;
        line_.prepare(static_cast<int>(0.06 * rate));
        line_.clear();
        slow_ = fast_ = chorus_ = 0.0;
    }
    void set(int type, float amount) noexcept {
        type_ = std::clamp(type, 0, 2);
        amount_ = std::clamp(amount, 0.0f, 1.0f);
    }

    void process(const float* in, float* l, float* r, int n) noexcept {
        if (amount_ <= 0.0f) {
            for (int i = 0; i < n; ++i) {
                l[i] += in[i];
                r[i] += in[i];
                line_.push(in[i]);
            }
            return;
        }
        const double base = 0.0055 * rate_;
        const double dSlow = 0.0019 * rate_ * amount_, dFast = 0.00035 * rate_ * amount_;
        const double dCh = 0.0035 * rate_ * amount_, baseCh = 0.014 * rate_;
        const double iSlow = 0.63 / rate_, iFast = 5.9 / rate_, iCh = 0.21 / rate_;
        const float wet = amount_, dry = 1.0f - 0.7f * amount_;
        const double third = 1.0 / 3.0;
        for (int i = 0; i < n; ++i) {
            line_.push(in[i]);
            float t[3];
            for (int k = 0; k < 3; ++k) {
                double off = k * third;
                double s = std::sin(kTwoPi * (slow_ + off)), f = std::sin(kTwoPi * (fast_ + off));
                t[k] = line_.read(base + dSlow * (1.0 + s) + dFast * (1.0 + f));
            }
            float yl = t[0] + 0.5f * t[1], yr = t[2] + 0.5f * t[1];
            if (type_ == 1) {
                const double c = std::sin(kTwoPi * chorus_);
                yl += 0.6f * line_.read(baseCh + dCh * (1.0 + c));
                yr += 0.6f * line_.read(baseCh + dCh * (1.0 - c));
            } else if (type_ == 2) {
                const double s = std::sin(kTwoPi * slow_);
                yl = t[0] + 0.4f * line_.read(base + dSlow * (1.0 - s));
                yr = t[2] + 0.4f * line_.read(base + 0.0009 * rate_ + dSlow * (1.0 + s));
            }
            l[i] += dry * in[i] + wet * 0.62f * yl;
            r[i] += dry * in[i] + wet * 0.62f * yr;
            slow_ += iSlow;
            fast_ += iFast;
            chorus_ += iCh;
            if (slow_ >= 1.0) slow_ -= 1.0;
            if (fast_ >= 1.0) fast_ -= 1.0;
            if (chorus_ >= 1.0) chorus_ -= 1.0;
        }
    }

private:
    double rate_ = 48000.0;
    fx::DelayLine line_;
    int type_ = 0;
    float amount_ = 0.6f;
    double slow_ = 0.0, fast_ = 0.0, chorus_ = 0.0;
};

}  // namespace chai
