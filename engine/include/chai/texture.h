// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The Texture part: 16 voices of one of 24 sound types --
//   0       Strings: the divide-down string machine (strings.h)
//   1..17   the wavetables (wavetable.h), with a resonant low-pass per voice
//   18..23  the FM types (fm.h)
// and the modulation the Crema manual describes for its Texture engine, done
// our own way: Animate (an LFO through the registrations / the wavetable /
// the FM index), Depth (phaser / wave envelope / mod envelope), vibrato,
// filter LFO, each faded in by a fixed amount, the mod wheel or aftertouch.
//
// Output: one mono bus; the ensemble comes after it (engine.h), so that the
// Section part can share it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "chai/dsp.h"
#include "chai/fm.h"
#include "chai/program.h"
#include "chai/strings.h"
#include "chai/wavetable.h"

namespace chai {

constexpr int kControlBlock = 32;

inline int textureTypeCount() { return 1 + Wavetables::kTables + static_cast<int>(fmTypes().size()); }
inline bool isStrings(int type) { return type == 0; }
inline bool isWavetable(int type) { return type >= 1 && type <= Wavetables::kTables; }
inline bool isFm(int type) { return type > Wavetables::kTables; }

// How much of a modulation an "…By" setting lets through.
inline float modByScale(ModBy by, float modWheel, float aftertouch) noexcept {
    switch (by) {
        case ModBy::Fixed: return 1.0f;
        case ModBy::ModWheel: return modWheel;
        case ModBy::Aftertouch: return aftertouch;
    }
    return 1.0f;
}

// Cutoff knob: 0..0.7 sweeps 30 Hz .. 20 kHz; above 0.7 the filter stays open
// and the signal is driven into a soft clip (up to 4x).
inline double cutoffHz(double k) noexcept { return 30.0 * std::pow(20000.0 / 30.0, std::clamp(k, 0.0, 0.7) / 0.7); }
inline float cutoffDrive(double k) noexcept { return 1.0f + static_cast<float>(std::max(0.0, k - 0.7) / 0.3 * 3.0); }

class TexturePart {
public:
    static constexpr int kVoices = 16;

    void prepare(double rate, int maxBlock) {
        rate_ = rate;
        divider_.prepare(rate);
        for (int r = 0; r < 6; ++r) regFilter_[static_cast<std::size_t>(r)].prepare(registrations()[static_cast<std::size_t>(r)], rate);
        phaser_.prepare(rate);
        for (auto& b : bus_) b.assign(static_cast<std::size_t>(maxBlock), 0.0f);
        wt_.assign(static_cast<std::size_t>(maxBlock), 0.0f);
        for (auto& v : voices_) {
            v.amp.setRate(rate);
            v.mod.setRate(rate);
            v.swell.setRate(rate);
            v.swell.set(0.14, 0.7, 0.35, 0.3);
            v.amp.reset();
        }
        Rng r(99);
        for (auto& d : drift_) d = 0.6f * r.bipolar();
        (void)Wavetables::instance();  // built off the audio thread
    }

    void setParams(const TextureParams& p) noexcept { p_ = p; }
    void setExpression(const ExpressionSource& e) noexcept { expr_ = e; }
    void setControllers(float modWheel, float aftertouch, float bendSemis) noexcept {
        mw_ = modWheel;
        at_ = aftertouch;
        bend_ = bendSemis;
    }

