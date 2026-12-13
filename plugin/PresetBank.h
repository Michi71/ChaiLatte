// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Presets: the factory programs compiled into the plugin (assets/presets/
// *.json, written by tools/presets/make_presets.py) and the user's from a
// folder. A preset holds parameter values by id; choices are written as
// their labels so that a file stays readable and survives a reordered list.
// Values a preset does not name keep their defaults.
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace chaiplug {

struct Preset {
    juce::String name, category;
    bool user = false;
    std::vector<float> values;  // plain values in paramSpecs() order
};

class PresetBank {
public:
    static const PresetBank& factory();

    // Parses one preset file's text; returns false with a reason if it is
    // not a valid preset (public for the tests).
    bool add(const juce::String& json, juce::String& error, bool user = false);

    // Adds the *.json files of a folder, in file-name order, as user
    // presets; returns the files it rejected.
    juce::StringArray addFolder(const juce::File& dir);

    // JSON text of a preset: every value, choices as labels.
    static juce::String toJson(const juce::String& name, const juce::String& category, const std::vector<float>& values);

    const std::vector<Preset>& presets() const noexcept { return presets_; }
    int indexOf(const juce::String& name) const;
    juce::StringArray categories() const;

private:
    std::vector<Preset> presets_;
};

// Converts a preset value (a number, or a choice label) for the spec at index.
bool valueFor(int specIndex, const juce::var& v, float& out);

}  // namespace chaiplug
