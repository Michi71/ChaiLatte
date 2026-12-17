// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Plugin-level checks: the processor as a host would see it.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace {
// Renders `blocks` blocks after a note-on; returns the peak (or -1 on NaN).
float render(ChaiLatteProcessor& p, int blocks, int note = 60) {
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.9f), 17);
    float peak = 0.0f;
    for (int b = 0; b < blocks; ++b) {
        p.processBlock(buf, midi);
        midi.clear();
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i) {
                const float x = buf.getSample(c, i);
                if (!std::isfinite(x)) return -1.0f;
                peak = std::max(peak, std::abs(x));
            }
    }
    return peak;
}
}  // namespace

TEST_CASE("processor reports its name and stereo output", "[plugin]") {
    ChaiLatteProcessor p;
    CHECK(p.getName() == juce::String("Chai Latte"));
    CHECK(p.getTotalNumOutputChannels() == 2);
    CHECK(p.acceptsMidi());
    CHECK(p.getNumPrograms() == static_cast<int>(p.bank().presets().size()));
}

TEST_CASE("processor plays the init sound", "[plugin]") {
    ChaiLatteProcessor p;
    p.prepareToPlay(48000.0, 512);
    CHECK(render(p, 40) > 0.01f);
}

TEST_CASE("every factory preset plays, finite and below clipping", "[plugin][presets]") {
    ChaiLatteProcessor p;
    p.prepareToPlay(48000.0, 512);
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        p.setCurrentProgram(i);
        INFO(p.getProgramName(i));
        // the split presets need a low and a high note: 48 plays both halves of most
        const float peak = render(p, 60, 48);
        CHECK(peak >= 0.0f);
        CHECK(peak <= chai::fx::Limiter::kCeiling * 1.0001f);  // below full scale: the limiter sees to it
        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        juce::AudioBuffer<float> buf(2, 512);
        p.processBlock(buf, off);
    }
}

TEST_CASE("state round-trips with the preset name", "[plugin]") {
    ChaiLatteProcessor a;
    a.setCurrentProgram(3);
    auto* vol = a.parameters().getParameter("volume");
    REQUIRE(vol != nullptr);
    vol->setValueNotifyingHost(0.25f);
    juce::MemoryBlock state;
    a.getStateInformation(state);

    ChaiLatteProcessor b;
    b.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(b.parameters().getParameter("volume")->getValue() == vol->getValue());
    CHECK(b.presetIndex() == 3);
}

TEST_CASE("init resets every parameter", "[plugin]") {
    ChaiLatteProcessor p;
    p.setCurrentProgram(10);
    p.resetToInit();
    const auto d = chaiplug::defaultValues();
    const auto& specs = chaiplug::paramSpecs();
    for (std::size_t i = 0; i < specs.size(); ++i) {
        INFO(specs[i].id);
        CHECK(std::abs(p.value(specs[i].id) - d[i]) < 1e-3f);
    }
    CHECK(p.presetIndex() == -1);
}

TEST_CASE("presets and init leave MPE as it is", "[plugin][mpe]") {
    ChaiLatteProcessor p;
    p.setValue(chaiplug::indexOfSpec("mpe_on"), 1.0f);
    p.setValue(chaiplug::indexOfSpec("mpe_bend"), 12.0f);
    p.setCurrentProgram(3);
    CHECK(p.value("mpe_on") > 0.5f);
    p.resetToInit();
    CHECK(p.value("mpe_on") > 0.5f);
    CHECK(std::abs(p.value("mpe_bend") - 12.0f) < 1e-3f);
}

TEST_CASE("MPE member channels reach the engine through the MIDI input", "[plugin][mpe]") {
    ChaiLatteProcessor p;
    p.setValue(chaiplug::indexOfSpec("mpe_on"), 1.0f);
    p.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(2, 60, 0.8f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(3, 60, 0.8f), 0);
    p.processBlock(buf, midi);
    CHECK(p.engine().textureVoices() == 2);
}

TEST_CASE("editor opens and shows every page", "[plugin][editor]") {
    ChaiLatteProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    REQUIRE(ed != nullptr);
    CHECK(ed->getWidth() > 0);
    auto* e = dynamic_cast<ChaiLatteEditor*>(ed.get());
    REQUIRE(e != nullptr);
    CHECK(e->showsParameter("tx_variation"));
    e->showPage(ChaiLatteEditor::Page::Lines);
    CHECK(e->showsParameter("ln_shape"));
    CHECK_FALSE(e->showsParameter("tx_variation"));
    e->showPage(ChaiLatteEditor::Page::Arp);
    CHECK(e->showsParameter("arp_mode"));
}

