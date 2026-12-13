// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The whole instrument: three parts, the ensemble, the effects and the
// arpeggiator, driven by MIDI.
//
//   key ─┬─ part filter (channel, key range) ─┬─ arp on? ─ Arp ─┐
//        │                                    └─────────────────┴─ transpose ─ part
//   Texture ─ mono ─┐
//   Section ─ send ─┴─ Ensemble ─ stereo ─┐
//   Section ─ stereo ──────────────────────┼─ volume, pan ─ FX 1 / FX 2 / direct
//   Lines ─ stereo ────────────────────────┘
//
// Real-time safe: nothing allocates after prepare(). Parameters arrive once
// per block as a whole Program (setProgram).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "chai/arp.h"
#include "chai/effects.h"
#include "chai/ensemble.h"
#include "chai/lines.h"
#include "chai/program.h"
#include "chai/section.h"
#include "chai/texture.h"

namespace chai {

class Engine {
public:
    static constexpr int kChunk = 256;  // internal block: effects and arp run per chunk

    Engine() = default;
    // the parts look up expression through pointers into the engine itself
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(Engine&&) = delete;
    enum Part { kTexture = 0, kLines = 1, kSection = 2, kParts = 3 };

    void prepare(double rate) {
        rate_ = rate;
        texture_.prepare(rate, kChunk);
        lines_.prepare(rate);
        section_.prepare(rate);
        ensemble_.prepare(rate);
        ensembleSection_.prepare(rate);
        effects_.prepare(rate, kChunk);
        arp_.prepare(rate);
        for (auto* b : {&tex_, &texL_, &texR_, &linL_, &linR_, &secL_, &secR_, &ens_, &f1L_, &f1R_, &f2L_, &f2R_, &dL_, &dR_})
            b->assign(static_cast<std::size_t>(kChunk), 0.0f);
        for (auto& p : playing_) p.fill(-1);
        held_.fill(false);
        sustained_.fill(false);
        pedal_ = false;
        resetExpression();
        const ExpressionSource src{&expr_, &p_.mpe};
        texture_.setExpression(src);
        lines_.setExpression(src);
        section_.setExpression(src);
        prepared_ = true;
    }

    // The sampled multisounds (owned by the caller, alive while the engine plays).
    void setLibrary(const Library* lib) noexcept {
        lib_ = lib;
        section_.setLibrary(lib);
    }
    const Library* library() const noexcept { return lib_; }

    void setProgram(const Program& p) noexcept {
        const bool arpWas = p_.arp.mode != ArpMode::Off;
        // held keys are kept by member channel only with MPE on: switching it
        // over would leave their note-offs nowhere to go, so the keys let go
        const bool mpeFlip = p.mpe.on != p_.mpe.on;
        p_ = p;
        if (mpeFlip) releaseKeys();
        texture_.setParams(p.texture);
        lines_.setParams(p.lines);
        section_.setParams(p.section);
        ensemble_.set(p.texture.ensembleType, p.texture.ensemble);
        ensembleSection_.set(p.texture.ensembleType, std::max(0.35f, p.texture.ensemble));
        effects_.set(p.fx);
        arp_.setParams(p.arp);
        if (arpWas && p.arp.mode == ArpMode::Off) flushArp_ = true;
    }
    const Program& program() const noexcept { return p_; }

    // Host tempo (bpm <= 0: the program's) and song position in quarter
    // notes at the start of the next render (negative: the host is stopped).
    void setTransport(double bpm, double beat) noexcept {
        bpm_ = bpm;
        beat_ = beat;
    }

    // ---- MIDI (call between renders; the plugin splits its blocks at events)
    // channel 1..16. With MPE on, a note on a member channel (2..16) carries
    // that channel's bend, pressure and slide for as long as it sounds.
    void noteOn(int channel, int note, float velocity) {
        if (velocity <= 0.0f) {
            noteOff(channel, note);
            return;
        }
        note = std::clamp(note, 0, 127);
        const int tag = memberChannel(channel);
        const int key = keyOf(tag, note);
        held_[static_cast<std::size_t>(key)] = true;
        sustained_[static_cast<std::size_t>(key)] = false;
        if (tag > 0) {
            const auto t = static_cast<std::size_t>(tag);
            if (stale_[t]) expr_[t].pressure = -1.0f;  // none since the channel's last note
            stale_[t] = false;
        }
        bool toArp = false;
        for (int part = 0; part < kParts; ++part) {
            const PartCommon& c = common(part);
            if (!accepts(c, channel, note)) continue;
            if (c.arp && arp_.active()) {
                toArp = true;
                arpParts_[static_cast<std::size_t>(part)] = true;
                continue;
            }
            startNote(part, key, note + c.transpose, velocity, tag);
        }
        if (toArp) arp_.keyOn(note, velocity);
        lastChannel_ = channel;
    }

