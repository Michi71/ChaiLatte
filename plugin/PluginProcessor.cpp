// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "PluginProcessor.h"

#include "FactorySamples.h"
#include "PluginEditor.h"

ChaiLatteProcessor::ChaiLatteProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "ChaiLatte", chaiplug::createLayout()),
      programReader_(apvts_) {
    limiterOn_ = apvts_.getRawParameterValue("limiter");
    // shared by every instance, loaded once per process
    engine_.setLibrary(&chaiplug::factorySamples());
    userFolder_ = defaultUserPresetFolder();
    reloadUserPresets();
    // A learned controller reaches its parameter within 10 ms. The timer only
    // runs while a controller is armed or assigned and the plugin is
    // prepared: an idle one would wake the host's event loop for nothing.
    midiLearn_.onActive = [this] { updateLearnTimer(); };
}

void ChaiLatteProcessor::updateLearnTimer() {
    const juce::ScopedLock lock(learnTimerLock_);
    if (playing_ && midiLearn_.active()) {
        if (!isTimerRunning()) startTimerHz(100);
    } else {
        stopTimer();
    }
}

void ChaiLatteProcessor::timerCallback() {
    midiLearn_.apply();
    updateLearnTimer();
}

// ---- presets

float ChaiLatteProcessor::value(const juce::String& id) const {
    const auto* v = apvts_.getRawParameterValue(id);
    return v ? v->load() : 0.0f;
}

void ChaiLatteProcessor::setValue(int specIndex, float plain) {
    if (specIndex < 0) return;
    const auto& s = chaiplug::paramSpecs()[static_cast<std::size_t>(specIndex)];
    if (auto* p = apvts_.getParameter(s.id)) p->setValueNotifyingHost(p->convertTo0to1(plain));
}

void ChaiLatteProcessor::resetToInit() {
    const auto defaults = chaiplug::defaultValues();
    const auto& specs = chaiplug::paramSpecs();
    for (std::size_t i = 0; i < defaults.size(); ++i)
        if (!specs[i].global) setValue(static_cast<int>(i), defaults[i]);
    presetIndex_ = -1;
}

int ChaiLatteProcessor::getNumPrograms() { return std::max(1, static_cast<int>(bank_.presets().size())); }

const juce::String ChaiLatteProcessor::getProgramName(int index) {
    const auto& p = bank_.presets();
    return index >= 0 && index < static_cast<int>(p.size()) ? p[static_cast<std::size_t>(index)].name : juce::String("Init");
}

void ChaiLatteProcessor::loadPreset(int index) {
    const auto& p = bank_.presets();
    if (index < 0 || index >= static_cast<int>(p.size())) return;
    const auto& values = p[static_cast<std::size_t>(index)].values;
    const auto& specs = chaiplug::paramSpecs();
    for (std::size_t i = 0; i < values.size() && i < specs.size(); ++i)
        if (!specs[i].global) setValue(static_cast<int>(i), values[i]);
    presetIndex_ = index;
}

juce::File ChaiLatteProcessor::defaultUserPresetFolder() {
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Chai Latte").getChildFile("Presets");
}

void ChaiLatteProcessor::setUserPresetFolder(const juce::File& dir) {
    userFolder_ = dir;
    reloadUserPresets();
}

