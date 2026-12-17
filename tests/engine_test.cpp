// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The engine without the plugin: every Texture type sounds and stays finite,
// parts route by key range, the arpeggiator and sequencer play.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include <chai/engine.h>
#include <chai/fx/limiter.h>
#include <chai/keymap.h>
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

namespace {
// MPE tests: a program with only the given part sounding, dry.
chai::Program mpeProgram(bool texture) {
    chai::Program p;
    p.mpe.on = true;
    p.mpe.bendRange = 24;
    p.fx.fx2On = false;
    p.texture.ensemble = 0.0f;
    p.texture.release = 0.0f;
    if (!texture) {
        p.texture.common.volume = 0.0f;
        p.lines.common.volume = 0.8f;
    }
    return p;
}

// Upward zero crossings of the left output per second, after a settling time.
double crossingsPerSecond(chai::Engine& e) {
    std::vector<float> l(512), r(512);
    for (int i = 0; i < 30; ++i) e.render(l.data(), r.data(), 512);
    int n = 0;
    float last = 0.0f;
    const int blocks = 47;  // ~0.5 s
    for (int b = 0; b < blocks; ++b) {
        e.render(l.data(), r.data(), 512);
        for (float x : l) {
            n += last <= 0.0f && x > 0.0f ? 1 : 0;
            last = x;
        }
    }
    return n / (blocks * 512 / 48000.0);
}

double level(chai::Engine& e) {
    std::vector<float> l(512), r(512);
    for (int i = 0; i < 20; ++i) e.render(l.data(), r.data(), 512);
    double sum = 0.0;
    for (int i = 0; i < 20; ++i) {
        e.render(l.data(), r.data(), 512);
        for (float x : l) sum += static_cast<double>(x) * x;
    }
    return std::sqrt(sum / (20.0 * 512.0));
}
}  // namespace

TEST_CASE("MPE: a member channel's bend moves only its own note", "[engine][mpe]") {
    for (const bool texture : {true, false}) {
        INFO((texture ? "texture strings" : "lines"));
        chai::Engine e;
        e.prepare(48000.0);
        e.setProgram(mpeProgram(texture));
        e.noteOn(2, 57, 0.8f);
        const double before = crossingsPerSecond(e);
        e.channelBend(2, 0.5f);  // half of 24 semitones: an octave up
        const double after = crossingsPerSecond(e);
        CHECK(after / before > 1.8);
        CHECK(after / before < 2.2);
        // a bend on another channel leaves the note alone
        e.channelBend(2, 0.0f);
        e.channelBend(3, 0.5f);
        const double other = crossingsPerSecond(e);
        CHECK(other / before > 0.9);
        CHECK(other / before < 1.1);
    }
}

TEST_CASE("MPE off: member channels are ordinary channels", "[engine][mpe]") {
    chai::Engine e;
    e.prepare(48000.0);
    auto p = mpeProgram(false);
    p.mpe.on = false;
    e.setProgram(p);
    e.noteOn(2, 57, 0.8f);
    const double before = crossingsPerSecond(e);
    e.channelBend(2, 0.5f);
    const double after = crossingsPerSecond(e);
    CHECK(after / before > 0.9);
    CHECK(after / before < 1.1);
}

TEST_CASE("MPE: the same note on two channels sounds twice and ends apart", "[engine][mpe]") {
    chai::Engine e;
    e.prepare(48000.0);
    e.setProgram(mpeProgram(true));
    std::vector<float> l(512), r(512);
    e.noteOn(2, 60, 0.8f);
    e.noteOn(3, 60, 0.8f);
    e.render(l.data(), r.data(), 512);
    CHECK(e.textureVoices() == 2);
    e.noteOff(2, 60);
    for (int i = 0; i < 40; ++i) e.render(l.data(), r.data(), 512);
    CHECK(e.textureVoices() == 1);
    e.noteOff(3, 60);
    for (int i = 0; i < 40; ++i) e.render(l.data(), r.data(), 512);
    CHECK(e.textureVoices() == 0);
}

TEST_CASE("MPE: pressure sets the level of its note", "[engine][mpe]") {
    for (const bool texture : {true, false}) {
        INFO((texture ? "texture strings" : "lines"));
        chai::Engine e;
        e.prepare(48000.0);
        auto p = mpeProgram(texture);
        p.mpe.pressure = 1.0f;
        e.setProgram(p);
        e.noteOn(2, 60, 0.8f);
        const double none = level(e);  // no pressure sent: full level
        e.channelPressure(2, 0.0f);
        const double soft = level(e);
        e.channelPressure(2, 1.0f);
        const double hard = level(e);
        CHECK(none > 1e-3);
        CHECK(soft < hard * 0.05);
        CHECK(hard > none * 0.8);
    }
}

