// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// MIDI learn, as in Donald D500: control changes move parameters. A parameter
// is armed in the editor; the next control change that arrives is assigned to
// it. One controller moves one parameter, and a parameter has one controller.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

namespace chaiplug {

class MidiLearn {
public:
    explicit MidiLearn(juce::AudioProcessorValueTreeState& apvts);

    // Bank select, the sustain pedal and the channel mode messages keep their
    // meaning and cannot be assigned.
    static bool learnable(int cc) noexcept { return cc > 0 && cc < 120 && cc != 32 && cc != 64; }

    // Audio thread: a control change arrived. Allocates and locks nothing.
    void controller(int cc, int value) noexcept;

    // Message thread from here on.
    // Moves the parameters to the values that arrived since the last call.
    void apply();
    // Arms a parameter (an empty or unknown id disarms).
    void learn(const juce::String& parameterId);
    juce::String learning() const;
    int controllerOf(const juce::String& parameterId) const;  // -1: none
    void assign(int cc, const juce::String& parameterId);
    void clear(const juce::String& parameterId);
    void clearAll();
    bool any() const;
    // A parameter is armed or a controller is assigned: only then does
    // apply() have anything to do.
    bool active() const { return armed_.load() >= 0 || any(); }
    // Called by learn() and assign(), on their thread, when there is something
    // to apply from now on.
    std::function<void()> onActive;
    // {"cc74": "vdf_cutoff", ...}, for the session state.
    juce::var toVar() const;
    void fromVar(const juce::var& v);

private:
    int indexOf(const juce::String& parameterId) const;

    std::vector<juce::RangedAudioParameter*> params_;
    std::array<std::atomic<int>, 128> map_;      // controller -> parameter index, -1 none
    std::array<std::atomic<int>, 128> pending_;  // controller -> value not yet applied, -1 none
    std::atomic<int> armed_{-1};
};

}  // namespace chaiplug
