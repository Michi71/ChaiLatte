// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <chai/engine.h>
#include <chai/fx/limiter.h>

#include "MidiLearn.h"
#include "Parameters.h"
#include "PresetBank.h"

// The host parameters are the program being played and edited. Presets
// (factory and user) are loaded into them; the host's program list is the
// preset list.
class ChaiLatteProcessor final : public juce::AudioProcessor, private juce::Timer {
public:
    ChaiLatteProcessor();
    // A host may delete the plugin on another thread than the timer's.
    ~ChaiLatteProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 15.0; }  // longest reverb

    // Host programs: the presets.
    int getNumPrograms() override;
    int getCurrentProgram() override { return std::max(0, presetIndex_); }
    void setCurrentProgram(int index) override { loadPreset(index); }
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& parameters() noexcept { return apvts_; }
    // Controllers assigned to parameters (right click on a control); kept
    // with the session, not with a preset.
    chaiplug::MidiLearn& midiLearn() noexcept { return midiLearn_; }
    bool learnTimerRunning() const noexcept { return isTimerRunning(); }
    int editorWidth() const noexcept { return editorWidth_; }
    void setEditorWidth(int width) noexcept { editorWidth_ = width; }

    // What the editor shows of the audio thread: as of the last block.
    int arpStep() const noexcept { return arpStep_.load(std::memory_order_relaxed); }
    int textureVoices() const noexcept { return voices_.load(std::memory_order_relaxed); }
    float modWheel() const noexcept { return modWheel_.load(std::memory_order_relaxed); }

    // ---- presets (message thread)
    void loadPreset(int index);
    int presetIndex() const noexcept { return presetIndex_; }  // -1: edited / init
    void resetToInit();
    const chaiplug::PresetBank& bank() const noexcept { return bank_; }
    static juce::File defaultUserPresetFolder();  // ~/Music/Chai Latte/Presets
    const juce::File& userPresetFolder() const noexcept { return userFolder_; }
    void setUserPresetFolder(const juce::File& dir);
    // Saves the parameters as a user preset; the same name overwrites.
    // Returns an error text, empty on success.
    juce::String savePreset(const juce::String& name, const juce::String& category = "User");

    // Plain value of a parameter (choices as index), and setting one.
    float value(const juce::String& id) const;
    const chai::Engine& engine() const noexcept { return engine_; }
    void setValue(int specIndex, float plain);

    // The on-screen keyboard's notes are merged into the MIDI input.
    juce::MidiKeyboardState& keyboardState() noexcept { return keyboard_; }
    // Messages from the editor's wheels (any thread), merged at the next block.
    void addUiMidi(const juce::MidiMessage& m) {
        const juce::SpinLock::ScopedLockType lock(uiLock_);
        uiMidi_.addEvent(m, 0);
    }

private:
    void handleMidi(const juce::MidiMessage& msg);
    void timerCallback() override;
    void updateLearnTimer();
    void reloadUserPresets();

    juce::AudioProcessorValueTreeState apvts_;
    chaiplug::MidiLearn midiLearn_{apvts_};
    juce::CriticalSection learnTimerLock_;
    bool playing_ = false;
    int editorWidth_ = 0;
    chaiplug::ProgramReader programReader_;
    chai::Engine engine_;
    chai::fx::Limiter limiter_;  // last: keeps the output below full scale
    std::atomic<float>* limiterOn_ = nullptr;
    juce::MidiKeyboardState keyboard_;
    juce::SpinLock uiLock_;
    juce::MidiBuffer uiMidi_;
    std::atomic<int> arpStep_{-1}, voices_{0};
    std::atomic<float> modWheel_{0.0f};

    chaiplug::PresetBank bank_ = chaiplug::PresetBank::factory();
    juce::File userFolder_;
    int presetIndex_ = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChaiLatteProcessor)
};
