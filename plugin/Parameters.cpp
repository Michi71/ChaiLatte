// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "Parameters.h"

#include <unordered_map>

#include <chai/arp.h>
#include <chai/effects.h>
#include <chai/fm.h>
#include <chai/strings.h>
#include <chai/wavetable.h>

#include "FactorySamples.h"

namespace chaiplug {

namespace {

using K = ParamSpec::Kind;

const juce::StringArray kBy{"Fixed", "Mod Wheel", "Aftertouch"};
const juce::StringArray kLfoWaves{"Sine", "Triangle", "Square", "Saw Up", "Saw Down"};
const juce::StringArray kOnOff{"Off", "On"};
const juce::StringArray kSends{"FX 1", "FX 2", "Direct"};

juce::StringArray channels() {
    juce::StringArray a{"Omni"};
    for (int c = 1; c <= 16; ++c) a.add(juce::String(c));
    return a;
}

ParamSpec flt(const juce::String& id, const juce::String& name, const juce::String& group, float def, float lo = 0.0f, float hi = 1.0f) {
    return {id, name, group, K::Float, lo, hi, def};
}
ParamSpec in(const juce::String& id, const juce::String& name, const juce::String& group, int lo, int hi, int def) {
    return {id, name, group, K::Int, static_cast<float>(lo), static_cast<float>(hi), static_cast<float>(def)};
}
ParamSpec nt(const juce::String& id, const juce::String& name, const juce::String& group, int def) {
    ParamSpec s = in(id, name, group, 0, 127, def);
    s.note = true;
    return s;
}
ParamSpec ch(const juce::String& id, const juce::String& name, const juce::String& group, const juce::StringArray& c, int def, bool wide = false) {
    return {id, name, group, K::Choice, 0.0f, static_cast<float>(c.size() - 1), static_cast<float>(def), c, wide};
}

// The routing and range of a part: prefix_xx, in the row "<Part> Part".
void addCommon(std::vector<ParamSpec>& v, const juce::String& p, const juce::String& group, const chai::PartCommon& d) {
    v.push_back(flt(p + "_volume", "Volume", group, d.volume));
    v.push_back(flt(p + "_pan", "Pan", group, d.pan, -1.0f, 1.0f));
    v.push_back(flt(p + "_velo", "Velo Sens", group, d.veloSens));
    v.push_back(in(p + "_bend", "Bend Range", group, 0, 12, d.bendRange));
    v.push_back(ch(p + "_channel", "Channel", group, channels(), d.channel));
    v.push_back(nt(p + "_min_note", "Min Note", group, d.minNote));
    v.push_back(nt(p + "_max_note", "Max Note", group, d.maxNote));
    v.push_back(in(p + "_transpose", "Transpose", group, -24, 24, d.transpose));
    v.push_back(ch(p + "_arp", "Arp/Seq", group, kOnOff, d.arp ? 1 : 0));
    v.push_back(ch(p + "_send", "Send To", group, kSends, static_cast<int>(d.send)));
}

std::vector<ParamSpec> build() {
    const chai::Program d;
    std::vector<ParamSpec> v;
    const auto& t = d.texture;
    // ---- Texture
    v.push_back(ch("tx_type", "Type", "Texture", textureTypeNames(), t.type, true));
    v.push_back(flt("tx_variation", "Variation", "Texture", t.variation));
    v.push_back(flt("tx_animate", "Animate", "Texture", t.animate));
    v.push_back(flt("tx_depth", "Depth", "Texture", t.depth));
    v.push_back(in("tx_pitch", "Pitch", "Texture", -24, 24, t.pitch));
    v.push_back(ch("tx_ens_type", "Ensemble", "Ensemble", {"Strings", "Str+Ch", "Wide"}, t.ensembleType, true));
    v.push_back(flt("tx_ensemble", "Amount", "Ensemble", t.ensemble));
    v.push_back(flt("tx_ani_speed", "Ani Speed", "Texture Mods", t.aniSpeed));
    v.push_back(ch("tx_ani_by", "Ani By", "Texture Mods", kBy, static_cast<int>(t.aniBy), true));
    v.push_back(ch("tx_ani_wave", "Ani Wave", "Texture Mods", kLfoWaves, t.aniWave));
    v.push_back(flt("tx_vib_depth", "Vib Depth", "Texture Mods", t.vibDepth));
    v.push_back(flt("tx_vib_speed", "Vib Speed", "Texture Mods", t.vibSpeed));
    v.push_back(ch("tx_vib_by", "Vib By", "Texture Mods", kBy, static_cast<int>(t.vibBy), true));
    v.push_back(flt("tx_feedback", "FM Feedback", "Texture Mods", t.feedback));
    v.push_back(flt("tx_cutoff", "Cutoff", "Texture Filter", t.cutoff));
    v.push_back(flt("tx_resonance", "Resonance", "Texture Filter", t.resonance));
    v.push_back(flt("tx_filter_env", "Filter Env", "Texture Filter", t.filterEnv, -1.0f, 1.0f));
    v.push_back(flt("tx_cut_depth", "Cut Depth", "Texture Filter", t.cutDepth));
    v.push_back(flt("tx_cut_speed", "Cut Speed", "Texture Filter", t.cutSpeed));
    v.push_back(ch("tx_cut_by", "Cut By", "Texture Filter", kBy, static_cast<int>(t.cutBy), true));
    v.push_back(ch("tx_cut_wave", "Cut Wave", "Texture Filter", kLfoWaves, t.cutWave));
    v.push_back(flt("tx_attack", "Attack", "Texture Env", t.attack));
    v.push_back(flt("tx_decay", "Decay", "Texture Env", t.decay));
    v.push_back(flt("tx_sustain", "Sustain", "Texture Env", t.sustain));
    v.push_back(flt("tx_release", "Release", "Texture Env", t.release));
    v.push_back(flt("tx_mod_attack", "Attack", "Mod Env", t.modAttack));
    v.push_back(flt("tx_mod_decay", "Decay", "Mod Env", t.modDecay));
    v.push_back(flt("tx_mod_sustain", "Sustain", "Mod Env", t.modSustain));
    v.push_back(flt("tx_mod_release", "Release", "Mod Env", t.modRelease));
    addCommon(v, "tx", "Texture Part", t.common);

    // ---- Lines
    const auto& l = d.lines;
    v.push_back(flt("ln_shape", "Shape", "Lines", l.shape));
    v.push_back(ch("ln_select", "Select", "Lines", {"Pulse", "Saw"}, l.saw ? 1 : 0));
    v.push_back(flt("ln_detune", "Detune", "Lines", l.detune));
    v.push_back(flt("ln_tremolo", "Tremolo", "Lines", l.tremolo));
    v.push_back(flt("ln_vibrato", "Vibrato", "Lines", l.vibrato));
    v.push_back(flt("ln_pwm", "PWM", "Lines", l.pwm));
    v.push_back(flt("ln_attack", "Attack", "Lines Env", l.attack));
    v.push_back(flt("ln_decay", "Decay", "Lines Env", l.decay));
    v.push_back(ch("ln_env", "Env Mode", "Lines Env", {"Trigger", "Sustain"}, l.sustain ? 1 : 0));
    v.push_back(in("ln_octave", "Octave", "Lines Env", -2, 2, l.octave));
    v.push_back(ch("ln_mode", "Mode", "Lines Voice", {"Poly", "Mono", "Legato"}, static_cast<int>(l.mode)));
    v.push_back(ch("ln_glide", "Glide", "Lines Voice", {"Off", "On", "Legato"}, static_cast<int>(l.glide)));
    v.push_back(flt("ln_glide_time", "Glide Time", "Lines Voice", l.glideTime));
    addCommon(v, "ln", "Lines Part", l.common);

    // ---- Section
    const auto& s = d.section;
    juce::StringArray inst;
    for (const auto& n : factorySampleNames()) inst.add(n);
    if (inst.isEmpty()) inst.add("(none)");
    v.push_back(ch("sc_instrument", "Instrument", "Section", inst, s.instrument, true));
    v.push_back(in("sc_octave", "Octave", "Section", -2, 2, s.octave));
    v.push_back(flt("sc_attack", "Attack", "Section", s.attack));
    v.push_back(flt("sc_release", "Release", "Section", s.release));
    v.push_back(flt("sc_tone", "Tone", "Section", s.tone));
    v.push_back(flt("sc_expression", "Expression", "Section Play", s.expression));
    v.push_back(flt("sc_vibrato", "Vibrato", "Section Play", s.vibrato));
    v.push_back(flt("sc_ensemble", "Ensemble", "Section Play", s.ensemble));
    addCommon(v, "sc", "Section Part", s.common);

    // ---- Effects
    const auto& f = d.fx;
    juce::StringArray fx1;
    for (const auto* n : chai::fx1Names()) fx1.add(n);
    v.push_back(ch("fx1_on", "FX 1", "FX 1", kOnOff, f.fx1On ? 1 : 0));
    v.push_back(ch("fx1_type", "Type", "FX 1", fx1, static_cast<int>(f.fx1), true));
    v.push_back(flt("fx1_amount", "Amount", "FX 1", f.fx1Amount));
    v.push_back(flt("fx1_control", "Control", "FX 1", f.fx1Control));
    v.push_back(flt("fx1_amount2", "Amount 2", "FX 1", f.fx1Amount2));
    v.push_back(flt("fx1_control2", "Control 2", "FX 1", f.fx1Control2));
    v.push_back(ch("fx2_on", "Reverb", "FX 2", kOnOff, f.fx2On ? 1 : 0));
    v.push_back(flt("fx2_mix", "Mix", "FX 2", f.fx2Mix));
    v.push_back(flt("fx2_decay", "Decay", "FX 2", f.fx2Decay));
    v.push_back(flt("fx2_tone", "Tone", "FX 2", f.fx2Tone));
    v.push_back(flt("fx2_shimmer", "Shimmer", "FX 2", f.fx2Shimmer));
    v.push_back(ch("fx_routing", "Routing", "FX 2", {"Serial", "Parallel"}, f.parallel ? 1 : 0));

    // ---- Arpeggiator / sequencer
    const auto& a = d.arp;
    juce::StringArray div;
    for (const auto* n : chai::arpDivisionNames()) div.add(n);
    v.push_back(ch("arp_mode", "Mode", "Arp", {"Off", "Arp", "Seq"}, static_cast<int>(a.mode)));
    v.push_back(ch("arp_pattern", "Pattern", "Arp", {"Up", "Down", "Up/Down", "Random", "Order", "Chord"}, static_cast<int>(a.pattern)));
    v.push_back(in("arp_octaves", "Octaves", "Arp", 1, 4, a.octaves));
    v.push_back(ch("arp_division", "Rate", "Arp", div, a.division));
    v.push_back(flt("arp_gate", "Gate", "Arp", a.gate));
    v.push_back(flt("arp_swing", "Swing", "Arp", a.swing));
    v.push_back(ch("arp_hold", "Hold", "Arp", kOnOff, a.hold ? 1 : 0));
    v.push_back(in("arp_tempo", "Tempo", "Arp", 40, 240, static_cast<int>(a.tempo)));
    v.push_back(in("seq_length", "Steps", "Arp", 1, chai::ArpParams::kSteps, a.length));
    for (int k = 1; k <= chai::ArpParams::kSteps; ++k) {
        const juce::String p = "seq" + juce::String(k) + "_", n = "Step " + juce::String(k) + " ";
        const auto& st = a.steps[static_cast<std::size_t>(k - 1)];
        v.push_back(ch(p + "on", n + "On", "Steps", kOnOff, st.on ? 1 : 0));
        v.push_back(in(p + "tr", n + "Transpose", "Steps", -24, 24, st.transpose));
        v.push_back(ch(p + "tie", n + "Tie", "Steps", kOnOff, st.tie ? 1 : 0));
        v.push_back(flt(p + "vel", n + "Velocity", "Steps", st.velocity));
    }

    v.push_back(flt("volume", "Volume", "Master", d.volume));

    // ---- MPE (global: kept across presets)
    const auto& m = d.mpe;
    for (auto spec : {ch("mpe_on", "Mode", "MPE", {"Off", "On"}, m.on ? 1 : 0),
                      in("mpe_bend", "Bend Range", "MPE", 1, 96, m.bendRange),
                      flt("mpe_pressure", "Pressure > Level", "MPE", m.pressure),
                      flt("mpe_slide", "Slide > Tone", "MPE", m.slide)}) {
        spec.global = true;
        v.push_back(spec);
    }
    return v;
}

}  // namespace

juce::StringArray textureTypeNames() {
    juce::StringArray a{"Strings"};
    for (const auto* n : chai::Wavetables::names()) a.add(n);
    for (const auto& t : chai::fmTypes()) a.add(t.name);
    return a;
}

const std::vector<ParamSpec>& paramSpecs() {
    static const std::vector<ParamSpec> specs = build();
    return specs;
}

int indexOfSpec(const juce::String& id) {
    static const std::unordered_map<juce::String, int> index = [] {
        std::unordered_map<juce::String, int> m;
        const auto& s = paramSpecs();
        for (std::size_t i = 0; i < s.size(); ++i) m[s[i].id] = static_cast<int>(i);
        return m;
    }();
    const auto it = index.find(id);
    return it == index.end() ? -1 : it->second;
}

const ParamSpec* findSpec(const juce::String& id) {
    const int i = indexOfSpec(id);
    return i < 0 ? nullptr : &paramSpecs()[static_cast<std::size_t>(i)];
}

juce::String noteName(int note) {
    return juce::MidiMessage::getMidiNoteName(juce::jlimit(0, 127, note), true, true, 4);
}

int noteFromText(const juce::String& text) {
    const auto t = text.trim();
    if (t.isEmpty()) return -1;
    if (t.containsOnly("0123456789")) {
        const int n = t.getIntValue();
        return n <= 127 ? n : -1;
    }
    static const int kPitch[] = {9, 11, 0, 2, 4, 5, 7};  // A..G
    const auto letter = juce::CharacterFunctions::toUpperCase(t[0]);
    if (letter < 'A' || letter > 'G') return -1;
    int pc = kPitch[letter - 'A'];
    int i = 1;
    for (; i < t.length() && (t[i] == '#' || t[i] == 'b'); ++i) pc += t[i] == '#' ? 1 : -1;
    const auto octave = t.substring(i).trim();
    if (octave.isEmpty() || !octave.trimCharactersAtStart("-").containsOnly("0123456789")) return -1;
    const int n = (octave.getIntValue() + 1) * 12 + pc;
    return n >= 0 && n <= 127 ? n : -1;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& s : paramSpecs()) {
        const juce::ParameterID pid{s.id, 1};
        // the host lists every parameter in one list: "Lines Part Volume", not "Volume"
        const juce::String name = s.group == "Steps" || s.group == "Master" ? s.name : s.group + " " + s.name;
        switch (s.kind) {
            case K::Float: {
                auto attr = juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    [](float x, int) { return juce::String(x, 2); });
                layout.add(std::make_unique<juce::AudioParameterFloat>(pid, name, juce::NormalisableRange<float>(s.min, s.max, 0.001f), s.def, attr));
                break;
            }
            case K::Int: {
                auto attr = juce::AudioParameterIntAttributes();
                if (s.note)
                    attr = attr.withStringFromValueFunction([](int x, int) { return noteName(x); })
                               .withValueFromStringFunction([](const juce::String& t) {
                                   const int n = noteFromText(t);
                                   return n < 0 ? 60 : n;
                               });
                layout.add(std::make_unique<juce::AudioParameterInt>(pid, name, static_cast<int>(s.min), static_cast<int>(s.max), static_cast<int>(s.def), attr));
                break;
            }
            case K::Choice:
                layout.add(std::make_unique<juce::AudioParameterChoice>(pid, name, s.choices, static_cast<int>(s.def)));
                break;
        }
    }
    // Not part of a preset: a lookahead limiter at -1 dBFS at the output, so that chords played hard do not clip.
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"limiter", 1}, "Safety Limiter",
                                                            juce::StringArray{"Off", "On"}, 1));
    return layout;
}

