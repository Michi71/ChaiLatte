// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The Lines part: a small analog-style synth for solo lines and brassy
// layers on top of the strings. Eight voices (or one, mono / legato with
// glide), each two band-limited oscillators (saw or pulse) and a sub
// oscillator, a resonant low-pass and a two-stage envelope.
//
// "Shape" is a macro that blends through four voicings of this project's
// own (soft, bright, hollow, buzz): filter, resonance, second oscillator and
// sub levels, drive. Detune goes from a few cents to intervals; PWM moves the
// pulse width; vibrato comes with the mod wheel; the stereo tremolo works on
// the summed output.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "chai/dsp.h"
#include "chai/program.h"

namespace chai {

class LinesPart {
public:
    static constexpr int kVoices = 8;

    void prepare(double rate) {
        rate_ = rate;
        for (auto& v : voices_) {
            v.env.setRate(rate);
            v.env.reset();
        }
        held_ = 0;
    }
    void setParams(const LinesParams& p) noexcept { p_ = p; }
    void setExpression(const ExpressionSource& e) noexcept { expr_ = e; }
    void setControllers(float modWheel, float bendSemis) noexcept {
        mw_ = modWheel;
        bend_ = bendSemis;
    }

    // tag: the MPE member channel of the note (0: none).
    void noteOn(int note, float vel, int tag = 0) noexcept {
        if (p_.mode == LinesMode::Poly) {
            Voice* v = nullptr;
            for (auto& x : voices_)
                if (x.env.active() && x.note == note && x.tag == tag) v = &x;
            if (!v)
                for (auto& x : voices_)
                    if (!x.env.active()) { v = &x; break; }
            if (!v) {
                unsigned best = ~0u;
                for (auto& x : voices_) {
                    const unsigned age = x.order + (x.env.released() ? 0u : 0x80000000u);
                    if (age < best) { best = age; v = &x; }
                }
            }
            v->tag = tag;
            start(*v, note, vel, false);
            return;
        }
        // mono / legato: a stack of held keys (with their member channels), the newest sounds
        push(note, tag);
        Voice& v = voices_[0];
        const bool legato = v.env.active() && !v.env.released() && held_ > 1;
        v.tag = tag;
        start(v, note, vel, legato);
    }

    void noteOff(int note, int tag = 0) noexcept {
        if (p_.mode == LinesMode::Poly) {
            for (auto& v : voices_)
                if (v.note == note && v.tag == tag && v.env.active()) v.env.gate(false);
            return;
        }
        remove(note, tag);
        Voice& v = voices_[0];
        if (held_ > 0) {
            const Held& top = stack_[static_cast<std::size_t>(held_ - 1)];
            if (v.note != top.note || v.tag != top.tag) {
                v.tag = top.tag;  // the key it falls back to bends with its own channel
                start(v, top.note, v.vel, true);
            }
        } else if (v.note == note && v.tag == tag) {
            v.env.gate(false);
        }
    }
    void allOff() noexcept {
        for (auto& v : voices_) v.env.reset();
        held_ = 0;
    }

    // Stereo out (added to l / r).
    void render(float* l, float* r, int n) noexcept {
        bool any = false;
        for (const auto& v : voices_) any = any || v.env.active();
        trem_.setRate(2.0 + 7.0 * p_.tremolo, rate_);
        if (!any) {
            trem_.advance(n);
            return;
        }
        for (int s = 0; s < n; s += 32) {
            const int m = std::min(32, n - s);
            control(m);
            const float t = trem_.advance(m);
            const float depth = 0.8f * p_.tremolo;
            const float gl = 1.0f - depth * 0.5f * (1.0f + t), gr = 1.0f - depth * 0.5f * (1.0f - t);
            for (auto& v : voices_) {
                if (!v.env.active()) continue;
                for (int i = 0; i < m; ++i) {
                    const float x = voice(v) * v.env.tick() * v.gain;
                    l[s + i] += x * gl * panL_;
                    r[s + i] += x * gr * panR_;
                }
            }
        }
    }

private:
    struct Voice {
        int note = 60, tag = 0;
        float vel = 1.0f, gain = 1.0f;
        unsigned order = 0;
        Adsr env;
        Zdf filter;
        double p1 = 0.0, p2 = 0.0, sub = 0.0;  // sub: 0..2, two cycles of osc 1
        double dt1 = 0.0, dt2 = 0.0;
        double pitch = 60.0, glideFrom = 60.0;  // glide state in semitones
        double glideK = 1.0;
        float width = 0.5f, osc2 = 0.5f, subLevel = 0.0f, drive = 1.0f;
        float pwmPhase = 0.0f;
        VoiceExpression ex;
        bool exStart = true;
    };

    struct Voicing {
        float cutoff, res, osc2, sub, drive;
    };

    void start(Voice& v, int note, float vel, bool legato) noexcept {
        const bool glide = p_.glide == Glide::On || (p_.glide == Glide::Legato && legato);
        if (!v.env.active() || !glide) v.pitch = note;
        v.note = note;
        v.vel = vel;
        v.order = counter_++;
        v.exStart = true;
        if (!v.env.active()) {
            v.filter.reset();
            v.p1 = 0.0;
            v.p2 = 0.37;
            v.sub = 0.0;
            v.pwmPhase = static_cast<float>(v.order % 7) / 7.0f;
        }
        v.glideK = glide ? 1.0 - std::exp(-1.0 / std::max(1.0, glideSeconds(p_.glideTime) * rate_ / 32.0 / 3.0)) : 1.0;
        v.env.gate(true, p_.mode == LinesMode::Legato && legato);
    }