TEST_CASE("MPE: switching it while keys are held leaves no note hanging", "[engine][mpe]") {
    for (const bool on : {true, false}) {
        INFO((on ? "on -> off" : "off -> on"));
        chai::Engine e;
        e.prepare(48000.0);
        auto p = mpeProgram(true);
        p.mpe.on = on;
        e.setProgram(p);
        std::vector<float> l(512), r(512);
        e.noteOn(5, 60, 0.8f);
        e.render(l.data(), r.data(), 512);
        REQUIRE(e.textureVoices() == 1);
        p.mpe.on = !on;
        e.setProgram(p);
        e.noteOff(5, 60);
        for (int i = 0; i < 40; ++i) e.render(l.data(), r.data(), 512);
        CHECK(e.textureVoices() == 0);
    }
}

TEST_CASE("MPE: an unbent string voice of its own sounds like the shared one", "[engine][mpe]") {
    // the same note, once from the shared divider (MPE off), once from a
    // voice that runs its own counter (MPE on, member channel, no bend)
    const auto render = [](bool mpe) {
        chai::Engine e;
        e.prepare(48000.0);
        auto p = mpeProgram(true);
        p.mpe.on = mpe;
        p.mpe.pressure = 0.0f;
        p.mpe.slide = 0.0f;
        e.setProgram(p);
        std::vector<float> l(512), r(512), out;
        for (int i = 0; i < 8; ++i) e.render(l.data(), r.data(), 512);  // the masters run on
        e.noteOn(2, 60, 0.8f);
        for (int i = 0; i < 8; ++i) {
            e.render(l.data(), r.data(), 512);
            out.insert(out.end(), l.begin(), l.end());
        }
        return out;
    };
    const auto shared = render(false), own = render(true);
    double diff = 0.0, sum = 0.0;
    for (std::size_t i = 0; i < shared.size(); ++i) {
        diff += std::abs(static_cast<double>(shared[i]) - own[i]);
        sum += std::abs(static_cast<double>(shared[i]));
    }
    REQUIRE(sum > 1.0);
    CHECK(diff / sum < 0.05);
}

TEST_CASE("MPE: Lines mono falls back to a held key with that key's own bend", "[engine][mpe]") {
    chai::Engine e;
    e.prepare(48000.0);
    auto p = mpeProgram(false);
    p.lines.mode = chai::LinesMode::Mono;
    e.setProgram(p);
    e.noteOn(2, 57, 0.8f);
    const double plain = crossingsPerSecond(e);
    e.channelBend(2, 0.5f);  // the held A3 bends an octave up
    e.noteOn(3, 64, 0.8f);   // a newer key on another channel sounds
    e.noteOff(3, 64);        // ... and lets go: back to the bent A3
    const double back = crossingsPerSecond(e);
    CHECK(back / plain > 1.8);
    CHECK(back / plain < 2.2);
}

TEST_CASE("the keyboard map shows where a program plays", "[engine][keymap]") {
    chai::Instrument choir;
    chai::Zone z;
    z.loKey = 43;
    z.hiKey = 98;
    choir.zones.push_back(z);

    chai::Program p;
    p.texture.common.volume = 0.0f;
    p.lines.common.volume = 0.0f;
    p.section.common.volume = 0.7f;
    auto k = chai::playableKeys(p, &choir);
    CHECK_FALSE(k[42]);
    CHECK(k[43]);
    CHECK(k[98]);
    CHECK_FALSE(k[99]);

    // the octave and the transpose move the zones on the keyboard
    p.section.octave = 1;
    k = chai::playableKeys(p, &choir);
    CHECK(k[31]);
    CHECK_FALSE(k[30]);
    CHECK_FALSE(k[87]);
    p.section.octave = 0;
    p.section.common.transpose = -12;
    k = chai::playableKeys(p, &choir);
    CHECK(k[55]);
    CHECK_FALSE(k[54]);

    // the part's key range cuts it
    p.section.common.transpose = 0;
    p.section.common.maxNote = 60;
    k = chai::playableKeys(p, &choir);
    CHECK(k[60]);
    CHECK_FALSE(k[61]);

    // a silent part plays nothing; Texture and Lines play every key they take
    p.section.common.volume = 0.0f;
    CHECK(chai::playableKeys(p, &choir) == chai::KeyMap{});
    p.lines.common.volume = 0.6f;
    p.lines.common.minNote = 36;
    k = chai::playableKeys(p, &choir);
    CHECK_FALSE(k[35]);
    CHECK(k[36]);
    CHECK(k[127]);
    CHECK_FALSE(chai::playableKeys(p, nullptr)[0]);
}

