// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "PresetBank.h"

#include <PresetData.h>

#include "Parameters.h"

namespace chaiplug {

bool valueFor(int specIndex, const juce::var& v, float& out) {
    if (specIndex < 0) return false;
    const auto& s = paramSpecs()[static_cast<std::size_t>(specIndex)];
    if (s.kind == ParamSpec::Kind::Choice && v.isString()) {
        const int i = s.choices.indexOf(v.toString(), true);
        if (i < 0) return false;
        out = static_cast<float>(i);
        return true;
    }
    if (v.isBool()) {
        out = static_cast<bool>(v) ? 1.0f : 0.0f;
        return true;
    }
    if (!(v.isInt() || v.isInt64() || v.isDouble())) return false;
    out = juce::jlimit(s.min, s.max, static_cast<float>(static_cast<double>(v)));
    if (s.kind != ParamSpec::Kind::Float) out = std::round(out);
    return true;
}

const PresetBank& PresetBank::factory() {
    static const PresetBank bank = [] {
        PresetBank b;
        // the files in name order, which is the order of the generator
        std::vector<std::pair<juce::String, int>> files;
        for (int i = 0; i < PresetData::namedResourceListSize; ++i)
            files.emplace_back(PresetData::originalFilenames[i], i);
        std::sort(files.begin(), files.end());
        for (const auto& [file, i] : files) {
            int size = 0;
            const char* d = PresetData::getNamedResource(PresetData::namedResourceList[i], size);
            juce::String error;
            const bool ok = d && b.add(juce::String::fromUTF8(d, size), error);
            jassert(ok);
            juce::ignoreUnused(ok, file);
        }
        return b;
    }();
    return bank;
}

bool PresetBank::add(const juce::String& json, juce::String& error, bool user) {
    juce::var root;
    if (const auto r = juce::JSON::parse(json, root); r.failed()) {
        error = r.getErrorMessage();
        return false;
    }
    if (!root.isObject() || root["type"].toString() != "program") {
        error = "not a Chai Latte program";
        return false;
    }
    Preset p;
    p.name = root["name"].toString().trim();
    p.category = root["category"].toString();
    p.user = user;
    if (p.name.isEmpty()) {
        error = "the preset has no name";
        return false;
    }
    p.values = defaultValues();
    if (const auto* obj = root["values"].getDynamicObject()) {
        for (const auto& prop : obj->getProperties()) {
            const int i = indexOfSpec(prop.name.toString());
            if (i < 0) continue;  // a parameter of a newer version: ignored
            float v = 0.0f;
            if (!valueFor(i, prop.value, v)) {
                error = "bad value for " + prop.name.toString();
                return false;
            }
            p.values[static_cast<std::size_t>(i)] = v;
        }
    } else {
        error = "the preset has no values";
        return false;
    }
    // a user preset of the same name replaces the earlier one
    if (const int at = indexOf(p.name); at >= 0 && presets_[static_cast<std::size_t>(at)].user == user)
        presets_[static_cast<std::size_t>(at)] = std::move(p);
    else
        presets_.push_back(std::move(p));
    return true;
}

juce::StringArray PresetBank::addFolder(const juce::File& dir) {
    juce::StringArray rejected;
    auto files = dir.findChildFiles(juce::File::findFiles, false, "*.json");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) { return a.getFileName() < b.getFileName(); });
    for (const auto& f : files) {
        juce::String error;
        if (!add(f.loadFileAsString(), error, true)) rejected.add(f.getFileName() + ": " + error);
    }
    return rejected;
}

juce::String PresetBank::toJson(const juce::String& name, const juce::String& category, const std::vector<float>& values) {
    auto* vals = new juce::DynamicObject();
    const auto& specs = paramSpecs();
    for (std::size_t i = 0; i < specs.size() && i < values.size(); ++i) {
        const auto& s = specs[i];
        if (s.global) continue;  // the setup, not the sound
        if (s.kind == ParamSpec::Kind::Choice)
            vals->setProperty(s.id, s.choices[juce::jlimit(0, s.choices.size() - 1, juce::roundToInt(values[i]))]);
        else if (s.kind == ParamSpec::Kind::Int)
            vals->setProperty(s.id, juce::roundToInt(values[i]));
        else
            vals->setProperty(s.id, std::round(values[i] * 1000.0) / 1000.0);
    }
    auto* root = new juce::DynamicObject();
    root->setProperty("format", 1);
    root->setProperty("type", "program");
    root->setProperty("name", name);
    root->setProperty("category", category);
    root->setProperty("values", juce::var(vals));
    return juce::JSON::toString(juce::var(root));
}

int PresetBank::indexOf(const juce::String& name) const {
    for (std::size_t i = 0; i < presets_.size(); ++i)
        if (presets_[i].name == name) return static_cast<int>(i);
    return -1;
}

juce::StringArray PresetBank::categories() const {
    juce::StringArray c;
    for (const auto& p : presets_) c.addIfNotAlreadyThere(p.category);
    return c;
}

}  // namespace chaiplug
