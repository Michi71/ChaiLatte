// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The Section part: sampled orchestral strings (VSCO 2 CE, MuseScore
// General; see THIRD_PARTY.md) under the string machine. Sixteen voices;
// each plays every zone of the multisound that matches its key (the GM
// strings are stereo pairs: two zones, panned), read with the band-limited
// interpolator and octave mip levels of sample.h / sinc.h (as in Kong M100).
//
// Per voice: attack / release envelope, a low-pass for the tone, velocity,
// and an optional crescendo: with Expression up, the mod wheel swells the
// section from quiet and dark to full and bright, the way a string section
// crescendos. The mono sum can also go through the Texture's ensemble.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

#include "chai/dsp.h"
#include "chai/instrument.h"
#include "chai/program.h"
#include "chai/sinc.h"

namespace chai {

// One read head on a prepared sample: mip level, position and step.
struct Reader {
    const PreparedSample* sample = nullptr;
    const MipLevel* lv = nullptr;
    bool loop = false;
    int level = 0;
    int cutoffIndex = 0;
    double step = 1.0;  // frames of the current level per output sample
    double pos = 0.0;

    void start(const PreparedSample& s, bool looped, double base) noexcept {
        sample = &s;
        loop = looped && s.looped();
        level = levelFor(base);
        lv = &s.level(level);
        pos = 0.0;
        setStep(base);
    }
    static double wrapped(double p, const MipLevel& l) noexcept {
        if (p < l.frames) return p;
        return l.loopStart + std::fmod(p - l.loopStart, static_cast<double>(l.loopLength));
    }
    int levelFor(double absoluteStep) const noexcept {
        int l = 0;
        while (l + 1 < sample->levels() && absoluteStep / std::ldexp(1.0, l) >= 2.0) ++l;
        return l;
    }
    void setStep(double absolute) noexcept {
        const int l = levelFor(absolute);
        if (l != level) {
            pos = std::ldexp(pos, level - l);
            level = l;
            lv = &sample->level(level);
            if (loop) pos = wrapped(pos, *lv);
        }
        step = absolute / std::ldexp(1.0, level);
        cutoffIndex = Sinc::indexFor(Sinc::cutoffForStep(step));
    }
    bool ended() const noexcept { return !loop && pos >= lv->frames; }
    float read(const Sinc& sinc) const noexcept {
        const int ip = static_cast<int>(pos);
        return sinc.interpolate(lv->at(ip), pos - ip, cutoffIndex);
    }
    void advance() noexcept {
        pos += step;
        if (loop) pos = wrapped(pos, *lv);
    }
};

using Library = std::vector<std::shared_ptr<const Instrument>>;

class SectionPart {
public:
    static constexpr int kVoices = 16;
    static constexpr int kLayers = 2;

    void prepare(double rate) {
        rate_ = rate;
        for (auto& v : voices_) {
            v.env.setRate(rate);
            v.env.reset();
        }
        (void)Sinc::table();
    }
    // The multisounds; set on the message thread before playing (the engine
    // swaps it under its own rules, see Engine::setLibrary).
    void setLibrary(const Library* lib) noexcept { lib_ = lib; }
    void setParams(const SectionParams& p) noexcept { p_ = p; }
    void setExpression(const ExpressionSource& e) noexcept { expr_ = e; }
    void setControllers(float modWheel, float bendSemis) noexcept {
        mw_ = modWheel;
        bend_ = bendSemis;
    }

    // tag: the MPE member channel of the note (0: none).
    void noteOn(int note, float vel, int tag = 0) noexcept {
        const Instrument* inst = instrument();
        if (!inst) return;
        Voice* v = nullptr;
        for (auto& x : voices_)
            if (!x.env.active()) { v = &x; break; }
        if (!v) {
            unsigned best = ~0u;
            for (auto& x : voices_) {
                const unsigned age = x.order + (x.env.released() ? 0u : 0x80000000u);
                if (age < best) { best = age; v = &x; }
            }
        }
        const int key = std::clamp(note + 12 * std::clamp(p_.octave, -2, 2), 0, 127);
        const int mv = std::clamp(static_cast<int>(vel * 127.0f + 0.5f), 1, 127);
        v->layers = 0;
        for (const auto& z : inst->zones) {
            if (!z.matches(key, mv) || v->layers >= kLayers) continue;
            auto& L = v->layer[static_cast<std::size_t>(v->layers++)];
            L.zone = &z;
            const PreparedSample& s = inst->samples[static_cast<std::size_t>(z.sample)];
            L.reader.start(s, z.loop, stepFor(z, s, key));
            const double a = (std::clamp(z.pan, -1.0f, 1.0f) + 1.0) * kPi / 4.0;
            const float g = std::pow(10.0f, z.gainDb / 20.0f);
            L.gl = static_cast<float>(std::cos(a)) * g;
            L.gr = static_cast<float>(std::sin(a)) * g;
        }
        if (v->layers == 0) return;
        v->note = note;
        v->tag = tag;
        v->exStart = true;
        v->key = key;
        v->vel = vel;
        v->order = counter_++;
        v->filterL.reset();
        v->filterR.reset();
        v->env.reset();
        v->env.gate(true);
    }
    void noteOff(int note, int tag = 0) noexcept {
        for (auto& v : voices_)
            if (v.note == note && v.tag == tag && v.env.active()) v.env.gate(false);
    }
    void allOff() noexcept {
        for (auto& v : voices_) v.env.reset();
    }

