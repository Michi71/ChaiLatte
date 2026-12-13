// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The engine without the plugin: every Texture type sounds and stays finite,
// parts route by key range, the arpeggiator and sequencer play.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include <chai/engine.h>
#include <chai/strings.h>
#include <chai/wavetable.h>

namespace {
struct Stats {
    float peak = 0.0f;
    double rms = 0.0;
    bool finite = true;
};

// Plays a chord for `seconds` (then releases it for half a second).
Stats play(chai::Engine& e, std::initializer_list<int> notes, double seconds, double rate = 48000.0) {
    std::vector<float> l(512), r(512);
    Stats s;
    double sum = 0.0;
    long count = 0;
    for (int n : notes) e.noteOn(1, n, 0.8f);
    const auto run = [&](double secs) {
        for (int done = 0; done < static_cast<int>(secs * rate); done += 512) {
            e.render(l.data(), r.data(), 512);
            for (int i = 0; i < 512; ++i) {
                const float x = l[static_cast<std::size_t>(i)], y = r[static_cast<std::size_t>(i)];
                s.finite = s.finite && std::isfinite(x) && std::isfinite(y);
                s.peak = std::max({s.peak, std::abs(x), std::abs(y)});
                sum += static_cast<double>(x) * x + static_cast<double>(y) * y;
                count += 2;
            }
        }
    };
    run(seconds);
    for (int n : notes) e.noteOff(1, n);
    run(0.5);
    s.rms = std::sqrt(sum / static_cast<double>(std::max(1L, count)));
    return s;
}
}  // namespace

TEST_CASE("every texture type sounds, finite and not too loud", "[engine]") {
    const int types = 1 + chai::Wavetables::kTables + static_cast<int>(chai::fmTypes().size());
    for (int t = 0; t < types; ++t) {
        chai::Engine e;
        e.prepare(48000.0);
        chai::Program p;
        p.texture.type = t;
        p.texture.attack = 0.1f;
        p.texture.variation = 0.3f;
        e.setProgram(p);
        const auto s = play(e, {48, 55, 60, 64}, 1.0);
        INFO("type " << t);
        CHECK(s.finite);
        CHECK(s.rms > 0.005);
        CHECK(s.peak < 1.5f);
    }
}

TEST_CASE("every string registration sounds", "[engine]") {
    for (int i = 0; i <= 10; ++i) {
        chai::Engine e;
        e.prepare(44100.0);
        chai::Program p;
        p.texture.variation = static_cast<float>(i) / 10.0f;
        p.texture.attack = 0.1f;
        e.setProgram(p);
        const auto s = play(e, {48, 60, 67}, 0.8, 44100.0);
        INFO("variation " << p.texture.variation);
        CHECK(s.finite);
        CHECK(s.rms > 0.005);
    }
}

TEST_CASE("the divider bank gives every octave the same pitch class", "[engine]") {
    // the top-octave masters divided down: note 69 one octave below 81
    CHECK(chai::DividerBank::division(81, 0) + 1 == chai::DividerBank::division(69, 0));
    CHECK(chai::DividerBank::division(60, -1) == chai::DividerBank::division(48, 0));
}

TEST_CASE("a part outside its key range stays silent", "[engine]") {
    chai::Engine e;
    e.prepare(48000.0);
    chai::Program p;
    p.texture.common.minNote = 72;
    e.setProgram(p);
    CHECK(play(e, {48, 60}, 0.5).rms < 1e-6);
    CHECK(play(e, {76}, 0.5).rms > 0.001);
}

TEST_CASE("lines and section are silent in the init program and sound when raised", "[engine]") {
    chai::Engine e;
    e.prepare(48000.0);
    chai::Program p;
    p.texture.common.volume = 0.0f;
    e.setProgram(p);
    CHECK(play(e, {60}, 0.3).rms < 1e-6);
    p.lines.common.volume = 0.8f;
    e.setProgram(p);
    const auto s = play(e, {60}, 0.5);
    CHECK(s.finite);
    CHECK(s.rms > 0.003);
}

TEST_CASE("the arpeggiator steps through held notes", "[engine]") {
    chai::Engine e;
    e.prepare(48000.0);
    chai::Program p;
    p.texture.common.arp = true;
    p.texture.attack = 0.0f;
    p.arp.mode = chai::ArpMode::Arp;
    p.arp.tempo = 120.0f;
    e.setProgram(p);
    e.setTransport(0.0, -1.0);
    std::vector<float> l(512), r(512);
    e.noteOn(1, 60, 0.8f);
    e.noteOn(1, 64, 0.8f);
    std::vector<int> steps;
    for (int b = 0; b < 200; ++b) {
        e.render(l.data(), r.data(), 512);
        steps.push_back(e.arpStep());
    }
    int changes = 0;
    for (std::size_t i = 1; i < steps.size(); ++i) changes += steps[i] != steps[i - 1];
    CHECK(changes > 8);  // 2 s of 16ths at 120 bpm: 16 steps
    CHECK(e.textureVoices() <= 2);
}

TEST_CASE("all notes off silences every part", "[engine]") {
    chai::Engine e;
    e.prepare(48000.0);
    chai::Program p;
    p.lines.common.volume = 0.8f;
    e.setProgram(p);
    std::vector<float> l(512), r(512);
    e.noteOn(1, 60, 1.0f);
    for (int b = 0; b < 20; ++b) e.render(l.data(), r.data(), 512);
    e.allNotesOff();
    for (int b = 0; b < 400; ++b) e.render(l.data(), r.data(), 512);  // the reverb tail runs out
    CHECK(e.textureVoices() == 0);
}
