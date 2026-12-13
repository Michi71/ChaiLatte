// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Arpeggiator and step sequencer, for the parts that have "Arp/Seq" on.
//
//   Arp: the held keys, in one of six orders (up, down, up-down, random,
//        as played, chord), over 1..4 octaves.
//   Seq: up to 32 steps, each on/off, tied to the next, with a transpose
//        and a velocity; every step plays the held keys (a chord follows
//        the pattern too) moved by the step's transpose.
//
// Steps follow the host's beat when it plays (so they sit on the grid),
// else a free clock at the host or program tempo. Swing delays every second
// step. Hold latches the keys until new ones are pressed after all were
// released. Events come out with their sample offset within the block.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "chai/dsp.h"
#include "chai/program.h"

namespace chai {

// quarter notes per step
inline const std::array<double, 6>& arpDivisions() {
    static const std::array<double, 6> d{1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};
    return d;
}
inline const std::array<const char*, 6>& arpDivisionNames() {
    static const std::array<const char*, 6> n{"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
    return n;
}

struct ArpEvent {
    int offset = 0;
    int note = 60;
    float velocity = 1.0f;
    bool on = true;
};

class Arp {
public:
    static constexpr int kMaxKeys = 16;
    static constexpr int kMaxSounding = 64;
    static constexpr int kMaxEvents = 256;

    void prepare(double rate) {
        rate_ = rate;
        reset();
    }
    void reset() noexcept {
        held_ = 0;
        latched_ = 0;
        sounding_ = 0;
        step_ = 0;
        index_ = 0;
        dir_ = 1;
        toNext_ = 0.0;
        running_ = false;
    }
    void setParams(const ArpParams& p) noexcept { p_ = p; }
    bool active() const noexcept { return p_.mode != ArpMode::Off; }
    int currentStep() const noexcept { return running_ ? (step_ + p_.length - 1) % std::max(1, p_.length) : -1; }

    void keyOn(int note, float vel) noexcept {
        if (p_.hold && held_ == 0) latched_ = 0;  // a new chord after all keys were up
        add(keys_, held_, note, vel);
        if (p_.hold) add(latch_, latched_, note, vel);
        lastVel_ = vel;
    }
    void keyOff(int note) noexcept { remove(keys_, held_, note); }
    void allOff() noexcept {
        held_ = 0;
        latched_ = 0;
    }

    // n samples; bpm > 0; beat: the host position in quarter notes at the
    // start of the block, negative when the host does not play. Returns the
    // number of events written to out (sorted by offset).
    int process(int n, double bpm, double beat, ArpEvent* out) noexcept {
        int count = 0;
        const Key* keys = p_.hold ? latch_.data() : keys_.data();
        const int nkeys = p_.hold ? latched_ : held_;
        const double stepQ = arpDivisions()[static_cast<std::size_t>(std::clamp(p_.division, 0, 5))];
        const double samplesPerStep = stepQ * 60.0 / std::max(20.0, bpm) * rate_;

        if (nkeys == 0) {
            if (running_) {
                stopAll(0, out, count);
                running_ = false;
            }
            // sounding notes still get their note-offs
            releaseDue(n, out, count);
            return count;
        }
        if (!running_) {
            running_ = true;
            step_ = 0;
            index_ = 0;
            dir_ = 1;
            if (beat >= 0.0) {
                const double pos = beat / stepQ;
                step_ = static_cast<int>(std::ceil(pos - 1e-9));
                toNext_ = (step_ - pos) * samplesPerStep;
            } else {
                toNext_ = 0.0;
            }
        } else if (beat >= 0.0) {
            // stay on the host's grid
            const double pos = beat / stepQ;
            const double next = std::ceil(pos - 1e-9);
            toNext_ = (next - pos) * samplesPerStep;
            step_ = static_cast<int>(next);  // the sequence follows the song position
        }

        double t = toNext_;
        while (t < n) {
            const int at = std::max(0, static_cast<int>(t));
            releaseDue(at, out, count);
            const double swing = (step_ & 1) ? p_.swing * 0.5 * samplesPerStep : 0.0;
            const int when = std::min(n - 1, static_cast<int>(t + swing));
            fire(when, samplesPerStep, keys, nkeys, out, count);
            ++step_;
            t += samplesPerStep;
        }
        toNext_ = t - n;
        releaseDue(n, out, count);
        // age the sounding notes by this block
        for (int i = 0; i < sounding_; ++i) sound_[static_cast<std::size_t>(i)].left -= n;
        std::stable_sort(out, out + count, [](const ArpEvent& a, const ArpEvent& b) { return a.offset < b.offset; });
        return count;
    }

    // Every note the arp holds, off at offset 0 (mode change, panic).
    int flush(ArpEvent* out) noexcept {
        int count = 0;
        stopAll(0, out, count);
        running_ = false;
        return count;
    }

private:
    struct Key {
        int note = 60;
        float vel = 1.0f;
    };
    struct Sounding {
        int note = 60;
        double left = 0.0;  // samples from the block start until its note-off
    };

    static void add(std::array<Key, kMaxKeys>& a, int& n, int note, float vel) noexcept {
        for (int i = 0; i < n; ++i)
            if (a[static_cast<std::size_t>(i)].note == note) return;
        if (n < kMaxKeys) a[static_cast<std::size_t>(n++)] = {note, vel};
    }
    static void remove(std::array<Key, kMaxKeys>& a, int& n, int note) noexcept {
        int j = 0;
        for (int i = 0; i < n; ++i)
            if (a[static_cast<std::size_t>(i)].note != note) a[static_cast<std::size_t>(j++)] = a[static_cast<std::size_t>(i)];
        n = j;
    }

    void emit(ArpEvent* out, int& count, ArpEvent e) noexcept {
        if (count < kMaxEvents) out[count++] = e;
    }

    void noteOn(int at, int note, float vel, double length, ArpEvent* out, int& count) noexcept {
        if (note < 0 || note > 127) return;
        // the same note sounding: end it first
        for (int i = 0; i < sounding_; ++i)
            if (sound_[static_cast<std::size_t>(i)].note == note) {
                emit(out, count, {at, note, 0.0f, false});
                sound_[static_cast<std::size_t>(i)] = sound_[static_cast<std::size_t>(--sounding_)];
                break;
            }
        emit(out, count, {at, note, vel, true});
        if (sounding_ < kMaxSounding) sound_[static_cast<std::size_t>(sounding_++)] = {note, at + std::max(1.0, length)};
    }

    void releaseDue(int upTo, ArpEvent* out, int& count) noexcept {
        for (int i = 0; i < sounding_;) {
            auto& s = sound_[static_cast<std::size_t>(i)];
            if (s.left <= upTo) {
                emit(out, count, {std::max(0, static_cast<int>(s.left)), s.note, 0.0f, false});
                s = sound_[static_cast<std::size_t>(--sounding_)];
            } else {
                ++i;
            }
        }
    }

    void stopAll(int at, ArpEvent* out, int& count) noexcept {
        for (int i = 0; i < sounding_; ++i) emit(out, count, {at, sound_[static_cast<std::size_t>(i)].note, 0.0f, false});
        sounding_ = 0;
    }

    // tie: extend the sounding notes to the next step instead of a new note
    void extend(double by) noexcept {
        for (int i = 0; i < sounding_; ++i) sound_[static_cast<std::size_t>(i)].left += by;
    }

    void fire(int at, double stepLen, const Key* keys, int nkeys, ArpEvent* out, int& count) noexcept {
        const double gateLen = std::clamp(static_cast<double>(p_.gate), 0.05, 1.0) * stepLen;
        if (p_.mode == ArpMode::Seq) {
            const int len = std::clamp(p_.length, 1, ArpParams::kSteps);
            const auto& st = p_.steps[static_cast<std::size_t>(step_ % len)];
            const auto& prev = p_.steps[static_cast<std::size_t>((step_ + len - 1) % len)];
            if (prev.tie && step_ > 0 && st.on) {
                extend(stepLen);
                return;
            }
            if (!st.on) return;
            const double length = st.tie ? stepLen * 1.02 : gateLen;
            for (int k = 0; k < nkeys; ++k)
                noteOn(at, keys[k].note + st.transpose, keys[k].vel * st.velocity, length, out, count);
            return;
        }
        // arpeggio: the key order, then the octaves
        std::array<Key, kMaxKeys> order{};
        for (int i = 0; i < nkeys; ++i) order[static_cast<std::size_t>(i)] = keys[i];
        if (p_.pattern != ArpPattern::Order)
            std::sort(order.begin(), order.begin() + nkeys, [](const Key& a, const Key& b) { return a.note < b.note; });
        const int oct = std::clamp(p_.octaves, 1, 4);
        const int total = nkeys * oct;
        if (p_.pattern == ArpPattern::Chord) {
            const int o = (step_ % oct) * 12;
            for (int k = 0; k < nkeys; ++k) noteOn(at, order[static_cast<std::size_t>(k)].note + o, order[static_cast<std::size_t>(k)].vel, gateLen, out, count);
            return;
        }
        int i = 0;
        switch (p_.pattern) {
            case ArpPattern::Up:
            case ArpPattern::Order: i = index_ % total; ++index_; break;
            case ArpPattern::Down: i = total - 1 - index_ % total; ++index_; break;
            case ArpPattern::UpDown: {
                if (total == 1) { i = 0; break; }
                const int period = 2 * total - 2;
                const int p = index_ % period;
                i = p < total ? p : period - p;
                ++index_;
                break;
            }
            case ArpPattern::Random: i = static_cast<int>(rng_.next() % static_cast<unsigned>(total)); break;
            case ArpPattern::Chord: break;
        }
        const Key& k = order[static_cast<std::size_t>(i % nkeys)];
        noteOn(at, k.note + 12 * (i / nkeys), k.vel, gateLen, out, count);
    }

    double rate_ = 48000.0;
    ArpParams p_;
    std::array<Key, kMaxKeys> keys_{}, latch_{};
    int held_ = 0, latched_ = 0;
    std::array<Sounding, kMaxSounding> sound_{};
    int sounding_ = 0;
    int step_ = 0, index_ = 0, dir_ = 1;
    double toNext_ = 0.0;
    bool running_ = false;
    float lastVel_ = 1.0f;
    Rng rng_{4242};
};

}  // namespace chai