std::vector<float> defaultValues() {
    std::vector<float> v;
    for (const auto& s : paramSpecs()) v.push_back(s.def);
    return v;
}

namespace {

// The index of every parameter the program reads, found once (on the message
// thread: ProgramReader's constructor asks first), so that the audio thread
// reads by index without building a string or touching a map.
#define CHAI_PARAM_IDS(X) \
    X(tx_type) X(tx_variation) X(tx_animate) X(tx_depth) X(tx_pitch) X(tx_ens_type) \
    X(tx_ensemble) X(tx_ani_speed) X(tx_ani_by) X(tx_ani_wave) X(tx_vib_depth) X(tx_vib_speed) \
    X(tx_vib_by) X(tx_feedback) X(tx_cutoff) X(tx_resonance) X(tx_filter_env) X(tx_cut_depth) \
    X(tx_cut_speed) X(tx_cut_by) X(tx_cut_wave) X(tx_attack) X(tx_decay) X(tx_sustain) \
    X(tx_release) X(tx_mod_attack) X(tx_mod_decay) X(tx_mod_sustain) X(tx_mod_release) X(ln_shape) \
    X(ln_select) X(ln_detune) X(ln_tremolo) X(ln_vibrato) X(ln_pwm) X(ln_attack) \
    X(ln_decay) X(ln_env) X(ln_octave) X(ln_mode) X(ln_glide) X(ln_glide_time) \
    X(sc_instrument) X(sc_octave) X(sc_attack) X(sc_release) X(sc_tone) X(sc_expression) \
    X(sc_vibrato) X(sc_ensemble) X(fx1_on) X(fx1_type) X(fx1_amount) X(fx1_control) \
    X(fx1_amount2) X(fx1_control2) X(fx2_on) X(fx2_mix) X(fx2_decay) X(fx2_tone) \
    X(fx2_shimmer) X(fx_routing) X(arp_mode) X(arp_pattern) X(arp_octaves) X(arp_division) \
    X(arp_gate) X(arp_swing) X(arp_hold) X(arp_tempo) X(seq_length) X(seq1_on) \
    X(volume) X(tx_volume) X(tx_pan) X(tx_velo) X(tx_bend) X(tx_channel) \
    X(tx_min_note) X(tx_max_note) X(tx_transpose) X(tx_arp) X(tx_send) X(ln_volume) \
    X(ln_pan) X(ln_velo) X(ln_bend) X(ln_channel) X(ln_min_note) X(ln_max_note) \
    X(ln_transpose) X(ln_arp) X(ln_send) X(sc_volume) X(sc_pan) X(sc_velo) \
    X(sc_bend) X(sc_channel) X(sc_min_note) X(sc_max_note) X(sc_transpose) X(sc_arp) \
    X(sc_send) X(mpe_on) X(mpe_bend) X(mpe_pressure) X(mpe_slide)

struct Idx {
#define CHAI_DECLARE(n) int n = -1;
    CHAI_PARAM_IDS(CHAI_DECLARE)
#undef CHAI_DECLARE
};

const Idx& idx() {
    static const Idx i = [] {
        Idx r;
#define CHAI_FIND(n) r.n = indexOfSpec(#n);
        CHAI_PARAM_IDS(CHAI_FIND)
#undef CHAI_FIND
        return r;
    }();
    return i;
}

struct Values {
    const std::vector<float>& v;
    float f(int i) const noexcept { return i >= 0 && static_cast<std::size_t>(i) < v.size() ? v[static_cast<std::size_t>(i)] : 0.0f; }
    int i(int k) const noexcept { return static_cast<int>(std::lround(f(k))); }
    bool b(int k) const noexcept { return i(k) != 0; }
};

struct CommonIdx {
    int volume, pan, velo, bend, channel, minNote, maxNote, transpose, arp, send;
};

void readCommon(const Values& x, const CommonIdx& d, chai::PartCommon& c) noexcept {
    c.volume = x.f(d.volume);
    c.pan = x.f(d.pan);
    c.veloSens = x.f(d.velo);
    c.bendRange = x.i(d.bend);
    c.channel = x.i(d.channel);
    c.minNote = x.i(d.minNote);
    c.maxNote = x.i(d.maxNote);
    c.transpose = x.i(d.transpose);
    c.arp = x.b(d.arp);
    c.send = static_cast<chai::Send>(std::clamp(x.i(d.send), 0, 2));
}

}  // namespace

