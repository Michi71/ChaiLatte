// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Samples as the voices read them. Preparation (not real-time safe):
//  - a looped sample has its loop mean removed and an equal-power crossfade
//    baked into the loop end, so the jump back to the loop start is smooth;
//  - guard samples around the data let the 16-tap interpolator read without
//    branches (zeros before the start and after a one-shot, the loop start
//    repeated after a loop);
//  - octave mip levels, each decimated by 2 with a windowed-sinc low-pass,
//    so a voice transposed up reads a level where it moves 1..2 frames per
//    output sample and the interpolator only has to remove the top octave.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "chai/sinc.h"

namespace chai {

// A sample as it comes from a file.
struct SampleData {
    std::string id;
    std::vector<float> data;  // mono
    double rate = 44100.0;
    int loopStart = -1;       // frames
    int loopEnd = -1;         // exclusive
    bool looped() const { return loopStart >= 0 && loopEnd > loopStart && loopEnd <= static_cast<int>(data.size()); }
};

struct MipLevel {
    static constexpr int kGuard = 16;
    std::vector<float> buf;  // kGuard frames, data, kGuard frames
    int frames = 0;          // playable frames (loop end for a looped sample)
    int loopStart = -1;
    int loopLength = 0;
    const float* at(int frame) const noexcept { return buf.data() + kGuard + frame; }
};

class PreparedSample {
public:
    static constexpr int kMaxLevels = 6;
    static constexpr double kMaxCrossfadeSeconds = 0.02;

    PreparedSample() = default;

    explicit PreparedSample(SampleData s) : id_(std::move(s.id)), rate_(s.rate) {
        const bool loop = s.looped();
        auto& d = s.data;
        if (loop) {
            d.resize(static_cast<std::size_t>(s.loopEnd));
            removeLoopMean(d, s.loopStart, s.loopEnd);
            bakeCrossfade(d, s.loopStart, s.loopEnd, s.rate);
        }
        levels_.push_back(makeLevel(d, loop ? s.loopStart : -1));
        while (static_cast<int>(levels_.size()) < kMaxLevels) {
            const MipLevel& prev = levels_.back();
            if (prev.frames < 128) break;
            if (prev.loopStart >= 0 && (prev.loopStart % 2 != 0 || prev.loopLength % 2 != 0 || prev.loopLength < 64)) break;
            levels_.push_back(decimate(prev));
        }
    }

    const std::string& id() const { return id_; }
    double rate() const { return rate_; }
    bool looped() const { return !levels_.empty() && levels_[0].loopStart >= 0; }
    int levels() const { return static_cast<int>(levels_.size()); }
    const MipLevel& level(int i) const { return levels_[static_cast<std::size_t>(i)]; }
    int frames() const { return levels_.empty() ? 0 : levels_[0].frames; }

private:
    static void removeLoopMean(std::vector<float>& d, int ls, int le) {
        double m = 0.0;
        for (int i = ls; i < le; ++i) m += d[static_cast<std::size_t>(i)];
        m /= (le - ls);
        for (auto& v : d) v -= static_cast<float>(m);
    }

    static void bakeCrossfade(std::vector<float>& d, int ls, int le, double rate) {
        const int xf = std::min({ls, (le - ls) / 2, static_cast<int>(rate * kMaxCrossfadeSeconds)});
        if (xf <= 0) return;
        // How alike the two sides are. Equal-power gains suit sides that
        // have nothing in common; sides in phase (a loop that fits) would
        // add up to 3 dB more in the middle, a swell once per loop. The
        // gains are scaled so that the mix keeps the level for the
        // correlation found.
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (int j = 0; j < xf; ++j) {
            const double x = d[static_cast<std::size_t>(le - xf + j)], y = d[static_cast<std::size_t>(ls - xf + j)];
            ab += x * y;
            aa += x * x;
            bb += y * y;
        }
        const double r = aa > 0.0 && bb > 0.0 ? std::clamp(ab / std::sqrt(aa * bb), 0.0, 1.0) : 0.0;
        for (int j = 0; j < xf; ++j) {
            const double t = (j + 0.5) / xf;
            const double c = std::cos(t * Sinc::kPi / 2), sn = std::sin(t * Sinc::kPi / 2);
            const double norm = 1.0 / std::sqrt(1.0 + 2.0 * r * c * sn);
            const auto a = static_cast<std::size_t>(le - xf + j);
            const auto b = static_cast<std::size_t>(ls - xf + j);
            d[a] = static_cast<float>((d[a] * c + d[b] * sn) * norm);
        }
    }