    void noteOff(int channel, int note) {
        note = std::clamp(note, 0, 127);
        const int tag = memberChannel(channel);
        if (tag > 0) stale_[static_cast<std::size_t>(tag)] = true;
        const int key = keyOf(tag, note);
        held_[static_cast<std::size_t>(key)] = false;
        arp_.keyOff(note);
        if (pedal_) {
            sustained_[static_cast<std::size_t>(key)] = true;
            return;
        }
        release(key);
    }

    void sustainPedal(bool down) {
        pedal_ = down;
        if (down) return;
        for (int k = 0; k < kKeys; ++k)
            if (sustained_[static_cast<std::size_t>(k)] && !held_[static_cast<std::size_t>(k)]) {
                sustained_[static_cast<std::size_t>(k)] = false;
                release(k);
            }
    }

    void modWheel(float v) noexcept { mw_ = std::clamp(v, 0.0f, 1.0f); }
    void aftertouch(float v) noexcept { at_ = std::clamp(v, 0.0f, 1.0f); }
    void pitchBend(float v) noexcept { bend_ = std::clamp(v, -1.0f, 1.0f); }  // -1..1

    // MPE member channel expression (channel 2..16; others are ignored):
    // bend -1..1 of the MPE bend range, pressure and slide (CC 74) 0..1.
    void channelBend(int channel, float v) noexcept {
        if (channel >= 2 && channel <= 16) expr_[static_cast<std::size_t>(channel)].bend = std::clamp(v, -1.0f, 1.0f);
    }
    void channelPressure(int channel, float v) noexcept {
        if (channel < 2 || channel > 16) return;
        expr_[static_cast<std::size_t>(channel)].pressure = std::clamp(v, 0.0f, 1.0f);
        stale_[static_cast<std::size_t>(channel)] = false;
    }
    void channelSlide(int channel, float v) noexcept {
        if (channel >= 2 && channel <= 16) expr_[static_cast<std::size_t>(channel)].slide = std::clamp(v, 0.0f, 1.0f);
    }
    bool mpe() const noexcept { return p_.mpe.on; }
    float modWheelValue() const noexcept { return mw_; }

    void allNotesOff() noexcept {
        texture_.allOff();
        lines_.allOff();
        section_.allOff();
        arp_.allOff();
        for (auto& p : playing_) p.fill(-1);
        held_.fill(false);
        sustained_.fill(false);
        arpParts_.fill(false);
        flushArp_ = true;
        resetExpression();
    }

    int arpStep() const noexcept { return arp_.currentStep(); }
    int textureVoices() const noexcept { return texture_.activeVoices(); }

    // Renders n samples, overwriting l and r.
    void render(float* l, float* r, int n) noexcept {
        if (!prepared_) {
            std::fill(l, l + n, 0.0f);
            std::fill(r, r + n, 0.0f);
            return;
        }
        int done = 0;
        while (done < n) {
            const int m = std::min(kChunk, n - done);
            renderChunk(l + done, r + done, m);
            done += m;
            if (beat_ >= 0.0) beat_ += m / rate_ * tempo() / 60.0;
        }
    }

private:
    const PartCommon& common(int part) const noexcept {
        switch (part) {
            case kTexture: return p_.texture.common;
            case kLines: return p_.lines.common;
            default: return p_.section.common;
        }
    }
    // With MPE on, every channel belongs to the zone: the parts' own channels
    // do not apply.
    bool accepts(const PartCommon& c, int channel, int note) const noexcept {
        return (p_.mpe.on || c.channel == 0 || c.channel == channel) && note >= c.minNote && note <= c.maxNote;
    }
    int memberChannel(int channel) const noexcept { return p_.mpe.on && channel >= 2 && channel <= 16 ? channel : 0; }
    // held keys: by note, and with MPE by member channel too, so that the same
    // note on two channels (two rows of a grid controller) sounds twice
    static constexpr int kKeys = 17 * 128;
    static int keyOf(int tag, int note) noexcept { return tag * 128 + note; }
    void resetExpression() noexcept {
        expr_.fill(NoteExpression{});
        stale_.fill(true);
    }
    double tempo() const noexcept { return bpm_ > 0.0 ? bpm_ : static_cast<double>(p_.arp.tempo); }

