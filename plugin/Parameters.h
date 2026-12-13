// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The host parameters: one table drives the parameter layout, the program
// read-out on the audio thread, the presets and the editor.
//
// Parameter IDs are part of saved projects and presets: never rename one;
// new parameters go at the end of their group. Display names may change.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <vector>

#include <chai/program.h>

namespace chaiplug {

struct ParamSpec {
    enum class Kind { Float, Int, Choice };
    juce::String id;
    juce::String name;
    juce::String group;  // editor row
    Kind kind = Kind::Float;
    float min = 0.0f, max = 1.0f, def = 0.0f;
    juce::StringArray choices = {};
    // a choice list long enough to need two cells on the panel
    bool wide = false;
    // a setting of the setup, not of the sound (MPE): presets neither store
    // nor change it, Init leaves it alone; the session keeps it
    bool global = false;
    // an Int that is a MIDI note: shown and typed as a name (C4 = 60)
    bool note = false;
};

// MIDI note names with C4 = 60 ("C-1" .. "G9"); text is a name such as
// "F#2", "Gb2" or "c4", or a note number. -1 if it is neither.
juce::String noteName(int note);
int noteFromText(const juce::String& text);

const std::vector<ParamSpec>& paramSpecs();
int indexOfSpec(const juce::String& id);  // -1 if unknown
const ParamSpec* findSpec(const juce::String& id);

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// Plain values, one per paramSpecs() entry (choices as their index).
std::vector<float> defaultValues();
chai::Program programFromValues(const std::vector<float>& values) noexcept;

// The names of the Texture types (strings, wavetables, FM).
juce::StringArray textureTypeNames();

// Raw-value pointers resolved once; read() fills a Program on the audio
// thread without allocating.
class ProgramReader {
public:
    explicit ProgramReader(juce::AudioProcessorValueTreeState& s);
    chai::Program read() const noexcept;
    std::vector<float> values() const;  // message thread

private:
    std::vector<std::atomic<float>*> v_;  // in paramSpecs() order
    mutable std::vector<float> values_;
};

}  // namespace chaiplug
