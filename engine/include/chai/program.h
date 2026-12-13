// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// A program: everything that makes a sound. Three parts play at once --
// Texture (string machine, wavetable or FM), Lines (a small polyphonic
// analog-style synth) and Section (sampled orchestral strings) -- each with
// its own key range, MIDI channel, transpose and effect routing, so they can
// be layered or split. Then the effects and the arpeggiator / sequencer.
//
// Knob values are 0..1 unless noted; the curves that turn them into seconds
// or Hertz are in dsp.h.
#pragma once

#include <array>
#include <cstdint>

namespace chai {

enum class ModBy : std::uint8_t { Fixed, ModWheel, Aftertouch };
enum class Send : std::uint8_t { Fx1, Fx2, Direct };

// What every part shares: where it listens, how it plays, where it goes.
struct PartCommon {
    float volume = 0.8f;
    float pan = 0.0f;           // -1..1
    int channel = 0;            // 0 = omni, 1..16
    int minNote = 0, maxNote = 127;
    int transpose = 0;          // semitones
    float veloSens = 0.5f;      // 0 = velocity ignored
    int bendRange = 2;          // semitones
    bool arp = false;           // played by the arpeggiator / sequencer
    Send send = Send::Fx1;
};

struct TextureParams {
    // 0 = Strings, 1..17 = wavetables, 18..23 = FM
    int type = 0;
    float variation = 0.0f;     // registration / wave position / FM amount
    float animate = 0.0f;       // Animate LFO depth
    float aniSpeed = 0.3f;
    ModBy aniBy = ModBy::Fixed;
    int aniWave = 0;            // LfoWave
    float depth = 0.0f;         // strings: phaser; wavetable: wave env; FM: mod env
    float vibDepth = 0.0f;
    float vibSpeed = 0.55f;
    ModBy vibBy = ModBy::ModWheel;
    float cutoff = 0.7f;        // wavetable filter (0.7 = open, above: saturation)
    float resonance = 0.0f;
    float filterEnv = 0.0f;     // -1..1
    float cutDepth = 0.0f;
    float cutSpeed = 0.4f;
    ModBy cutBy = ModBy::Fixed;
    int cutWave = 0;
    float feedback = 0.0f;      // FM operator 4
    int pitch = 0;              // semitones (strings: in octaves of 12)
    // amplifier envelope and the second (wave / filter / mod) envelope
    float attack = 0.25f, decay = 0.5f, sustain = 1.0f, release = 0.45f;
    float modAttack = 0.3f, modDecay = 0.5f, modSustain = 0.5f, modRelease = 0.45f;
    // the ensemble after the engine
    int ensembleType = 0;       // 0 Strings, 1 Str+Ch, 2 Wide
    float ensemble = 0.6f;
    PartCommon common;
};

enum class LinesMode : std::uint8_t { Poly, Mono, Legato };
enum class Glide : std::uint8_t { Off, On, Legato };

struct LinesParams {
    float shape = 0.3f;
    bool saw = true;            // Select: saw (true) or pulse
    float detune = 0.1f;
    float tremolo = 0.0f;
    float vibrato = 0.3f;       // faded in by the mod wheel
    float pwm = 0.3f;
    float attack = 0.05f, decay = 0.5f;
    bool sustain = true;        // Trigger (false) or Sustain envelope
    int octave = 0;             // -2..2
    LinesMode mode = LinesMode::Poly;
    Glide glide = Glide::Off;
    float glideTime = 0.3f;
    PartCommon common{0.0f};    // silent in the init program
};

struct SectionParams {
    int instrument = 0;         // index into the sample library
    int octave = 0;             // -2..2
    float attack = 0.2f, release = 0.4f;
    float tone = 1.0f;          // low-pass, 1 = open
    float ensemble = 0.0f;      // how much goes through the Texture's ensemble
    float vibrato = 0.0f;       // extra vibrato by the mod wheel
    float expression = 0.0f;    // velocity / mod wheel swell: 0 off .. 1 full (crescendo)
    PartCommon common{0.0f};
};

// FX 1: 14 types; FX 2: reverb with shimmer.
enum class Fx1Type : std::uint8_t {
    Chorus1, Chorus2, Chorus3, Flanger1, Flanger2, Flanger3, Phaser1, Phaser2, Phaser3,
    Tremolo, Drive, Delay1, Delay2, Delay3
};
constexpr int kFx1Types = 14;

struct FxParams {
    Fx1Type fx1 = Fx1Type::Chorus1;
    bool fx1On = false;
    float fx1Amount = 0.5f, fx1Control = 0.4f;   // the two knobs
    float fx1Amount2 = 0.5f, fx1Control2 = 0.3f; // their Shift functions
    bool fx2On = true;
    float fx2Mix = 0.25f, fx2Decay = 0.55f, fx2Tone = 0.6f, fx2Shimmer = 0.0f;
    bool parallel = false;      // serial: FX1 into FX2
};

enum class ArpMode : std::uint8_t { Off, Arp, Seq };
enum class ArpPattern : std::uint8_t { Up, Down, UpDown, Random, Order, Chord };

struct ArpParams {
    static constexpr int kSteps = 32;
    ArpMode mode = ArpMode::Off;
    ArpPattern pattern = ArpPattern::Up;
    int octaves = 1;            // 1..4
    int division = 3;           // index into arpDivisions()
    float gate = 0.6f;
    bool hold = false;
    float swing = 0.0f;
    float tempo = 120.0f;       // used without a host tempo
    int length = 16;            // sequencer steps 1..32
    struct Step {
        bool on = true;
        int transpose = 0;      // -24..24
        bool tie = false;
        float velocity = 1.0f;
    };
    std::array<Step, kSteps> steps{};
};

// MPE (MIDI Polyphonic Expression), lower zone: channel 1 is the master
// channel for the controls of all notes, channels 2..16 carry one note each
// with its own pitch bend, pressure and slide (CC 74). With MPE on, the
// parts take notes from every member channel whatever their own channel.
struct MpeParams {
    bool on = false;
    int bendRange = 48;      // semitones of a member channel's full bend
    float pressure = 0.5f;   // Pressure -> Level: 0 none, 1 silent without pressure
    float slide = 0.5f;      // Slide -> Tone: how far CC 74 darkens / brightens a note
};

// The expression of one member channel, as the engine hands it to the parts.
struct NoteExpression {
    float bend = 0.0f;       // -1..1 of the MPE bend range
    float pressure = -1.0f;  // 0..1, negative: none received (full level)
    float slide = 0.5f;      // 0..1, 0.5 neutral
};

struct Program {
    TextureParams texture;
    LinesParams lines;
    SectionParams section;
    FxParams fx;
    ArpParams arp;
    MpeParams mpe;
    float volume = 0.8f;
};

// What a voice takes from its note's expression: added pitch, the pressure
// that stands in for aftertouch, a level factor and a brightness -1..1.
struct VoiceExpression {
    float bend = 0.0f, pressure = 0.0f, level = 1.0f, bright = 0.0f;
};

using ExpressionTable = std::array<NoteExpression, 17>;  // by MIDI channel 1..16

// Where the parts look up a voice's expression: the engine's table and MPE
// settings. A voice's tag is the member channel its note came on (0: none).
struct ExpressionSource {
    const ExpressionTable* table = nullptr;
    const MpeParams* mpe = nullptr;
    VoiceExpression of(int tag) const noexcept;
};

inline VoiceExpression voiceExpression(const MpeParams& m, const NoteExpression& e) noexcept {
    VoiceExpression v;
    v.bend = e.bend * static_cast<float>(m.bendRange);
    const bool got = e.pressure >= 0.0f;
    v.pressure = got ? e.pressure : 0.0f;
    v.level = got ? 1.0f - m.pressure + m.pressure * e.pressure : 1.0f;
    v.bright = (e.slide - 0.5f) * 2.0f * m.slide;
    return v;
}

// A voice follows its note's expression over ~5 ms, so that pressure and
// slide move level and tone without zipper noise; a new note starts on it.
// m: samples since the last call.
inline void followExpression(VoiceExpression& v, const VoiceExpression& target, bool start, int m, double rate) noexcept {
    if (start) {
        v = target;
        return;
    }
    const auto k = static_cast<float>(1.0 - std::exp(-m / (0.005 * rate)));
    v.bend += k * (target.bend - v.bend);
    v.pressure += k * (target.pressure - v.pressure);
    v.level += k * (target.level - v.level);
    v.bright += k * (target.bright - v.bright);
}

inline VoiceExpression ExpressionSource::of(int tag) const noexcept {
    if (!table || !mpe || !mpe->on || tag <= 0 || tag > 16) return {};
    return voiceExpression(*mpe, (*table)[static_cast<std::size_t>(tag)]);
}

}  // namespace chai