chai::Program programFromValues(const std::vector<float>& values) noexcept {
    chai::Program p;
    const Values x{values};
    const Idx& n = idx();
    auto& t = p.texture;
    t.type = x.i(n.tx_type);
    t.variation = x.f(n.tx_variation);
    t.animate = x.f(n.tx_animate);
    t.depth = x.f(n.tx_depth);
    t.pitch = x.i(n.tx_pitch);
    t.ensembleType = x.i(n.tx_ens_type);
    t.ensemble = x.f(n.tx_ensemble);
    t.aniSpeed = x.f(n.tx_ani_speed);
    t.aniBy = static_cast<chai::ModBy>(x.i(n.tx_ani_by));
    t.aniWave = x.i(n.tx_ani_wave);
    t.vibDepth = x.f(n.tx_vib_depth);
    t.vibSpeed = x.f(n.tx_vib_speed);
    t.vibBy = static_cast<chai::ModBy>(x.i(n.tx_vib_by));
    t.feedback = x.f(n.tx_feedback);
    t.cutoff = x.f(n.tx_cutoff);
    t.resonance = x.f(n.tx_resonance);
    t.filterEnv = x.f(n.tx_filter_env);
    t.cutDepth = x.f(n.tx_cut_depth);
    t.cutSpeed = x.f(n.tx_cut_speed);
    t.cutBy = static_cast<chai::ModBy>(x.i(n.tx_cut_by));
    t.cutWave = x.i(n.tx_cut_wave);
    t.attack = x.f(n.tx_attack);
    t.decay = x.f(n.tx_decay);
    t.sustain = x.f(n.tx_sustain);
    t.release = x.f(n.tx_release);
    t.modAttack = x.f(n.tx_mod_attack);
    t.modDecay = x.f(n.tx_mod_decay);
    t.modSustain = x.f(n.tx_mod_sustain);
    t.modRelease = x.f(n.tx_mod_release);
    readCommon(x, {n.tx_volume, n.tx_pan, n.tx_velo, n.tx_bend, n.tx_channel, n.tx_min_note, n.tx_max_note, n.tx_transpose, n.tx_arp, n.tx_send}, t.common);

    auto& l = p.lines;
    l.shape = x.f(n.ln_shape);
    l.saw = x.b(n.ln_select);
    l.detune = x.f(n.ln_detune);
    l.tremolo = x.f(n.ln_tremolo);
    l.vibrato = x.f(n.ln_vibrato);
    l.pwm = x.f(n.ln_pwm);
    l.attack = x.f(n.ln_attack);
    l.decay = x.f(n.ln_decay);
    l.sustain = x.b(n.ln_env);
    l.octave = x.i(n.ln_octave);
    l.mode = static_cast<chai::LinesMode>(x.i(n.ln_mode));
    l.glide = static_cast<chai::Glide>(x.i(n.ln_glide));
    l.glideTime = x.f(n.ln_glide_time);
    readCommon(x, {n.ln_volume, n.ln_pan, n.ln_velo, n.ln_bend, n.ln_channel, n.ln_min_note, n.ln_max_note, n.ln_transpose, n.ln_arp, n.ln_send}, l.common);

    auto& s = p.section;
    s.instrument = x.i(n.sc_instrument);
    s.octave = x.i(n.sc_octave);
    s.attack = x.f(n.sc_attack);
    s.release = x.f(n.sc_release);
    s.tone = x.f(n.sc_tone);
    s.expression = x.f(n.sc_expression);
    s.vibrato = x.f(n.sc_vibrato);
    s.ensemble = x.f(n.sc_ensemble);
    readCommon(x, {n.sc_volume, n.sc_pan, n.sc_velo, n.sc_bend, n.sc_channel, n.sc_min_note, n.sc_max_note, n.sc_transpose, n.sc_arp, n.sc_send}, s.common);

    auto& f = p.fx;
    f.fx1On = x.b(n.fx1_on);
    f.fx1 = static_cast<chai::Fx1Type>(std::clamp(x.i(n.fx1_type), 0, chai::kFx1Types - 1));
    f.fx1Amount = x.f(n.fx1_amount);
    f.fx1Control = x.f(n.fx1_control);
    f.fx1Amount2 = x.f(n.fx1_amount2);
    f.fx1Control2 = x.f(n.fx1_control2);
    f.fx2On = x.b(n.fx2_on);
    f.fx2Mix = x.f(n.fx2_mix);
    f.fx2Decay = x.f(n.fx2_decay);
    f.fx2Tone = x.f(n.fx2_tone);
    f.fx2Shimmer = x.f(n.fx2_shimmer);
    f.parallel = x.b(n.fx_routing);

    auto& a = p.arp;
    a.mode = static_cast<chai::ArpMode>(x.i(n.arp_mode));
    a.pattern = static_cast<chai::ArpPattern>(x.i(n.arp_pattern));
    a.octaves = x.i(n.arp_octaves);
    a.division = x.i(n.arp_division);
    a.gate = x.f(n.arp_gate);
    a.swing = x.f(n.arp_swing);
    a.hold = x.b(n.arp_hold);
    a.tempo = x.f(n.arp_tempo);
    a.length = x.i(n.seq_length);
    // the steps sit in one block, four values each: on, transpose, tie, velocity
    for (int k = 0; k < chai::ArpParams::kSteps; ++k) {
        const int base = n.seq1_on + 4 * k;
        auto& st = a.steps[static_cast<std::size_t>(k)];
        st.on = x.b(base);
        st.transpose = x.i(base + 1);
        st.tie = x.b(base + 2);
        st.velocity = x.f(base + 3);
    }
    p.volume = x.f(n.volume);
    p.mpe.on = x.b(n.mpe_on);
    p.mpe.bendRange = x.i(n.mpe_bend);
    p.mpe.pressure = x.f(n.mpe_pressure);
    p.mpe.slide = x.f(n.mpe_slide);
    return p;
}

ProgramReader::ProgramReader(juce::AudioProcessorValueTreeState& s) {
    (void)idx();  // built here, not on the audio thread
    for (const auto& spec : paramSpecs()) v_.push_back(s.getRawParameterValue(spec.id));
    values_.resize(v_.size());
}

chai::Program ProgramReader::read() const noexcept {
    for (std::size_t i = 0; i < v_.size(); ++i) values_[i] = v_[i] ? v_[i]->load(std::memory_order_relaxed) : 0.0f;
    return programFromValues(values_);
}

std::vector<float> ProgramReader::values() const {
    std::vector<float> out(v_.size());
    for (std::size_t i = 0; i < v_.size(); ++i) out[i] = v_[i] ? v_[i]->load() : 0.0f;
    return out;
}

}  // namespace chaiplug
