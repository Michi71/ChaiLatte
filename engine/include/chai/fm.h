// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The FM side of the Texture engine: four sine operators, six fixed
// algorithms of this project's own design. Each type sets the operators'
// frequency ratios, levels, which operator modulates which, the carriers,
// and a natural decay for the modulators that ring out (piano, bell).
// Variation scales the modulation index, Depth lets the Mod envelope shape
// it, Animate wobbles it, and Feedback feeds operator 4 back into itself.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "chai/dsp.h"

namespace chai {

struct FmType {
    const char* name;
    std::array<float, 4> ratio;
    std::array<float, 4> detuneCents;
    std::array<float, 4> level;      // carriers: output level; modulators: index in radians
    std::array<std::uint8_t, 4> mods;  // bit j set: operator j modulates operator i
    std::uint8_t carriers;           // bit i set: operator i is heard
    std::array<float, 4> decay;      // seconds (at middle C) for a modulator to fall by 60 dB; 0 = holds
    float feedback;                  // op 4 self-modulation at Feedback = 1
};

inline const std::array<FmType, 6>& fmTypes() {
    // operators 0..3 are "1..4" on the panel
    static const std::array<FmType, 6> t{{
        {"FM E.Piano", {1.0f, 1.0f, 1.0f, 14.0f}, {0, 0, 3, 0}, {1.0f, 1.3f, 0.7f, 0.9f},
         {0b0010, 0, 0b1000, 0}, 0b0101, {0, 1.6f, 0, 0.35f}, 0.15f},
        {"FM Bell", {1.0f, 3.5f, 2.0f, 7.13f}, {0, 0, 2, 0}, {1.0f, 2.2f, 0.5f, 1.6f},
         {0b0010, 0, 0b1000, 0}, 0b0101, {0, 3.5f, 0, 2.0f}, 0.1f},
        {"FM Brass", {1.0f, 1.0f, 1.0f, 1.0f}, {0, 0, 0, 0}, {1.0f, 1.8f, 0.9f, 1.0f},
         {0b0110, 0, 0b1000, 0}, 0b0001, {0, 0, 0, 0}, 0.6f},
        {"FM Organ", {0.5f, 1.0f, 2.0f, 3.0f}, {0, 0, 0, 0}, {0.7f, 1.0f, 0.5f, 0.35f},
         {0, 0, 0, 0}, 0b1111, {0, 0, 0, 0}, 0.35f},
        {"FM Pad", {1.0f, 1.0f, 2.0f, 1.0f}, {-7, 7, 0, 0}, {0.6f, 0.6f, 0.35f, 1.1f},
         {0b1000, 0b1000, 0b1000, 0}, 0b0111, {0, 0, 0, 0}, 0.2f},
        {"FM Keys", {1.0f, 1.0f, 3.0f, 1.0f}, {0, 0, 0, 0}, {1.0f, 2.0f, 0.45f, 1.2f},
         {0b0010, 0, 0b1000, 0}, 0b0101, {0, 0.45f, 0, 0.25f}, 0.25f},
    }};
    return t;
}

// One voice's four operators.
class FmVoice {
public:
    void start(const FmType& t, double rate) noexcept {
        t_ = &t;
        rate_ = rate;
        ph_.fill(0.0);
        out_.fill(0.0f);
        fbz_ = 0.0f;
        decayLevel_.fill(1.0f);
    }

    // Control rate: note frequency, index scale (Variation, envelope, LFO,
    // velocity together), feedback 0..1, how far the note is from middle C
    // (high keys ring shorter), n samples to the next update.
    void control(double hz, float indexScale, float feedback, double note, int n) noexcept {
        for (int i = 0; i < 4; ++i) {
            const auto si = static_cast<std::size_t>(i);
            inc_[si] = hz * t_->ratio[si] * std::exp2(t_->detuneCents[si] / 1200.0) / rate_;
            const float d = t_->decay[si];
            if (d > 0.0f) {
                const double sec = d * std::exp2(-(note - 60.0) / 24.0);
                decayLevel_[si] *= static_cast<float>(std::exp(-6.9 * n / (sec * rate_)));
            }
            const bool carrier = (t_->carriers >> i) & 1;
            idx_[si] = carrier ? t_->level[si] : t_->level[si] * indexScale * decayLevel_[si];
        }
        fb_ = t_->feedback * feedback;
    }

    float tick() noexcept {
        float y = 0.0f;
        for (int i = 3; i >= 0; --i) {
            const auto si = static_cast<std::size_t>(i);
            double pm = 0.0;
            for (int j = i + 1; j < 4; ++j)
                if ((t_->mods[si] >> j) & 1) pm += out_[static_cast<std::size_t>(j)];
            if (i == 3) pm += fb_ * fbz_;
            const double o = std::sin(kTwoPi * ph_[si] + pm);
            ph_[si] += inc_[si];
            ph_[si] -= std::floor(ph_[si]);
            if ((t_->carriers >> i) & 1) {
                out_[si] = static_cast<float>(o);
                y += static_cast<float>(o) * idx_[si];
            } else {
                out_[si] = static_cast<float>(o) * idx_[si];
            }
            if (i == 3) fbz_ = 0.5f * (fbz_ + static_cast<float>(o));  // averaged: tames the feedback
        }
        return y * 0.6f;
    }

private:
    const FmType* t_ = nullptr;
    double rate_ = 48000.0;
    std::array<double, 4> ph_{}, inc_{};
    std::array<float, 4> out_{}, idx_{}, decayLevel_{};
    float fb_ = 0.0f, fbz_ = 0.0f;
};

}  // namespace chai