    // Adds stereo to l / r and the mono sum to ens (for the ensemble).
    void render(float* l, float* r, float* ens, int n) noexcept {
        const Instrument* inst = instrument();
        bool any = false;
        for (const auto& v : voices_) any = any || v.env.active();
        if (!any || !inst) return;
        const Sinc& sinc = Sinc::table();
        const float pan = std::clamp(p_.common.pan, -1.0f, 1.0f);
        const float pl = std::cos((pan + 1.0f) * static_cast<float>(kPi) / 4.0f) * 1.414f;
        const float pr = std::sin((pan + 1.0f) * static_cast<float>(kPi) / 4.0f) * 1.414f;
        for (int s = 0; s < n; s += 32) {
            const int m = std::min(32, n - s);
            vib_.setRate(5.2, rate_);
            const double vib = vib_.advance(m) * 0.35 * p_.vibrato * mw_;
            // crescendo: the mod wheel opens level and tone when Expression is up
            const float swell = 1.0f - p_.expression + p_.expression * (0.15f + 0.85f * mw_);
            const float send = std::clamp(p_.ensemble, 0.0f, 1.0f);
            for (auto& v : voices_) {
                if (!v.env.active()) continue;
                v.env.set(envSeconds(p_.attack), 1.0, 1.0, envSeconds(p_.release));
                followExpression(v.ex, expr_.of(v.tag), v.exStart, m, rate_);
                v.exStart = false;
                const VoiceExpression& ex = v.ex;
                const double semis = bend_ + vib + ex.bend;
                for (int k = 0; k < v.layers; ++k) {
                    auto& L = v.layer[static_cast<std::size_t>(k)];
                    L.reader.setStep(stepFor(*L.zone, *L.reader.sample, v.key + semis));
                }
                const double fc = 200.0 * std::pow(100.0, std::clamp(p_.tone, 0.0f, 1.0f)) *
                                  (0.5 + 0.5 * v.vel) * (0.35 + 0.65 * swell) * std::exp2(3.0 * ex.bright);
                v.filterL.set(std::min(19000.0, fc), 0.0, rate_);
                v.filterR.set(std::min(19000.0, fc), 0.0, rate_);
                const float gain = (1.0f - p_.common.veloSens * (1.0f - v.vel)) * swell * 2.4f * ex.level;
                for (int i = 0; i < m; ++i) {
                    float yl = 0.0f, yr = 0.0f;
                    bool alive = false;
                    for (int k = 0; k < v.layers; ++k) {
                        auto& L = v.layer[static_cast<std::size_t>(k)];
                        if (L.reader.ended()) continue;
                        alive = true;
                        const float x = L.reader.read(sinc);
                        L.reader.advance();
                        yl += x * L.gl;
                        yr += x * L.gr;
                    }
                    if (!alive) {
                        v.env.reset();
                        break;
                    }
                    const float e = v.env.tick() * gain;
                    const float ol = v.filterL.process(yl).low * e;
                    const float orr = v.filterR.process(yr).low * e;
                    l[s + i] += ol * pl * (1.0f - send);
                    r[s + i] += orr * pr * (1.0f - send);
                    ens[s + i] += 0.5f * (ol + orr) * send;
                }
            }
        }
    }

    const Instrument* instrument() const noexcept {
        if (!lib_ || lib_->empty()) return nullptr;
        const int i = std::clamp(p_.instrument, 0, static_cast<int>(lib_->size()) - 1);
        return (*lib_)[static_cast<std::size_t>(i)].get();
    }

private:
    struct Layer {
        const Zone* zone = nullptr;
        Reader reader;
        float gl = 1.0f, gr = 1.0f;
    };
    struct Voice {
        int note = 60, key = 60, layers = 0, tag = 0;
        float vel = 1.0f;
        unsigned order = 0;
        Adsr env;
        Zdf filterL, filterR;
        std::array<Layer, kLayers> layer{};
        VoiceExpression ex;
        bool exStart = true;
    };

    double stepFor(const Zone& z, const PreparedSample& s, double key) const noexcept {
        return s.rate() / rate_ * std::exp2((key - z.rootKey + z.tuneCents / 100.0) / 12.0);
    }

    double rate_ = 48000.0;
    const Library* lib_ = nullptr;
    SectionParams p_;
    float mw_ = 0.0f, bend_ = 0.0f;
    ExpressionSource expr_;
    std::array<Voice, kVoices> voices_{};
    unsigned counter_ = 0;
    ModLfo vib_;
};

}  // namespace chai
