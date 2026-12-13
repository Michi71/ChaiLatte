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
float render(WaldoCremeProcessor& p, int blocks, int note = 60) {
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
    WaldoCremeProcessor p;
    CHECK(p.getName() == juce::String("Waldo Creme"));
    CHECK(p.getTotalNumOutputChannels() == 2);
    CHECK(p.acceptsMidi());
    CHECK(p.getNumPrograms() == static_cast<int>(p.bank().presets().size()));
}

TEST_CASE("processor plays the init sound", "[plugin]") {
    WaldoCremeProcessor p;
    p.prepareToPlay(48000.0, 512);
    CHECK(render(p, 40) > 0.01f);
}

TEST_CASE("every factory preset plays, finite and below clipping", "[plugin][presets]") {
    WaldoCremeProcessor p;
    p.prepareToPlay(48000.0, 512);
    for (int i = 0; i < p.getNumPrograms(); ++i) {
        p.setCurrentProgram(i);
        INFO(p.getProgramName(i));
        // the split presets need a low and a high note: 48 plays both halves of most
        const float peak = render(p, 60, 48);
        CHECK(peak >= 0.0f);
        CHECK(peak < 1.2f);
        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        juce::AudioBuffer<float> buf(2, 512);
        p.processBlock(buf, off);
    }
}

TEST_CASE("state round-trips with the preset name", "[plugin]") {
    WaldoCremeProcessor a;
    a.setCurrentProgram(3);
    auto* vol = a.parameters().getParameter("volume");
    REQUIRE(vol != nullptr);
    vol->setValueNotifyingHost(0.25f);
    juce::MemoryBlock state;
    a.getStateInformation(state);

    WaldoCremeProcessor b;
    b.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(b.parameters().getParameter("volume")->getValue() == vol->getValue());
    CHECK(b.presetIndex() == 3);
}

TEST_CASE("init resets every parameter", "[plugin]") {
    WaldoCremeProcessor p;
    p.setCurrentProgram(10);
    p.resetToInit();
    const auto d = wcplug::defaultValues();
    const auto& specs = wcplug::paramSpecs();
    for (std::size_t i = 0; i < specs.size(); ++i) {
        INFO(specs[i].id);
        CHECK(std::abs(p.value(specs[i].id) - d[i]) < 1e-3f);
    }
    CHECK(p.presetIndex() == -1);
}

TEST_CASE("editor opens and shows every page", "[plugin][editor]") {
    WaldoCremeProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    REQUIRE(ed != nullptr);
    CHECK(ed->getWidth() > 0);
    auto* e = dynamic_cast<WaldoCremeEditor*>(ed.get());
    REQUIRE(e != nullptr);
    CHECK(e->showsParameter("tx_variation"));
    e->showPage(WaldoCremeEditor::Page::Lines);
    CHECK(e->showsParameter("ln_shape"));
    CHECK_FALSE(e->showsParameter("tx_variation"));
    e->showPage(WaldoCremeEditor::Page::Arp);
    CHECK(e->showsParameter("arp_mode"));
}

TEST_CASE("every parameter group is on a page", "[plugin][editor]") {
    for (const auto& s : wcplug::paramSpecs()) {
        if (s.group == "Steps" || s.group == "Master") continue;
        bool found = false;
        for (int pg = 0; pg < WaldoCremeEditor::kPages; ++pg)
            for (const auto& row : WaldoCremeEditor::rowsOf(static_cast<WaldoCremeEditor::Page>(pg)))
                found = found || row.contains(s.group);
        INFO(s.group);
        CHECK(found);
    }
}

// Not run by default: renders every factory preset (a chord, 4 s held, 2 s
// release) to WAV files in $WC_RENDER_DIR, for listening and level checks.
//   WC_RENDER_DIR=/tmp/wc Builds/Tests "[.render]"
TEST_CASE("render the factory presets", "[.render]") {
    const char* dir = std::getenv("WC_RENDER_DIR");
    REQUIRE(dir != nullptr);
    const juce::File out(dir);
    out.createDirectory();
    WaldoCremeProcessor p;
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
// $WC_SNAPSHOT_DIR, to look at the layout without a host.
TEST_CASE("snapshot the editor pages", "[.snapshot]") {
    const char* dir = std::getenv("WC_SNAPSHOT_DIR");
    REQUIRE(dir != nullptr);
    const juce::File out(dir);
    out.createDirectory();
    WaldoCremeProcessor p;
    p.setCurrentProgram(p.bank().indexOf("Seq Pulse Strings"));
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    auto* e = dynamic_cast<WaldoCremeEditor*>(ed.get());
    REQUIRE(e != nullptr);
    for (int pg = 0; pg < WaldoCremeEditor::kPages; ++pg) {
        e->showPage(static_cast<WaldoCremeEditor::Page>(pg));
        juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
        const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        const auto f = out.getChildFile("page" + juce::String(pg) + ".png");
        f.deleteFile();
        juce::FileOutputStream os(f);
        REQUIRE(juce::PNGImageFormat().writeImageToStream(img, os));
    }
}