TEST_CASE("every parameter group is on a page", "[plugin][editor]") {
    for (const auto& s : chaiplug::paramSpecs()) {
        if (s.group == "Steps" || s.group == "Master") continue;
        bool found = false;
        for (int pg = 0; pg < ChaiLatteEditor::kPages; ++pg)
            for (const auto& row : ChaiLatteEditor::rowsOf(static_cast<ChaiLatteEditor::Page>(pg)))
                found = found || row.contains(s.group);
        INFO(s.group);
        CHECK(found);
    }
}

// Not run by default: renders every factory preset (a chord, 4 s held, 2 s
// release) to WAV files in $CHAI_RENDER_DIR, for listening and level checks.
//   CHAI_RENDER_DIR=/tmp/wc Builds/Tests "[.render]"
TEST_CASE("the note range shows and takes note names", "[plugin][params]") {
    CHECK(chaiplug::noteName(60) == "C4");
    CHECK(chaiplug::noteName(0) == "C-1");
    CHECK(chaiplug::noteName(127) == "G9");
    CHECK(chaiplug::noteName(42) == "F#2");
    CHECK(chaiplug::noteFromText("C4") == 60);
    CHECK(chaiplug::noteFromText(" f#2 ") == 42);
    CHECK(chaiplug::noteFromText("Gb2") == 42);
    CHECK(chaiplug::noteFromText("C-1") == 0);
    CHECK(chaiplug::noteFromText("G9") == 127);
    CHECK(chaiplug::noteFromText("64") == 64);
    CHECK(chaiplug::noteFromText("G#9") == -1);
    CHECK(chaiplug::noteFromText("H3") == -1);
    CHECK(chaiplug::noteFromText("C") == -1);
    CHECK(chaiplug::noteFromText("200") == -1);

    ChaiLatteProcessor p;
    auto* minNote = p.parameters().getParameter("sc_min_note");
    REQUIRE(minNote != nullptr);
    minNote->setValueNotifyingHost(minNote->convertTo0to1(42.0f));
    CHECK(minNote->getCurrentValueAsText() == "F#2");
    CHECK(minNote->convertFrom0to1(minNote->getValueForText("A3")) == 57.0f);
}

TEST_CASE("the keyboard greys out the keys a preset does not play", "[plugin][editor]") {
    ChaiLatteProcessor p;
    p.setCurrentProgram(p.bank().indexOf("Choir Ooh"));
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    auto* e = dynamic_cast<ChaiLatteEditor*>(ed.get());
    REQUIRE(e != nullptr);
    e->updateKeyboard();
    auto* kb = e->keyboard();
    REQUIRE(kb != nullptr);
    int first = -1;
    for (int n = 0; n < 128 && first < 0; ++n)
        if (kb->playable(n)) first = n;
    CHECK(first == 42);   // the choir's lowest zone starts at F#1 (MIDI 42)
    CHECK(kb->playable(60));
    CHECK(kb->getOctaveForMiddleC() == 4);  // the keys are named with C4 = MIDI 60

    p.setCurrentProgram(p.bank().indexOf("Chai Strings"));
    e->updateKeyboard();
    CHECK(kb->playable(24));  // the string machine plays every key
}

TEST_CASE("render the factory presets", "[.render]") {
    const char* dir = std::getenv("CHAI_RENDER_DIR");
    REQUIRE(dir != nullptr);
    const juce::File out(dir);
    out.createDirectory();
    ChaiLatteProcessor p;
    const double rate = 48000.0;
    p.prepareToPlay(rate, 512);
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        p.setCurrentProgram(i);
        juce::AudioBuffer<float> all(2, static_cast<int>(rate * 6.0));
        juce::AudioBuffer<float> buf(2, 512);
        for (int at = 0; at + 512 <= all.getNumSamples(); at += 512) {
            juce::MidiBuffer midi;
            if (at == 0)
                for (int n : {48, 55, 60, 64}) midi.addEvent(juce::MidiMessage::noteOn(1, n, 0.8f), 0);
            if (at == static_cast<int>(rate * 4.0) / 512 * 512)
                for (int n : {48, 55, 60, 64}) midi.addEvent(juce::MidiMessage::noteOff(1, n), 0);
            p.processBlock(buf, midi);
            for (int c = 0; c < 2; ++c) all.copyFrom(c, at, buf, c, 0, 512);
        }
        const auto f = out.getChildFile(juce::String(i).paddedLeft('0', 3) + "_" +
                                        juce::File::createLegalFileName(p.getProgramName(i)) + ".wav");
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
        auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
        REQUIRE(w != nullptr);
        w->writeFromAudioSampleBuffer(all, 0, all.getNumSamples());
        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::allSoundOff(1), 0);
        p.processBlock(buf, off);
    }
}