    // tag: the MPE member channel of the note (0: none), see ExpressionSource.
    void noteOn(int note, float velocity, int tag = 0) noexcept {
        Voice* v = nullptr;
        for (auto& x : voices_)
            if (x.amp.active() && x.note == note && x.tag == tag && !x.amp.released()) v = &x;
        if (!v)
            for (auto& x : voices_)
                if (!x.amp.active()) { v = &x; break; }
        if (!v) {  // steal: the oldest released, else the oldest
            unsigned best = ~0u;
            for (auto& x : voices_) {
                const unsigned age = x.order + (x.amp.released() ? 0u : 0x80000000u);
                if (age < best) { best = age; v = &x; }
            }
        }
        const bool fresh = !v->amp.active();
        v->note = note;
        v->vel = velocity;
        v->order = counter_++;
        v->type = p_.type;
        v->tag = tag;
        v->exStart = true;
        if (fresh) {
            v->phase = 0.0;
            v->lp.fill(0.0f);
            // a voice of its own (MPE) starts where the shared master stands
            v->cnt = divider_.phase(note % 12, 0) * DividerBank::kWrap;
            v->filter.reset();
            v->brass.reset();
            v->mod.reset();
        }
        if (isFm(v->type)) v->fm.start(fmTypes()[static_cast<std::size_t>(v->type - 1 - Wavetables::kTables)], rate_);
        v->amp.gate(true);
        v->mod.gate(true);
        v->swell.reset();
        v->swell.gate(true);
    }

    void noteOff(int note, int tag = 0) noexcept {
        for (auto& v : voices_)
            if (v.note == note && v.tag == tag && v.amp.active() && !v.amp.released()) {
                v.amp.gate(false);
                v.mod.gate(false);
                v.swell.gate(false);
            }
    }
    void allOff() noexcept {
        for (auto& v : voices_) v.amp.reset();
    }
    int activeVoices() const noexcept {
        int n = 0;
        for (const auto& v : voices_) n += v.amp.active() ? 1 : 0;
        return n;
    }

    // Renders n samples (n <= maxBlock) into out (mono, overwritten).
    void render(float* out, int n) noexcept {
        std::fill(out, out + n, 0.0f);
        bool any = false;
        for (const auto& v : voices_) any = any || v.amp.active();
        for (int s = 0; s < n; s += kControlBlock) {
            const int m = std::min(kControlBlock, n - s);
            control(m);
            if (any) renderBlock(out + s, m);
            else std::fill(out + s, out + s + m, 0.0f);
            divider_.advance(m);  // the masters run free, played or not
        }
    }

private:
    struct Voice {
        int note = 60, type = 0, tag = 0;
        float vel = 1.0f;
        unsigned order = 0;
        Adsr amp, mod, swell;
        // strings with a pitch of their own (MPE): a master just for this voice,
        // divided like the shared ones, and a darkening low-pass per registration
        bool own = false;
        double cnt = 0.0, cinc = 0.0;
        std::array<float, 6> lp{};
        float lpG = 1.0f;
        VoiceExpression ex;
        bool exStart = true;
        double phase = 0.0;
        Zdf filter, brass;
        FmVoice fm;
        // per control block
        double inc = 0.0, pos = 0.0, posInc = 0.0;
        int level = 0;
        float gain = 1.0f;
    };