void ChaiLatteProcessor::reloadUserPresets() {
    const juce::String current = presetIndex_ >= 0 ? bank_.presets()[static_cast<std::size_t>(presetIndex_)].name : juce::String();
    bank_ = chaiplug::PresetBank::factory();
    if (userFolder_.isDirectory()) bank_.addFolder(userFolder_);
    presetIndex_ = current.isEmpty() ? -1 : bank_.indexOf(current);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

juce::String ChaiLatteProcessor::savePreset(const juce::String& rawName, const juce::String& category) {
    const auto name = rawName.trim();
    if (name.isEmpty()) return "The preset needs a name.";
    const int existing = bank_.indexOf(name);
    if (existing >= 0 && !bank_.presets()[static_cast<std::size_t>(existing)].user)
        return "\"" + name + "\" is a factory preset; choose another name.";
    juce::String slug;
    for (auto c : name.toLowerCase()) slug += juce::CharacterFunctions::isLetterOrDigit(c) ? juce::String::charToString(c) : "_";
    if (!userFolder_.createDirectory()) return "Cannot create " + userFolder_.getFullPathName();
    const auto f = userFolder_.getChildFile("user_" + slug + ".json");
    // different names can share a file name ("Pad!" and "pad?")
    if (f.existsAsFile()) {
        const auto other = juce::JSON::parse(f.loadFileAsString())["name"].toString();
        if (other.isNotEmpty() && other != name)
            return "\"" + name + "\" would replace the file of \"" + other + "\"; choose another name.";
    }
    if (!f.replaceWithText(chaiplug::PresetBank::toJson(name, category, programReader_.values())))
        return "Cannot write " + f.getFullPathName();
    reloadUserPresets();
    presetIndex_ = bank_.indexOf(name);
    return {};
}

// ---- audio

void ChaiLatteProcessor::prepareToPlay(double sampleRate, int) {
    engine_.prepare(sampleRate);
    limiter_.prepare(sampleRate);
    setLatencySamples(limiter_.latency());  // the same with the limiter on or off
    {
        const juce::ScopedLock lock(learnTimerLock_);
        playing_ = true;
    }
    updateLearnTimer();
}

void ChaiLatteProcessor::releaseResources() {
    {
        const juce::ScopedLock lock(learnTimerLock_);
        playing_ = false;
    }
    updateLearnTimer();
}

bool ChaiLatteProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void ChaiLatteProcessor::handleMidi(const juce::MidiMessage& msg) {
    const int ch = msg.getChannel();  // 1..16
    if (msg.isController()) midiLearn_.controller(msg.getControllerNumber(), msg.getControllerValue());
    // MPE, lower zone: channels 2..16 carry each note's own bend, pressure
    // and slide; channel 1 stays the master channel for all of them
    const bool member = engine_.mpe() && ch >= 2;
    if (msg.isNoteOn())
        engine_.noteOn(ch, msg.getNoteNumber(), static_cast<float>(msg.getVelocity()) / 127.0f);
    else if (msg.isNoteOff())
        engine_.noteOff(ch, msg.getNoteNumber());
    else if (member && msg.isPitchWheel())
        engine_.channelBend(ch, static_cast<float>((msg.getPitchWheelValue() - 8192) / 8192.0));
    else if (member && msg.isChannelPressure())
        engine_.channelPressure(ch, static_cast<float>(msg.getChannelPressureValue()) / 127.0f);
    else if (member && msg.isControllerOfType(74))
        engine_.channelSlide(ch, static_cast<float>(msg.getControllerValue()) / 127.0f);
    else if (msg.isPitchWheel())
        engine_.pitchBend(static_cast<float>((msg.getPitchWheelValue() - 8192) / 8192.0));
    else if (msg.isChannelPressure())
        engine_.aftertouch(static_cast<float>(msg.getChannelPressureValue()) / 127.0f);
    else if (msg.isAftertouch())
        engine_.aftertouch(static_cast<float>(msg.getAfterTouchValue()) / 127.0f);
    else if (msg.isSustainPedalOn())
        engine_.sustainPedal(true);
    else if (msg.isSustainPedalOff())
        engine_.sustainPedal(false);
    else if (msg.isControllerOfType(1))
        engine_.modWheel(static_cast<float>(msg.getControllerValue()) / 127.0f);
    else if (member && msg.isControllerOfType(121)) {
        engine_.channelBend(ch, 0.0f);
        engine_.channelSlide(ch, 0.5f);
    } else if (msg.isControllerOfType(121)) {
        // Reset All Controllers: a wheel left behind must not colour every sound
        engine_.modWheel(0.0f);
        engine_.aftertouch(0.0f);
        engine_.pitchBend(0.0f);
    } else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        engine_.allNotesOff();
}

// Events take effect at their sample position: the block is rendered in
// pieces between them.
void ChaiLatteProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, buffer.getNumSamples());
    engine_.setProgram(programReader_.read());
    double bpm = 0.0, beat = -1.0;
    if (auto* head = getPlayHead()) {
        if (const auto pos = head->getPosition()) {
            if (const auto b = pos->getBpm()) bpm = *b;
            if (const auto ppq = pos->getPpqPosition(); ppq && pos->getIsPlaying()) beat = std::max(0.0, *ppq);
        }
    }
    engine_.setTransport(bpm, beat);
    const int n = buffer.getNumSamples();
    if (const juce::SpinLock::ScopedTryLockType lock(uiLock_); lock.isLocked() && !uiMidi_.isEmpty()) {
        midi.addEvents(uiMidi_, 0, -1, 0);
        uiMidi_.clear();
    }
    keyboard_.processNextMidiBuffer(midi, 0, n, true);

    float* l = buffer.getWritePointer(0);
    float* r = buffer.getWritePointer(1);
    int done = 0;
    for (const auto meta : midi) {
        const int at = std::clamp(meta.samplePosition, done, n);
        if (at > done) {
            engine_.render(l + done, r + done, at - done);
            done = at;
        }
        handleMidi(meta.getMessage());
    }
    if (n > done) engine_.render(l + done, r + done, n - done);
    // The voices add up: a chord played hard can go over full scale.
    limiter_.setOn(limiterOn_->load() > 0.5f);
    limiter_.process(l, r, n);
    arpStep_.store(engine_.arpStep(), std::memory_order_relaxed);
    voices_.store(engine_.textureVoices(), std::memory_order_relaxed);
    modWheel_.store(engine_.modWheelValue(), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* ChaiLatteProcessor::createEditor() { return new ChaiLatteEditor(*this); }

// ---- state

void ChaiLatteProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts_.copyState();
    state.setProperty("preset", presetIndex_ >= 0 ? getProgramName(presetIndex_) : juce::String(), nullptr);
    if (midiLearn_.any()) state.setProperty("midiLearn", juce::JSON::toString(midiLearn_.toVar(), true), nullptr);
    if (editorWidth_ > 0) state.setProperty("editorWidth", editorWidth_, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void ChaiLatteProcessor::setStateInformation(const void* data, int sizeInBytes) {
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (!xml || !xml->hasTagName(apvts_.state.getType())) return;
    auto state = juce::ValueTree::fromXml(*xml);
    const juce::String presetName = state.getProperty("preset").toString();
    midiLearn_.fromVar(juce::JSON::parse(state.getProperty("midiLearn").toString()));
    if (const int width = state.getProperty("editorWidth", 0); width > 0) editorWidth_ = width;
    for (const auto* p : {"preset", "midiLearn", "editorWidth"}) state.removeProperty(p, nullptr);
    apvts_.replaceState(state);
    presetIndex_ = bank_.indexOf(presetName);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ChaiLatteProcessor(); }