    void control(int m) noexcept {
        static constexpr std::array<Voicing, 4> kV{{
            {2.5f, 0.05f, 0.55f, 0.0f, 1.0f},   // soft
            {12.0f, 0.15f, 0.8f, 0.0f, 1.0f},   // bright
            {6.0f, 0.5f, 0.35f, 0.5f, 1.3f},    // hollow
            {30.0f, 0.35f, 1.0f, 0.6f, 2.6f},   // buzz
        }};
        const double x = std::clamp(static_cast<double>(p_.shape), 0.0, 1.0) * 3.0;
        const int i = std::min(2, static_cast<int>(x));
        const auto f = static_cast<float>(x - i);
        auto mix = [&](float Voicing::*field) { return kV[static_cast<std::size_t>(i)].*field + f * (kV[static_cast<std::size_t>(i + 1)].*field - kV[static_cast<std::size_t>(i)].*field); };
        const float cutMul = std::exp(std::log(kV[static_cast<std::size_t>(i)].cutoff) + f * (std::log(kV[static_cast<std::size_t>(i + 1)].cutoff) - std::log(kV[static_cast<std::size_t>(i)].cutoff)));
        const float res = mix(&Voicing::res), osc2 = mix(&Voicing::osc2), sub = mix(&Voicing::sub), drive = mix(&Voicing::drive);

        // detune: up to half way, 0..25 cents; beyond, an interval up to two octaves
        const double d = p_.detune;
        const double det = d <= 0.5 ? 50.0 * d : 7.0 + 2400.0 * (d - 0.5);
        vib_.setRate(5.6, rate_);
        const double vib = vib_.advance(m) * 0.5 * p_.vibrato * mw_;
        pwm_.setRate(0.6, rate_);
        pwm_.advance(m);
        const double oct = 12.0 * std::clamp(p_.octave, -2, 2);
        const double attack = envSeconds(p_.attack), decay = envSeconds(p_.decay);
        const float pan = std::clamp(p_.common.pan, -1.0f, 1.0f);
        panL_ = std::cos((pan + 1.0f) * static_cast<float>(kPi) / 4.0f) * 1.414f;
        panR_ = std::sin((pan + 1.0f) * static_cast<float>(kPi) / 4.0f) * 1.414f;

        for (auto& v : voices_) {
            if (p_.sustain) v.env.set(attack, decay, 0.75, decay);
            else v.env.set(attack, decay, 0.0, decay);
            if (!v.env.active()) continue;
            v.pitch += (v.note - v.pitch) * v.glideK;
            followExpression(v.ex, expr_.of(v.tag), v.exStart, m, rate_);
            v.exStart = false;
            const VoiceExpression& ex = v.ex;
            const double note = v.pitch + oct + bend_ + vib + ex.bend;
            const double hz = noteHz(note);
            v.dt1 = std::min(0.45, hz / rate_);
            v.dt2 = std::min(0.45, hz * std::exp2(det / 1200.0) / rate_);
            const double lfo = ModLfo::shapeOf(LfoWave::Triangle, std::fmod(pwm_.phase() + v.pwmPhase, 1.0));
            v.width = static_cast<float>(0.5 - 0.42 * p_.pwm * (0.5 + 0.5 * lfo));
            v.osc2 = osc2;
            v.subLevel = sub;
            v.drive = drive;
            v.gain = (1.0f - p_.common.veloSens * (1.0f - v.vel)) * 0.7f * ex.level;
            v.filter.set(std::min(18000.0, hz * cutMul * (0.7 + 0.6 * v.vel) * std::exp2(3.0 * ex.bright)), res, rate_);
        }
    }

    float voice(Voice& v) noexcept {
        float a, b;
        if (p_.saw) {
            a = sawBlep(v.p1, v.dt1);
            b = sawBlep(v.p2, v.dt2);
        } else {
            a = pulseBlep(v.p1, v.dt1, v.width);
            b = pulseBlep(v.p2, v.dt2, v.width);
        }
        // sub: a square one octave down, from osc 1's phase over two cycles
        const double sp = v.sub * 0.5;
        const float sub = pulseBlep(sp, v.dt1 * 0.5, 0.5);
        v.p1 += v.dt1;
        if (v.p1 >= 1.0) v.p1 -= 1.0;
        v.p2 += v.dt2;
        if (v.p2 >= 1.0) v.p2 -= 1.0;
        v.sub += v.dt1;
        if (v.sub >= 2.0) v.sub -= 2.0;
        float x = a + v.osc2 * b + v.subLevel * sub;
        if (v.drive > 1.0f) x = softClip(x * v.drive * 0.5f) * 1.6f;
        return v.filter.process(x * 0.5f).low;
    }

    struct Held {
        int note = 0, tag = 0;
    };
    void push(int note, int tag) noexcept {
        remove(note, tag);
        if (held_ < static_cast<int>(stack_.size())) stack_[static_cast<std::size_t>(held_++)] = Held{note, tag};
    }
    void remove(int note, int tag) noexcept {
        int j = 0;
        for (int i = 0; i < held_; ++i) {
            const Held h = stack_[static_cast<std::size_t>(i)];
            if (h.note != note || h.tag != tag) stack_[static_cast<std::size_t>(j++)] = h;
        }
        held_ = j;
    }

    double rate_ = 48000.0;
    LinesParams p_;
    float mw_ = 0.0f, bend_ = 0.0f, panL_ = 1.0f, panR_ = 1.0f;
    ExpressionSource expr_;
    std::array<Voice, kVoices> voices_{};
    std::array<Held, 16> stack_{};
    int held_ = 0;
    unsigned counter_ = 0;
    ModLfo vib_, pwm_, trem_;
};

}  // namespace chai
