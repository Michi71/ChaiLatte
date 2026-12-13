// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The feature video's sound and pictures, as in Kong M100: a MIDI file
// played through the plugin, the editor drawn once per video frame. Rendered
// offline, so sound and pictures are in step by construction. Hidden; run it as
//
//   CHAI_VIDEO_MIDI=video/score.mid CHAI_VIDEO_AUTOMATION=video/score.automation.txt \
//       CHAI_VIDEO_DIR=video/frames Builds/Tests "[.video]"
//
// It writes into CHAI_VIDEO_DIR:
//   f00000.png ...   the editor, one picture per frame
//   audio.wav        the sound, 48 kHz, 24 bit
//   controls.txt     where every control and graph is ("id x y w h", in
//                    picture pixels; "editor" is the whole picture)
//
// The automation file has lines "seconds id value" ('#' starts a comment):
//   preset <name>    a factory preset
//   page <0..4>      Texture, Lines, Section, FX, Arp/Seq
//   gain <dB>        the level of what follows (to balance the scenes)
//   <parameter id> <value in the parameter's own unit>
// tools/video/make_video_midi.py writes both files, tools/video/make_video.py
// makes the video of the result. CHAI_VIDEO_FPS (30), CHAI_VIDEO_SCALE (1.5)
// and CHAI_VIDEO_PICTURES=0 (sound only) are optional.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include "Parameters.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace {

struct Point {
    double seconds;
    juce::String id;
    juce::String value;
};

std::vector<Point> readAutomation(const juce::File& file) {
    std::vector<Point> points;
    juce::StringArray lines;
    file.readLines(lines);
    for (auto line : lines) {
        line = line.upToFirstOccurrenceOf("#", false, false).trim();
        if (line.isEmpty()) continue;
        const auto seconds = line.upToFirstOccurrenceOf(" ", false, false);
        const auto rest = line.fromFirstOccurrenceOf(" ", false, false).trim();
        const auto id = rest.upToFirstOccurrenceOf(" ", false, false);
        const auto value = rest.fromFirstOccurrenceOf(" ", false, false).trim();
        REQUIRE(value.isNotEmpty());
        points.push_back({seconds.getDoubleValue(), id, value});
    }
    std::stable_sort(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.seconds < b.seconds; });
    return points;
}

}  // namespace