namespace {
std::vector<float> limiterSine(double freq, int n, float amp) {
    std::vector<float> x(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) x[static_cast<std::size_t>(i)] = amp * static_cast<float>(std::sin(2.0 * 3.14159265358979 * freq * i / 48000.0));
    return x;
}
}  // namespace

TEST_CASE("limiter: below the ceiling it is a pure delay", "[fx][limiter]") {
    chai::fx::Limiter lim;
    lim.prepare(48000.0);
    const int d = lim.latency();
    CHECK(d == 72);  // 1.5 ms at 48 kHz
    auto l = limiterSine(440.0, 4800, 0.8f), r = limiterSine(660.0, 4800, 0.8f);  // -1.9 dBFS: under -1
    const auto il = l, ir = r;
    lim.process(l.data(), r.data(), 4800);
    for (int i = d; i < 4800; ++i) {
        REQUIRE(l[static_cast<std::size_t>(i)] == il[static_cast<std::size_t>(i - d)]);
        REQUIRE(r[static_cast<std::size_t>(i)] == ir[static_cast<std::size_t>(i - d)]);
    }
}

TEST_CASE("limiter: peaks above the ceiling are turned down, never past it, on both channels alike", "[fx][limiter]") {
    chai::fx::Limiter lim;
    lim.prepare(48000.0);
    // A sine at +6 dBFS with a single +12 dBFS spike on the right.
    auto l = limiterSine(220.0, 48000, 2.0f), r = limiterSine(330.0, 48000, 1.0f);
    r[20000] = 4.0f;
    const auto il = l, ir = r;
    lim.process(l.data(), r.data(), 48000);
    float peak = 0.0f;
    for (std::size_t i = 0; i < l.size(); ++i) peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
    CHECK(peak <= chai::fx::Limiter::kCeiling * 1.0001f);
    CHECK(peak > 0.85f);  // and it does not pump far below
    // When the spike comes out, both channels get its gain.
    const std::size_t at = 20000 + 72;
    const float gr = r[at] / ir[20000];
    CHECK(gr == Catch::Approx(chai::fx::Limiter::kCeiling / 4.0f).margin(1e-3));
    if (std::abs(il[20000]) > 0.1f) CHECK(l[at] / il[20000] == Catch::Approx(gr).margin(1e-4));
}

TEST_CASE("limiter: switched off it still delays, so the latency never changes", "[fx][limiter]") {
    chai::fx::Limiter lim;
    lim.prepare(48000.0);
    lim.setOn(false);
    auto l = limiterSine(220.0, 4800, 2.0f), r = l;
    const auto in = l;
    lim.process(l.data(), r.data(), 4800);
    for (int i = lim.latency(); i < 4800; ++i)
        REQUIRE(l[static_cast<std::size_t>(i)] == in[static_cast<std::size_t>(i - lim.latency())]);
}

TEST_CASE("limiter: recovers after a peak", "[fx][limiter]") {
    chai::fx::Limiter lim;
    lim.prepare(48000.0);
    std::vector<float> l(48000, 0.5f), r = l;
    l[1000] = r[1000] = 4.0f;  // one huge spike
    lim.process(l.data(), r.data(), 48000);
    CHECK(std::abs(l[1072]) <= chai::fx::Limiter::kCeiling * 1.0001f);  // the spike was limited
    CHECK(l[1100] < 0.4f);                                                // the gain then recovers slowly ...
    CHECK(lim.gain() == Catch::Approx(1.0f).margin(1e-3));                // ... back to unity a second later
    CHECK(l[47999] == Catch::Approx(0.5f).margin(1e-3));
}

TEST_CASE("limiter: safe before prepare, non-finite input becomes silence", "[fx][limiter]") {
    chai::fx::Limiter unprepared;
    std::vector<float> l(64, 2.0f), r = l;
    unprepared.process(l.data(), r.data(), 64);  // passes through
    CHECK(l[10] == 2.0f);

    chai::fx::Limiter lim;
    lim.prepare(48000.0);
    std::vector<float> a(4800, 0.5f), b = a;
    a[100] = std::numeric_limits<float>::infinity();
    b[200] = std::numeric_limits<float>::quiet_NaN();
    lim.process(a.data(), b.data(), 4800);
    for (std::size_t i = 0; i < a.size(); ++i) {
        REQUIRE(std::isfinite(a[i]));
        REQUIRE(std::isfinite(b[i]));
    }
    CHECK(a[4799] == Catch::Approx(0.5f));
}
