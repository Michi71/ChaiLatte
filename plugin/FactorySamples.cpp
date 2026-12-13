// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "FactorySamples.h"

#include <ChoirData.h>
#include <GmData.h>
#include <VscoData.h>

#include <juce_core/juce_core.h>

#include "SfzLoader.h"

namespace chaiplug {

namespace {

// One juce_add_binary_data namespace, seen through the same few functions.
struct Bank {
    const char* const* names;
    const char* const* originals;
    int count;
    const char* (*get)(const char*, int&);

    const char* resource(const juce::String& file, int& size) const {
        const auto leaf = file.fromLastOccurrenceOf("/", false, false);
        for (int i = 0; i < count; ++i)
            if (leaf == originals[i]) return get(names[i], size);
        size = 0;
        return nullptr;
    }
};

const Bank kBanks[] = {
    {VscoData::namedResourceList, VscoData::originalFilenames, VscoData::namedResourceListSize, &VscoData::getNamedResource},
    {GmData::namedResourceList, GmData::originalFilenames, GmData::namedResourceListSize, &GmData::getNamedResource},
    // new banks go last: the instruments keep their numbers in saved sessions
    {ChoirData::namedResourceList, ChoirData::originalFilenames, ChoirData::namedResourceListSize, &ChoirData::getNamedResource},
};

struct Entry {
    const Bank* bank;
    std::string id, name;
};

const std::vector<Entry>& entries() {
    static const std::vector<Entry> list = [] {
        std::vector<Entry> v;
        for (const auto& b : kBanks) {
            int size = 0;
            if (const char* m = b.resource("manifest.json", size)) {
                const auto root = juce::JSON::parse(juce::String::fromUTF8(m, size));
                if (const auto* ms = root["multisounds"].getArray())
                    for (const auto& e : *ms) v.push_back({&b, e["id"].toString().toStdString(), e["name"].toString().toStdString()});
            }
        }
        return v;
    }();
    return list;
}

}  // namespace

const std::vector<std::string>& factorySampleNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> v;
        for (const auto& e : entries()) v.push_back(e.name);
        return v;
    }();
    return names;
}

const chai::Library& factorySamples() {
    static const chai::Library list = [] {
        chai::Library v;
        for (const auto& e : entries()) {
            const Bank* bank = e.bank;
            const auto opener = [bank](const juce::String& path) -> std::unique_ptr<juce::InputStream> {
                int size = 0;
                const char* d = bank->resource(path, size);
                if (!d) return nullptr;
                return std::make_unique<juce::MemoryInputStream>(d, static_cast<size_t>(size), false);
            };
            int size = 0;
            std::shared_ptr<const chai::Instrument> inst;
            if (const char* sfz = bank->resource(juce::String(e.id) + ".sfz", size)) {
                auto res = loadSfzText(juce::String(e.name), juce::String::fromUTF8(sfz, size), opener);
                jassert(res.instrument != nullptr);
                inst = res.instrument;
            }
            v.push_back(inst);  // a missing one stays an empty slot, keeping the order
        }
        return v;
    }();
    return list;
}

}  // namespace chaiplug
