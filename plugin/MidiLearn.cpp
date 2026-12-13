// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "MidiLearn.h"

namespace chaiplug {

MidiLearn::MidiLearn(juce::AudioProcessorValueTreeState& apvts) {
    for (auto* base : apvts.processor.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(base)) params_.push_back(p);
    for (auto& m : map_) m.store(-1);
    for (auto& p : pending_) p.store(-1);
}

void MidiLearn::controller(int cc, int value) noexcept {
    if (!learnable(cc)) return;
    const auto at = static_cast<std::size_t>(cc);
    if (int armed = armed_.load(); armed >= 0 && armed_.compare_exchange_strong(armed, -1)) {
        for (auto& m : map_)
            if (m.load() == armed) m.store(-1);
        map_[at].store(armed);
    }
    if (map_[at].load() >= 0) pending_[at].store(juce::jlimit(0, 127, value));
}

void MidiLearn::apply() {
    for (std::size_t cc = 0; cc < pending_.size(); ++cc) {
        const int value = pending_[cc].exchange(-1);
        const int index = map_[cc].load();
        if (value < 0 || index < 0) continue;
        auto* p = params_[static_cast<std::size_t>(index)];
        const float to = static_cast<float>(value) / 127.0f;
        if (!juce::exactlyEqual(p->getValue(), to)) p->setValueNotifyingHost(to);
    }
}

int MidiLearn::indexOf(const juce::String& parameterId) const {
    for (std::size_t i = 0; i < params_.size(); ++i)
        if (params_[i]->getParameterID() == parameterId) return static_cast<int>(i);
    return -1;
}

void MidiLearn::learn(const juce::String& parameterId) {
    const int index = indexOf(parameterId);
    armed_.store(index);
    if (index >= 0 && onActive) onActive();
}

juce::String MidiLearn::learning() const {
    const int armed = armed_.load();
    return armed >= 0 ? params_[static_cast<std::size_t>(armed)]->getParameterID() : juce::String();
}

int MidiLearn::controllerOf(const juce::String& parameterId) const {
    const int index = indexOf(parameterId);
    if (index < 0) return -1;
    for (std::size_t cc = 0; cc < map_.size(); ++cc)
        if (map_[cc].load() == index) return static_cast<int>(cc);
    return -1;
}

void MidiLearn::assign(int cc, const juce::String& parameterId) {
    const int index = indexOf(parameterId);
    if (!learnable(cc) || index < 0) return;
    for (auto& m : map_)
        if (m.load() == index) m.store(-1);
    map_[static_cast<std::size_t>(cc)].store(index);
    if (onActive) onActive();
}

void MidiLearn::clear(const juce::String& parameterId) {
    const int index = indexOf(parameterId);
    if (index < 0) return;
    for (auto& m : map_)
        if (m.load() == index) m.store(-1);
    int armed = index;
    armed_.compare_exchange_strong(armed, -1);
}

void MidiLearn::clearAll() {
    armed_.store(-1);
    for (auto& m : map_) m.store(-1);
    for (auto& p : pending_) p.store(-1);
}

bool MidiLearn::any() const {
    for (const auto& m : map_)
        if (m.load() >= 0) return true;
    return false;
}

juce::var MidiLearn::toVar() const {
    auto object = std::make_unique<juce::DynamicObject>();
    for (std::size_t cc = 0; cc < map_.size(); ++cc)
        if (const int index = map_[cc].load(); index >= 0)
            object->setProperty(juce::Identifier("cc" + juce::String(static_cast<int>(cc))),
                                params_[static_cast<std::size_t>(index)]->getParameterID());
    return juce::var(object.release());
}

void MidiLearn::fromVar(const juce::var& v) {
    clearAll();
    if (const auto* object = v.getDynamicObject())
        for (const auto& prop : object->getProperties())
            assign(prop.name.toString().fromFirstOccurrenceOf("cc", false, false).getIntValue(), prop.value.toString());
}

}  // namespace chaiplug