    void startNote(int part, int key, int note, float vel, int tag = 0) noexcept {
        note = std::clamp(note, 0, 127);
        auto& slot = playing_[static_cast<std::size_t>(part)][static_cast<std::size_t>(key)];
        auto& slotTag = playingTag_[static_cast<std::size_t>(part)][static_cast<std::size_t>(key)];
        if (slot >= 0 && (slot != note || slotTag != tag)) stopNote(part, slot, slotTag);
        slot = note;
        slotTag = tag;
        const float v = std::clamp(vel, 0.0f, 1.0f);
        switch (part) {
            case kTexture: texture_.noteOn(note, v, tag); break;
            case kLines: lines_.noteOn(note, v, tag); break;
            default: section_.noteOn(note, v, tag); break;
        }
    }
    void stopNote(int part, int note, int tag = 0) noexcept {
        switch (part) {
            case kTexture: texture_.noteOff(note, tag); break;
            case kLines: lines_.noteOff(note, tag); break;
            default: section_.noteOff(note, tag); break;
        }
    }
    // every sounding key goes into its release (the arp keeps its own keys)
    void releaseKeys() noexcept {
        for (int k = 0; k < kKeys; ++k) release(k);
        held_.fill(false);
        sustained_.fill(false);
    }
    void release(int key) noexcept {
        for (int part = 0; part < kParts; ++part) {
            auto& slot = playing_[static_cast<std::size_t>(part)][static_cast<std::size_t>(key)];
            if (slot < 0) continue;
            stopNote(part, slot, playingTag_[static_cast<std::size_t>(part)][static_cast<std::size_t>(key)]);
            slot = -1;
        }
    }

    // arp notes go to every part that has the arp on and takes the note
    void arpEvent(const ArpEvent& e) noexcept {
        for (int part = 0; part < kParts; ++part) {
            const PartCommon& c = common(part);
            if (!c.arp || !arpParts_[static_cast<std::size_t>(part)]) continue;
            const int note = std::clamp(e.note + c.transpose, 0, 127);
            if (e.on) {
                switch (part) {
                    case kTexture: texture_.noteOn(note, e.velocity); break;
                    case kLines: lines_.noteOn(note, e.velocity); break;
                    default: section_.noteOn(note, e.velocity); break;
                }
            } else {
                stopNote(part, note);
            }
        }
    }

    void renderChunk(float* outL, float* outR, int n) noexcept {
        // controllers into the parts
        texture_.setControllers(mw_, at_, bend_ * static_cast<float>(p_.texture.common.bendRange));
        lines_.setControllers(mw_, bend_ * static_cast<float>(p_.lines.common.bendRange));
        section_.setControllers(mw_, bend_ * static_cast<float>(p_.section.common.bendRange));

        for (auto* b : {&f1L_, &f1R_, &f2L_, &f2R_, &dL_, &dR_}) std::fill(b->begin(), b->begin() + n, 0.0f);

        int count = 0;
        if (flushArp_) {
            count = arp_.flush(events_.data());
            for (int i = 0; i < count; ++i) arpEvent(events_[static_cast<std::size_t>(i)]);
            flushArp_ = false;
            count = 0;
        }
        if (arp_.active()) count = arp_.process(n, tempo(), beat_, events_.data());

        int pos = 0, e = 0;
        while (pos < n) {
            while (e < count && events_[static_cast<std::size_t>(e)].offset <= pos) arpEvent(events_[static_cast<std::size_t>(e++)]);
            const int next = e < count ? std::min(n, std::max(pos + 1, events_[static_cast<std::size_t>(e)].offset)) : n;
            renderParts(pos, next - pos);
            pos = next;
        }
        while (e < count) arpEvent(events_[static_cast<std::size_t>(e++)]);

        effects_.process(f1L_.data(), f1R_.data(), f2L_.data(), f2R_.data(), dL_.data(), dR_.data(), n);
        const auto master = static_cast<float>(p_.volume * p_.volume);
        for (int i = 0; i < n; ++i) {
            outL[i] = dL_[static_cast<std::size_t>(i)] * master;
            outR[i] = dR_[static_cast<std::size_t>(i)] * master;
        }
    }