// Not run by default: draws every page of the editor to PNG files in
// $CHAI_SNAPSHOT_DIR, to look at the layout without a host.
TEST_CASE("snapshot the editor pages", "[.snapshot]") {
    const char* dir = std::getenv("CHAI_SNAPSHOT_DIR");
    REQUIRE(dir != nullptr);
    const juce::File out(dir);
    out.createDirectory();
    ChaiLatteProcessor p;
    // CHAI_SNAPSHOT_PRESET picks another preset than the README's
    p.setCurrentProgram(p.bank().indexOf(juce::SystemStats::getEnvironmentVariable("CHAI_SNAPSHOT_PRESET", "Seq Pulse Strings")));
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    auto* e = dynamic_cast<ChaiLatteEditor*>(ed.get());
    REQUIRE(e != nullptr);
    e->updateKeyboard();
    for (int pg = 0; pg < ChaiLatteEditor::kPages; ++pg) {
        e->showPage(static_cast<ChaiLatteEditor::Page>(pg));
        juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
        const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        const auto f = out.getChildFile("page" + juce::String(pg) + ".png");
        f.deleteFile();
        juce::FileOutputStream os(f);
        REQUIRE(juce::PNGImageFormat().writeImageToStream(img, os));
    }
}

// Not run by default: renders the icon from its SVG source.
//   CHAI_ICON_SVG=assets/icon/chai_latte_icon.svg CHAI_ICON_PNG=assets/icon/chai_latte_icon.png Builds/Tests "[.icon]"
TEST_CASE("render the icon", "[.icon]") {
    const juce::File svg(juce::File::getCurrentWorkingDirectory().getChildFile(juce::SystemStats::getEnvironmentVariable("CHAI_ICON_SVG", "")));
    const juce::File png(juce::File::getCurrentWorkingDirectory().getChildFile(juce::SystemStats::getEnvironmentVariable("CHAI_ICON_PNG", "")));
    REQUIRE(svg.existsAsFile());
    auto drawable = juce::Drawable::createFromSVGFile(svg);
    REQUIRE(drawable != nullptr);
    juce::Image img(juce::Image::ARGB, 1024, 1024, true);
    {
        juce::Graphics g(img);
        // the macOS icon grid: the plate is 824 px of the 1024 px canvas
        drawable->drawWithin(g, {100.0f, 100.0f, 824.0f, 824.0f}, juce::RectanglePlacement::centred, 1.0f);
    }
    png.deleteFile();
    juce::FileOutputStream os(png);
    REQUIRE(juce::PNGImageFormat().writeImageToStream(img, os));
}

namespace {
// A chord of six struck as hard as can be, held for two seconds: the peak.
float chordPeak(ChaiLatteProcessor& p) {
    juce::AudioBuffer<float> buffer(2, 512);
    float peak = 0.0f;
    for (int block = 0; block < 200; ++block) {
        juce::MidiBuffer midi;
        if (block == 2)
            for (const int key : {36, 48, 52, 55, 60, 64}) midi.addEvent(juce::MidiMessage::noteOn(1, key, 1.0f), 0);
        buffer.clear();
        p.processBlock(buffer, midi);
        peak = juce::jmax(peak, buffer.getMagnitude(0, 0, 512), buffer.getMagnitude(1, 0, 512));
    }
    return peak;
}
}  // namespace

TEST_CASE("every factory preset played hard in a chord of six stays below full scale", "[plugin][presets][level]") {
    ChaiLatteProcessor probe;
    for (int i = 0; i < probe.getNumPrograms(); ++i) {
        INFO(probe.getProgramName(i));
        ChaiLatteProcessor p;
        p.prepareToPlay(48000.0, 512);
        CHECK(p.getLatencySamples() == 72);  // the limiter's lookahead
        p.setCurrentProgram(i);
        CHECK(chordPeak(p) <= chai::fx::Limiter::kCeiling * 1.0001f);
    }
}

TEST_CASE("the safety limiter can be switched off", "[plugin][level]") {
    ChaiLatteProcessor p;
    p.prepareToPlay(48000.0, 512);
    p.setCurrentProgram(8);  // Morphing Bows: the loudest in a chord
    p.parameters().getParameter("limiter")->setValueNotifyingHost(0.0f);
    CHECK(chordPeak(p) > 1.0f);          // over full scale, as before the limiter
    CHECK(p.getLatencySamples() == 72);  // the latency stays
}