    void control(int m) noexcept {
        aniLfo_.setWave(static_cast<LfoWave>(std::clamp(p_.aniWave, 0, 4)));
        aniLfo_.setRate(lfoHz(p_.aniSpeed), rate_);
        const float aniRaw = aniLfo_.advance(m) * p_.animate;
        const float ani = aniRaw * modByScale(p_.aniBy, mw_, at_);
        vibLfo_.setRate(lfoHz(p_.vibSpeed), rate_);
        const float vibRaw = vibLfo_.advance(m) * p_.vibDepth * 0.6f;
        const float vib = vibRaw * modByScale(p_.vibBy, mw_, at_);
        cutLfo_.setWave(static_cast<LfoWave>(std::clamp(p_.cutWave, 0, 4)));
        cutLfo_.setRate(lfoHz(p_.cutSpeed), rate_);
        const float cutRaw = cutLfo_.advance(m) * p_.cutDepth;
        driftLfo_.setRate(0.07, rate_);
        const float drift = driftLfo_.advance(m);

        const double semis = bend_ + vib;
        // strings: the masters, the registration weights, the phaser
        std::array<float, 12> d{};
        for (std::size_t i = 0; i < 12; ++i) d[i] = drift_[i] * (0.6f + 0.4f * drift);
        divider_.set(semis + p_.pitch, 440.0, &d);
        const std::array<float, 12>& d0 = d;
        const RegMix mix = regMix(p_.variation + 0.5 * ani);
        std::array<float, 6> w{};
        w[static_cast<std::size_t>(mix.a)] = mix.wa;
        w[static_cast<std::size_t>(mix.b)] += mix.wb;
        for (std::size_t r = 0; r < 6; ++r) {
            wInc_[r] = (w[r] - wCur_[r]) / static_cast<float>(m);
        }
        phaser_.set(isStrings(p_.type) ? p_.depth : 0.0);

        for (auto& v : voices_) {
            v.amp.set(envSeconds(p_.attack), envSeconds(p_.decay), p_.sustain, envSeconds(p_.release));
            v.mod.set(envSeconds(p_.modAttack), envSeconds(p_.modDecay), p_.modSustain, envSeconds(p_.modRelease));
            if (!v.amp.active()) continue;
            // the note's own expression (MPE): its pressure stands in for aftertouch
            followExpression(v.ex, expr_.of(v.tag), v.exStart, m, rate_);
            v.exStart = false;
            const VoiceExpression& ex = v.ex;
            const float at = std::max(at_, ex.pressure);
            const float vAni = aniRaw * modByScale(p_.aniBy, mw_, at);
            const float vVib = vibRaw * modByScale(p_.vibBy, mw_, at);
            const float cut = cutRaw * modByScale(p_.cutBy, mw_, at);
            v.gain = (1.0f - p_.common.veloSens * (1.0f - v.vel)) * ex.level;
            const double vSemis = bend_ + vVib + ex.bend;
            const double note = v.note + p_.pitch + vSemis;
            const double hz = noteHz(note);
            if (isWavetable(v.type)) {
                v.inc = hz / rate_;
                v.level = Wavetables::levelFor(hz, rate_);
                const double env = v.mod.value();
                const double target = std::clamp(p_.variation + p_.depth * env + 0.5 * vAni, 0.0, 1.0);
                v.posInc = (target - v.pos) / m;
                const double fc = cutoffHz(p_.cutoff) *
                                  std::exp2(p_.filterEnv * env * 7.0 + cut * 2.5 + 0.5 * (v.note - 60) / 12.0 + 3.0 * ex.bright);
                v.filter.set(fc, p_.resonance, rate_);
            } else if (isFm(v.type)) {
                const float env = static_cast<float>(v.mod.value());
                const float scale = (0.15f + 1.85f * p_.variation) * (1.0f - p_.depth + p_.depth * env) *
                                    std::max(0.0f, 1.0f + 0.8f * vAni) * (0.6f + 0.4f * v.vel) * std::exp2(1.5f * ex.bright);
                v.fm.control(hz, scale, p_.feedback, v.note, m);
            } else {
                const double sw = v.swell.value();
                v.brass.set(std::min(18000.0, noteHz(v.note + static_cast<double>(ex.bend)) * (1.3 + 11.0 * sw)), 0.15, rate_);
                v.own = v.tag > 0 && expr_.mpe && expr_.mpe->on;
                if (v.own) {
                    const int pc = v.note % 12;
                    const double dc = d0[static_cast<std::size_t>(pc)] / 100.0;
                    v.cinc = noteHz(DividerBank::kTopOctave * 12 + pc + vSemis + p_.pitch + dc) / rate_;
                }
                // slide below the middle darkens the note; above it stays open
                v.lpG = ex.bright < 0.0f
                            ? static_cast<float>(1.0 - std::exp(-kTwoPi * 18000.0 * std::exp2(7.0 * ex.bright) / rate_))
                            : 1.0f;
            }
        }
    }

