// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The feature video's sound and pictures, as in Kong M100: a MIDI file
// played through the plugin, the editor drawn once per video frame. Rendered
// offline, so sound and pictures are in step by construction. The sound of
// every scene (from one "preset" to the next) comes from an instance of its
// own that plays on for a few seconds into the next scene: its last notes and
// its reverb ring out instead of stopping where the next preset is loaded.
// Hidden; run it as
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

constexpr double kTail = 5.0, kTailFade = 1.5;  // seconds a scene sounds on into the next one, the last of them fading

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

    const double length = seq.getEndTime() + 3.0;
    const int frames = static_cast<int>(std::ceil(length * fps));
    const int total = frames * perFrame;

    // A point of the automation on a processor (and, with an editor, on the page it shows).
    const auto apply = [&](ChaiLatteProcessor& p, ChaiLatteEditor* ed, float& gain, const Point& pt) {
        INFO("automation " << pt.id << " " << pt.value);
        if (pt.id == "gain") {
            gain = juce::Decibels::decibelsToGain(pt.value.getFloatValue());
        } else if (pt.id == "page") {
            if (ed != nullptr)
                ed->showPage(static_cast<ChaiLatteEditor::Page>(
                    juce::jlimit(0, ChaiLatteEditor::kPages - 1, juce::roundToInt(pt.value.getDoubleValue()))));
        } else if (pt.id == "preset") {
            const int index = p.bank().indexOf(pt.value);
            REQUIRE(index >= 0);
            p.setCurrentProgram(index);
        } else {
            auto* param = p.parameters().getParameter(pt.id);
            REQUIRE(param != nullptr);
            // a control that moves must be on the page shown, or the video marks a place where nothing happens
            if (ed != nullptr) REQUIRE(ed->showsParameter(pt.id));
            param->setValueNotifyingHost(param->convertTo0to1(pt.value.getFloatValue()));
        }
    };

    // The sound: scene by scene, each on its own instance, summed.
    std::vector<double> starts;
    for (const auto& pt : automation)
        if (pt.id == "preset") starts.push_back(pt.seconds);
    if (starts.empty() || starts.front() > 0.0) starts.insert(starts.begin(), 0.0);
    juce::AudioBuffer<float> audio(2, total);
    audio.clear();
    for (std::size_t s = 0; s < starts.size(); ++s) {
        const bool last = s + 1 == starts.size();
        const double t0 = starts[s], t1 = last ? length + 1.0 : starts[s + 1];
        const int stop = last ? total : std::min(total, static_cast<int>((t1 + kTail) * rate) / perFrame * perFrame);
        const int fadeFrom = stop - static_cast<int>(kTailFade * rate);
        ChaiLatteProcessor sp;
        sp.setPlayConfigDetails(0, 2, rate, perFrame);
        sp.prepareToPlay(rate, perFrame);
        float gain = 1.0f;
        std::size_t np = 0;
        int ev = 0;
        for (int from = static_cast<int>(t0 * rate) / perFrame * perFrame; from < stop; from += perFrame) {
            const int to = from + perFrame;
            for (; np < automation.size() && automation[np].seconds * rate < to; ++np)
                if (automation[np].seconds >= t0 && automation[np].seconds < t1) apply(sp, nullptr, gain, automation[np]);
            juce::AudioBuffer<float> block(2, perFrame);
            block.clear();
            juce::MidiBuffer midi;
            for (; ev < seq.getNumEvents(); ++ev) {
                const auto& m = seq.getEventPointer(ev)->message;
                const int at = static_cast<int>(m.getTimeStamp() * rate);
                if (at >= to) break;
                if (m.isMetaEvent()) continue;
                // the scene's notes start in it; every note-off goes through, so none hangs
                if (m.isNoteOn() && (m.getTimeStamp() < t0 || m.getTimeStamp() >= t1)) continue;
                midi.addEvent(m, std::max(0, at - from));
            }
            sp.processBlock(block, midi);
            for (int i = 0; i < perFrame; ++i) {
                float g = gain;
                if (!last && from + i >= fadeFrom) g *= static_cast<float>(stop - from - i) / static_cast<float>(stop - fadeFrom);
                for (int ch = 0; ch < 2; ++ch) audio.addSample(ch, from + i, block.getSample(ch, i) * g);
            }
        }
        sp.releaseResources();
    }

    // The pictures: one instance with the editor follows the whole score.
    if (pictures) {
        float unused = 1.0f;
        int next = 0;
        std::size_t nextPoint = 0;
        for (int f = 0; f < frames; ++f) {
            const int from = f * perFrame, to = from + perFrame;
            while (nextPoint < automation.size() && automation[nextPoint].seconds * rate < to)
                apply(proc, editor, unused, automation[nextPoint++]);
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
            proc.processBlock(block, midi);  // the keys, the LCD and the sequencer's step follow it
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