    // renders [at, at + m) of the chunk into the send buses
    void renderParts(int at, int m) noexcept {
        float* tex = tex_.data();
        float* tl = texL_.data();
        float* tr = texR_.data();
        texture_.render(tex, m);
        std::fill(secL_.begin(), secL_.begin() + m, 0.0f);
        std::fill(secR_.begin(), secR_.begin() + m, 0.0f);
        std::fill(ens_.begin(), ens_.begin() + m, 0.0f);
        section_.render(secL_.data(), secR_.data(), ens_.data(), m);
        // the section's share for the ensemble: an ensemble of its own, set like the texture's
        if (p_.section.ensemble > 0.0f) ensembleSection_.process(ens_.data(), secL_.data(), secR_.data(), m);
        std::fill(tl, tl + m, 0.0f);
        std::fill(tr, tr + m, 0.0f);
        ensemble_.process(tex, tl, tr, m);
        std::fill(linL_.begin(), linL_.begin() + m, 0.0f);
        std::fill(linR_.begin(), linR_.begin() + m, 0.0f);
        lines_.render(linL_.data(), linR_.data(), m);

        mix(tl, tr, p_.texture.common, at, m, p_.texture.common.volume);
        mix(secL_.data(), secR_.data(), p_.section.common, at, m, p_.section.common.volume);
        mix(linL_.data(), linR_.data(), p_.lines.common, at, m, p_.lines.common.volume, false);
    }

    void mix(const float* l, const float* r, const PartCommon& c, int at, int m, float volume, bool pan = true) noexcept {
        const float g = volume * volume;
        float gl = g, gr = g;
        if (pan) {
            const float p = std::clamp(c.pan, -1.0f, 1.0f);
            gl *= std::min(1.0f, 1.0f - p);
            gr *= std::min(1.0f, 1.0f + p);
        }
        float *bl = nullptr, *br = nullptr;
        switch (c.send) {
            case Send::Fx1: bl = f1L_.data(); br = f1R_.data(); break;
            case Send::Fx2: bl = f2L_.data(); br = f2R_.data(); break;
            case Send::Direct: bl = dL_.data(); br = dR_.data(); break;
        }
        for (int i = 0; i < m; ++i) {
            bl[at + i] += l[i] * gl;
            br[at + i] += r[i] * gr;
        }
    }

    double rate_ = 48000.0;
    bool prepared_ = false;
    Program p_;
    const Library* lib_ = nullptr;
    TexturePart texture_;
    LinesPart lines_;
    SectionPart section_;
    Ensemble ensemble_, ensembleSection_;
    Effects effects_;
    Arp arp_;
    std::array<ArpEvent, Arp::kMaxEvents> events_{};
    bool flushArp_ = false;
    std::array<bool, kParts> arpParts_{};
    std::array<std::array<int, kKeys>, kParts> playing_{};  // key -> sounding note per part, -1: none
    std::array<std::array<int, kKeys>, kParts> playingTag_{};  // and its MPE member channel
    ExpressionTable expr_{};
    std::array<bool, 17> stale_{};  // no pressure since the channel's last note-off
    std::array<bool, kKeys> held_{}, sustained_{};
    bool pedal_ = false;
    float mw_ = 0.0f, at_ = 0.0f, bend_ = 0.0f;
    int lastChannel_ = 1;
    double bpm_ = 0.0, beat_ = -1.0;
    std::vector<float> tex_, texL_, texR_, linL_, linR_, secL_, secR_, ens_, f1L_, f1R_, f2L_, f2R_, dL_, dR_;
};

}  // namespace chai