TEST_CASE("render a MIDI file as sound and pictures of the editor", "[.video]") {
    const auto env = [](const char* name) { return juce::SystemStats::getEnvironmentVariable(name, {}); };
    if (env("CHAI_VIDEO_MIDI").isEmpty() || env("CHAI_VIDEO_DIR").isEmpty()) SKIP("set CHAI_VIDEO_MIDI and CHAI_VIDEO_DIR");
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const juce::File dir = cwd.getChildFile(env("CHAI_VIDEO_DIR"));
    REQUIRE(dir.createDirectory());
    const int fps = juce::jlimit(1, 120, env("CHAI_VIDEO_FPS").isEmpty() ? 30 : env("CHAI_VIDEO_FPS").getIntValue());
    const float scale = juce::jlimit(0.25f, 4.0f, env("CHAI_VIDEO_SCALE").isEmpty() ? 1.5f : env("CHAI_VIDEO_SCALE").getFloatValue());
    const bool pictures = env("CHAI_VIDEO_PICTURES") != "0";

    juce::MidiFile file;
    {
        juce::FileInputStream in(cwd.getChildFile(env("CHAI_VIDEO_MIDI")));
        REQUIRE(in.openedOk());
        REQUIRE(file.readFrom(in));
    }
    file.convertTimestampTicksToSeconds();
    juce::MidiMessageSequence seq;
    for (int t = 0; t < file.getNumTracks(); ++t) seq.addSequence(*file.getTrack(t), 0.0);
    seq.sort();
    std::vector<Point> automation;
    if (env("CHAI_VIDEO_AUTOMATION").isNotEmpty()) {
        const auto f = cwd.getChildFile(env("CHAI_VIDEO_AUTOMATION"));
        REQUIRE(f.existsAsFile());
        automation = readAutomation(f);
    }

    constexpr double rate = 48000.0;
    const int perFrame = static_cast<int>(rate) / fps;
    REQUIRE(perFrame * fps == static_cast<int>(rate));
    ChaiLatteProcessor proc;
    proc.setPlayConfigDetails(0, 2, rate, perFrame);
    proc.prepareToPlay(rate, perFrame);
    std::unique_ptr<juce::AudioProcessorEditor> base(proc.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ChaiLatteEditor*>(base.get());
    REQUIRE(editor != nullptr);

    // Where every control and graph sits, page by page.
    std::map<juce::String, juce::Rectangle<int>> controls;
    for (int page = 0; page < ChaiLatteEditor::kPages; ++page) {
        editor->showPage(static_cast<ChaiLatteEditor::Page>(page));
        juce::StringArray ids{"graph:Envelope", "graph:Steps", "graph:Keyboard"};
        for (const auto& spec : chaiplug::paramSpecs()) ids.add(spec.id);
        for (const auto& id : ids) {
            const auto r = editor->parameterBounds(id);
            if (!r.isEmpty() && controls.count(id) == 0) controls[id] = r;
        }
    }
    editor->showPage(ChaiLatteEditor::Page::Texture);
    {
        const auto px = [scale](int v) { return juce::roundToInt(static_cast<float>(v) * scale); };
        juce::String text;
        for (const auto& [id, r] : controls)
            text << id << " " << px(r.getX()) << " " << px(r.getY()) << " " << px(r.getWidth()) << " " << px(r.getHeight())
                 << "\n";
        text << "editor 0 0 " << px(editor->getWidth()) << " " << px(editor->getHeight()) << "\n";
        REQUIRE(dir.getChildFile("controls.txt").replaceWithText(text));
    }

    float gain = 1.0f;
    const auto apply = [&](const Point& p) {
        INFO("automation " << p.id << " " << p.value);
        if (p.id == "gain") {
            gain = juce::Decibels::decibelsToGain(p.value.getFloatValue());
        } else if (p.id == "page") {
            editor->showPage(static_cast<ChaiLatteEditor::Page>(
                juce::jlimit(0, ChaiLatteEditor::kPages - 1, juce::roundToInt(p.value.getDoubleValue()))));
        } else if (p.id == "preset") {
            const int index = proc.bank().indexOf(p.value);
            REQUIRE(index >= 0);
            proc.setCurrentProgram(index);
        } else {
            auto* param = proc.parameters().getParameter(p.id);
            REQUIRE(param != nullptr);
            // a control that moves must be on the page shown, or the video marks a place where nothing happens
            REQUIRE(editor->showsParameter(p.id));
            param->setValueNotifyingHost(param->convertTo0to1(p.value.getFloatValue()));
        }
    };

    const double length = seq.getEndTime() + 3.0;
    const int frames = static_cast<int>(std::ceil(length * fps));
    juce::AudioBuffer<float> audio(2, frames * perFrame);
    audio.clear();
    int next = 0;
    std::size_t nextPoint = 0;
    for (int f = 0; f < frames; ++f) {
        const int from = f * perFrame, to = from + perFrame;
        // Automation up to the end of this frame, then the MIDI of the frame.
        while (nextPoint < automation.size() && automation[nextPoint].seconds * rate < to) apply(automation[nextPoint++]);
        juce::AudioBuffer<float> block(2, perFrame);
        block.clear();
        juce::MidiBuffer midi;
        for (; next < seq.getNumEvents(); ++next) {
            const auto& m = seq.getEventPointer(next)->message;
            const int at = static_cast<int>(m.getTimeStamp() * rate);
            if (at >= to) break;
            if (m.isMetaEvent()) continue;
            midi.addEvent(m, std::max(0, at - from));
        }
        proc.processBlock(block, midi);
        block.applyGain(gain);
        for (int ch = 0; ch < 2; ++ch) audio.copyFrom(ch, from, block, ch, 0, perFrame);

        if (pictures) {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);  // the controls follow their parameters
            editor->refreshNow();                                          // graphs, LCD, keys
            const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, scale);
            juce::PNGImageFormat png;
            const auto out = dir.getChildFile(juce::String::formatted("f%05d.png", f));
            out.deleteFile();
            juce::FileOutputStream stream(out);
            REQUIRE(png.writeImageToStream(image, stream));
        }
    }

    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch) peak = std::max(peak, audio.getMagnitude(ch, 0, audio.getNumSamples()));
    WARN(frames << " frames at " << fps << " fps, peak " << juce::Decibels::gainToDecibels(peak) << " dBFS");
    CHECK(std::isfinite(peak));
    CHECK(peak < 1.0f);

    const auto wav = dir.getChildFile("audio.wav");
    wav.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(wav);
    auto writer = format.createWriterFor(
        stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
    REQUIRE(writer != nullptr);
    writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}