    void renderBlock(float* out, int m) noexcept {
        for (auto& b : bus_) std::fill(b.begin(), b.begin() + m, 0.0f);
        std::fill(wt_.begin(), wt_.begin() + m, 0.0f);
        const auto& regs = registrations();
        const Wavetables& tables = Wavetables::instance();
        const float drive = cutoffDrive(p_.cutoff);

        for (auto& v : voices_) {
            if (!v.amp.active()) continue;
            if (isStrings(v.type)) {
                const int pc = v.note % 12;
                int k[3];
                for (int f = 0; f < 3; ++f) k[f] = DividerBank::division(v.note, f - 1);
                std::array<float, 6> w = wCur_;
                for (int i = 0; i < m; ++i) {
                    float saw[3], sq[3];
                    for (int f = 0; f < 3; ++f) {
                        double ph, dt;
                        if (v.own) {
                            const double x = std::ldexp(v.cnt + v.cinc * i, -k[f]);
                            ph = x - std::floor(x);
                            dt = std::ldexp(v.cinc, -k[f]);
                        } else {
                            ph = divider_.phase(pc, k[f], i);
                            dt = divider_.increment(pc, k[f]);
                        }
                        saw[f] = sawBlep(ph, dt);
                        sq[f] = pulseBlep(ph, dt, 0.5);
                    }
                    const float a = v.amp.tick() * v.gain;
                    v.swell.tick();
                    for (std::size_t r = 0; r < 6; ++r) {
                        w[r] += wInc_[r];
                        if (w[r] <= 1e-4f) continue;
                        const Registration& reg = regs[r];
                        float s = 0.0f;
                        for (int f = 0; f < 3; ++f) s += reg.saw[f] * saw[f] + reg.sq[f] * sq[f];
                        if (reg.brass) s = v.brass.process(s).low;
                        if (v.lpG < 1.0f) s = v.lp[r] += v.lpG * (s - v.lp[r]);
                        bus_[r][static_cast<std::size_t>(i)] += s * w[r] * a;
                    }
                }
                if (v.own) {
                    v.cnt += v.cinc * m;
                    v.cnt -= DividerBank::kWrap * std::floor(v.cnt / DividerBank::kWrap);
                }
            } else if (isWavetable(v.type)) {
                const int t = v.type - 1;
                for (int i = 0; i < m; ++i) {
                    float x = tables.read(t, v.pos, v.phase, v.level);
                    v.pos += v.posInc;
                    v.phase += v.inc;
                    v.phase -= std::floor(v.phase);
                    v.mod.tick();
                    if (drive > 1.0f) x = softClip(x * drive) / softClip(drive);
                    x = v.filter.process(x).low;
                    wt_[static_cast<std::size_t>(i)] += x * v.amp.tick() * v.gain * 0.5f;
                }
            } else {
                for (int i = 0; i < m; ++i) {
                    v.mod.tick();
                    wt_[static_cast<std::size_t>(i)] += v.fm.tick() * v.amp.tick() * v.gain * 0.5f;
                }
            }
        }
        for (std::size_t r = 0; r < 6; ++r) wCur_[r] += wInc_[r] * static_cast<float>(m);
        for (int i = 0; i < m; ++i) {
            float s = wt_[static_cast<std::size_t>(i)];
            for (std::size_t r = 0; r < 6; ++r) s += regFilter_[r].process(bus_[r][static_cast<std::size_t>(i)] * 0.22f);
            out[i] = phaser_.process(s);
        }
    }

    double rate_ = 48000.0;
    TextureParams p_;
    float mw_ = 0.0f, at_ = 0.0f, bend_ = 0.0f;
    ExpressionSource expr_;
    std::array<Voice, kVoices> voices_{};
    unsigned counter_ = 0;
    DividerBank divider_;
    std::array<RegFilter, 6> regFilter_;
    StringPhaser phaser_;
    ModLfo aniLfo_, vibLfo_, cutLfo_, driftLfo_;
    std::array<float, 12> drift_{};
    std::array<float, 6> wCur_{}, wInc_{};
    std::array<std::vector<float>, 6> bus_;
    std::vector<float> wt_;
};

}  // namespace chai
