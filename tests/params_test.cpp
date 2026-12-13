// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The parameter table and the presets built on it.
#include <catch2/catch_test_macros.hpp>

#include <set>

#include "FactorySamples.h"
#include "Parameters.h"
#include "PresetBank.h"

using chaiplug::paramSpecs;

TEST_CASE("parameter ids are unique and found by id", "[params]") {
    std::set<juce::String> ids;
    for (const auto& s : paramSpecs()) {
        INFO(s.id);
        CHECK(ids.insert(s.id).second);
        CHECK(s.def >= s.min);
        CHECK(s.def <= s.max);
        CHECK(chaiplug::findSpec(s.id) == &s);
    }
    CHECK(chaiplug::indexOfSpec("no_such_parameter") == -1);
}

TEST_CASE("the sequencer steps sit in one block of four", "[params]") {
    const int first = chaiplug::indexOfSpec("seq1_on");
    REQUIRE(first >= 0);
    for (int k = 1; k <= chai::ArpParams::kSteps; ++k) {
        const juce::String p = "seq" + juce::String(k) + "_";
        CHECK(chaiplug::indexOfSpec(p + "on") == first + 4 * (k - 1));
        CHECK(chaiplug::indexOfSpec(p + "tr") == first + 4 * (k - 1) + 1);
        CHECK(chaiplug::indexOfSpec(p + "tie") == first + 4 * (k - 1) + 2);
        CHECK(chaiplug::indexOfSpec(p + "vel") == first + 4 * (k - 1) + 3);
    }
}

TEST_CASE("the default values are the init program", "[params]") {
    const chai::Program d;
    const auto p = chaiplug::programFromValues(chaiplug::defaultValues());
    CHECK(p.texture.type == d.texture.type);
    CHECK(p.texture.attack == d.texture.attack);
    CHECK(p.texture.ensemble == d.texture.ensemble);
    CHECK(p.texture.common.volume == d.texture.common.volume);
    CHECK(p.lines.common.volume == d.lines.common.volume);
    CHECK(p.lines.saw == d.lines.saw);
    CHECK(p.section.common.volume == d.section.common.volume);
    CHECK(p.fx.fx2On == d.fx.fx2On);
    CHECK(p.arp.division == d.arp.division);
    CHECK(p.arp.length == d.arp.length);
    CHECK(p.arp.steps[31].velocity == d.arp.steps[31].velocity);
    CHECK(p.volume == d.volume);
}

TEST_CASE("a value reaches its program field", "[params]") {
    auto v = chaiplug::defaultValues();
    v[static_cast<std::size_t>(chaiplug::indexOfSpec("ln_mode"))] = 2.0f;
    v[static_cast<std::size_t>(chaiplug::indexOfSpec("sc_send"))] = 2.0f;
    v[static_cast<std::size_t>(chaiplug::indexOfSpec("seq7_tr"))] = -5.0f;
    v[static_cast<std::size_t>(chaiplug::indexOfSpec("tx_channel"))] = 3.0f;
    const auto p = chaiplug::programFromValues(v);
    CHECK(p.lines.mode == chai::LinesMode::Legato);
    CHECK(p.section.common.send == chai::Send::Direct);
    CHECK(p.arp.steps[6].transpose == -5);
    CHECK(p.texture.common.channel == 3);
}

TEST_CASE("the factory samples are all there", "[params][samples]") {
    const auto& names = chaiplug::factorySampleNames();
    REQUIRE(names.size() == 20);
    CHECK(names[0] == "Violins");     // the first bank keeps its place ...
    CHECK(names[15] == "Choir Aah");  // ... and new ones come after it
    CHECK(names[16] == "Choir Ooh");
    CHECK(names[17] == "Choir Oh");
    CHECK(names[18] == "Choir Ee");
    CHECK(names[19] == "Choir Eh");
    const auto& lib = chaiplug::factorySamples();
    REQUIRE(lib.size() == names.size());
    for (std::size_t i = 0; i < lib.size(); ++i) {
        INFO(names[i]);
        CHECK(lib[i] != nullptr);
    }
    const auto& choices = chaiplug::findSpec("sc_instrument")->choices;
    CHECK(choices.size() == static_cast<int>(names.size()));
}

TEST_CASE("the factory presets load", "[params][presets]") {
    const auto& bank = chaiplug::PresetBank::factory();
    CHECK(bank.presets().size() >= 40);
    std::set<juce::String> names;
    for (const auto& p : bank.presets()) {
        INFO(p.name);
        CHECK(names.insert(p.name).second);
        CHECK(p.values.size() == paramSpecs().size());
        CHECK(!p.category.isEmpty());
    }
    // a value the preset names, and one it leaves at the default
    const int i = bank.indexOf("Ghost Choir");
    REQUIRE(i >= 0);
    const auto p = chaiplug::programFromValues(bank.presets()[static_cast<std::size_t>(i)].values);
    CHECK(p.texture.variation == 1.0f);
    CHECK(p.texture.type == 0);
}

TEST_CASE("a preset survives its JSON", "[params][presets]") {
    auto v = chaiplug::defaultValues();
    v[static_cast<std::size_t>(chaiplug::indexOfSpec("tx_type"))] = 5.0f;
    v[static_cast<std::size_t>(chaiplug::indexOfSpec("tx_variation"))] = 0.375f;
    v[static_cast<std::size_t>(chaiplug::indexOfSpec("ln_octave"))] = -2.0f;
    const auto json = chaiplug::PresetBank::toJson("Round Trip", "Test", v);
    chaiplug::PresetBank b;
    juce::String err;
    REQUIRE(b.add(json, err, true));
    REQUIRE(b.presets().size() == 1);
    const auto& back = b.presets()[0].values;
    for (std::size_t k = 0; k < v.size(); ++k) {
        INFO(paramSpecs()[k].id);
        CHECK(std::abs(back[k] - v[k]) < 1e-3f);
    }
}

TEST_CASE("bad presets are refused with a reason", "[params][presets]") {
    chaiplug::PresetBank b;
    juce::String err;
    CHECK_FALSE(b.add("not json", err));
    CHECK_FALSE(b.add(R"({"type":"program","name":"x"})", err));
    CHECK_FALSE(b.add(R"({"type":"program","name":"x","values":{"tx_type":"No Such Wave"}})", err));
    CHECK(err.contains("tx_type"));
    // an unknown parameter (from a newer version) is ignored
    CHECK(b.add(R"({"type":"program","name":"x","values":{"future_knob":1}})", err));
}

TEST_CASE("MPE settings are the setup's, not the preset's", "[params][presets]") {
    auto v = chaiplug::defaultValues();
    const int on = chaiplug::indexOfSpec("mpe_on");
    REQUIRE(on >= 0);
    CHECK(chaiplug::paramSpecs()[static_cast<std::size_t>(on)].global);
    v[static_cast<std::size_t>(on)] = 1.0f;
    const auto json = chaiplug::PresetBank::toJson("MPE Test", "Test", v);
    CHECK_FALSE(json.contains("mpe_"));
}
