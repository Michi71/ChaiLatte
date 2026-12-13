// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "SfzLoader.h"

#include <map>
#include <optional>

#include <chai/sfz.h>

namespace chaiplug {

namespace {

constexpr double kMaxSeconds = 60.0;

std::optional<chai::SampleData> readSample(juce::AudioFormatManager& fm, std::unique_ptr<juce::InputStream> in,
                                           const juce::String& name, juce::String& err) {
    if (!in) { err = "cannot open " + name; return std::nullopt; }
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(std::move(in)));
    if (!reader) { err = "cannot read " + name; return std::nullopt; }
    if (reader->lengthInSamples <= 0 || static_cast<double>(reader->lengthInSamples) > reader->sampleRate * kMaxSeconds) {
        err = "empty or too long: " + name;
        return std::nullopt;
    }
    const int n = static_cast<int>(reader->lengthInSamples);
    const int ch = static_cast<int>(reader->numChannels);
    juce::AudioBuffer<float> buf(ch, n);
    reader->read(&buf, 0, n, 0, true, ch > 1);

    chai::SampleData s;
    s.id = name.toStdString();
    s.rate = reader->sampleRate;
    s.data.resize(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        float v = 0.0f;
        for (int c = 0; c < ch; ++c) v += buf.getSample(c, i);
        s.data[static_cast<std::size_t>(i)] = v / static_cast<float>(ch);
    }
    const auto& meta = reader->metadataValues;
    if (meta.containsKey("Loop0Start") && meta.containsKey("Loop0End")) {
        s.loopStart = meta["Loop0Start"].getIntValue();
        s.loopEnd = meta["Loop0End"].getIntValue() + 1;  // inclusive in the file
    }
    return s;
}

}  // namespace

LoadResult loadSfz(const juce::File& sfzFile) {
    if (!sfzFile.existsAsFile()) {
        LoadResult res;
        res.messages.add("file not found: " + sfzFile.getFullPathName());
        return res;
    }
    const auto dir = sfzFile.getParentDirectory();
    return loadSfzText(sfzFile.getFileNameWithoutExtension(), sfzFile.loadFileAsString(),
                       [dir](const juce::String& path) -> std::unique_ptr<juce::InputStream> {
                           const auto f = dir.getChildFile(path);
                           if (!f.existsAsFile()) return nullptr;
                           return f.createInputStream();
                       });
}

LoadResult loadSfzText(const juce::String& name, const juce::String& text, const SampleOpener& open) {
    LoadResult res;
    const auto parsed = chai::sfz::parse(text.toStdString());
    for (const auto& w : parsed.warnings) res.messages.add(w);

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    auto inst = std::make_shared<chai::Instrument>();
    inst->name = name.toStdString();
    // a sample used by several regions with different loop settings is
    // prepared once per setting
    std::map<std::string, int> cache;

    for (const auto& r : parsed.regions) {
        using LM = chai::sfz::Region::LoopMode;
        const bool loops = !(r.loopMode == LM::NoLoop || r.loopMode == LM::OneShot);
        const std::string cacheKey = r.sample + "|" + std::to_string(r.loopStart.value_or(-1)) + "|" +
                                     std::to_string(r.loopEnd.value_or(-1)) + (loops ? "|loop" : "|shot");
        int index;
        if (auto it = cache.find(cacheKey); it != cache.end()) {
            index = it->second;
        } else {
            juce::String err;
            auto s = readSample(fm, open(juce::String(r.sample)), juce::String(r.sample), err);
            if (!s) { res.messages.add(err); continue; }
            if (r.loopStart && r.loopEnd) {
                s->loopStart = *r.loopStart;
                s->loopEnd = *r.loopEnd + 1;
            }
            // A region that does not loop plays the whole file: preparing it
            // as a loop would cut it at the loop end.
            if (!loops || !s->looped()) { s->loopStart = s->loopEnd = -1; }
            index = static_cast<int>(inst->samples.size());
            inst->samples.emplace_back(std::move(*s));
            cache[cacheKey] = index;
        }
        chai::Zone z;
        z.sample = index;
        z.loKey = r.loKey;
        z.hiKey = r.hiKey;
        z.loVel = r.loVel;
        z.hiVel = r.hiVel;
        z.rootKey = static_cast<float>(r.keyCenter);
        z.tuneCents = r.tuneCents;
        z.gainDb = r.volumeDb;
        z.pan = r.pan;
        z.loop = loops;
        inst->zones.push_back(z);
    }
    if (inst->zones.empty()) {
        res.messages.add("no playable regions in " + name);
        return res;
    }
    res.instrument = std::move(inst);
    return res;
}

}  // namespace chaiplug