    static MipLevel makeLevel(const std::vector<float>& d, int loopStart) {
        MipLevel l;
        l.frames = static_cast<int>(d.size());
        l.loopStart = loopStart;
        l.loopLength = loopStart >= 0 ? l.frames - loopStart : 0;
        l.buf.assign(static_cast<std::size_t>(l.frames + 2 * MipLevel::kGuard), 0.0f);
        std::copy(d.begin(), d.end(), l.buf.begin() + MipLevel::kGuard);
        if (loopStart >= 0)
            for (int i = 0; i < MipLevel::kGuard; ++i)
                l.buf[static_cast<std::size_t>(MipLevel::kGuard + l.frames + i)] =
                    d[static_cast<std::size_t>(loopStart + i % l.loopLength)];
        return l;
    }

    static MipLevel decimate(const MipLevel& src) {
        // 65-tap Kaiser-windowed sinc (beta 9, ~90 dB): the -6 dB point at
        // 0.205 of the old rate, so the stop band is reached at the new Nyquist
        // (0.25) and nothing folds back. The top ~20 % of each level's band is
        // given up; the octave above is covered by the level below.
        constexpr int kHalf = 32;
        static const std::vector<double> h = [] {
            std::vector<double> w(2 * kHalf + 1);
            auto i0 = [](double x) {
                double sum = 1.0, term = 1.0;
                for (int k = 1; k < 64; ++k) {
                    term *= x * x / (4.0 * k * k);
                    sum += term;
                }
                return sum;
            };
            double sum = 0.0;
            for (int k = -kHalf; k <= kHalf; ++k) {
                const double r = static_cast<double>(k) / kHalf;
                const double x = 0.41 * k;
                const double s = k == 0 ? 1.0 : std::sin(Sinc::kPi * x) / (Sinc::kPi * x);
                const double win = i0(9.0 * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(9.0);
                w[static_cast<std::size_t>(k + kHalf)] = s * win;
                sum += s * win;
            }
            for (auto& v : w) v /= sum;
            return w;
        }();
        const bool loop = src.loopStart >= 0;
        auto read = [&](int i) -> float {  // with the loop repeating forever
            if (i < 0) return 0.0f;
            if (i >= src.frames) {
                if (!loop) return 0.0f;
                i = src.loopStart + (i - src.loopStart) % src.loopLength;
            }
            return src.buf[static_cast<std::size_t>(MipLevel::kGuard + i)];
        };
        std::vector<float> out(static_cast<std::size_t>(src.frames / 2));
        for (std::size_t m = 0; m < out.size(); ++m) {
            double acc = 0.0;
            const int c = static_cast<int>(2 * m);
            for (int k = -kHalf; k <= kHalf; ++k) {
                int i = c + k;
                // inside the loop, read the loop periodically in both directions:
                // the decimated loop must join itself, not the pre-loop part
                if (loop && c >= src.loopStart && i < src.loopStart) i += src.loopLength;
                acc += h[static_cast<std::size_t>(k + kHalf)] * read(i);
            }
            out[m] = static_cast<float>(acc);
        }
        return makeLevel(out, loop ? src.loopStart / 2 : -1);
    }

    std::string id_;
    double rate_ = 44100.0;
    std::vector<MipLevel> levels_;
};

}  // namespace chai
