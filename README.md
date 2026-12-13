# Chai Latte

A string machine plugin (VST3, AU, CLAP, Standalone): tea instead of coffee.
It works the way modern string machines do — a divide-down string section
with a second synth part, two effects and an arpeggiator — without copying
any of them. Three parts play at once, layered or split:

- **Texture**, the string machine. A divide-down oscillator bank (twelve top-
  octave masters, every key a division of them, as in the instruments of the
  seventies) at 16', 8' and 4', through six registrations — Violin, Viola,
  Cello, Brass, Organ, Choir — that *Variation* morphs between, a string
  phaser and a three-voice ensemble (Strings, Str+Ch, Wide). Instead of the
  strings, Texture can play one of 17 wavetables (with filter, wave envelope
  and LFOs) or one of 6 four-operator FM sounds.
- **Lines**, a small analog-style polyphonic synth (saw or pulse, Shape
  macro, detune, PWM, tremolo, poly / mono / legato with glide).
- **Section**, sampled orchestral strings: VSCO 2 CE (violins, violas, celli,
  contrabass, full section, solo violin, tremolo, pizzicato) and the GM
  strings of MuseScore General (strings, slow strings, synth strings, tremolo,
  pizzicato, choir, harp), and a mixed choir on five vowels, aah, ooh, oh, ee and eh (soprano,
  alto, tenor and bass sections sung by the real singers of VocalSet, via
  epic-choir). The mod wheel can swell the section (Expression).

Each part has its own MIDI channel, key range, transpose, velocity
sensitivity, bend range and send (FX 1, FX 2 or direct). FX 1 has 14 types
(three choruses, flangers and phasers each, tremolo, drive, three delays);
FX 2 is a reverb with an octave-up shimmer, in series or parallel. An
arpeggiator (six patterns, 1–4 octaves) or a 32-step sequencer (per step:
on, transpose, tie, velocity) plays any of the parts, synced to the host.

54 factory presets; user presets are saved as JSON in
`~/Music/Chai Latte/Presets`. Every control can be MIDI-learned (right click).
MPE controllers are supported (see below).

## MPE

On the FX page, set **MPE Mode** to On. Chai Latte then listens to an MPE
lower zone: channel 1 is the master channel (mod wheel, sustain, a bend for
all notes), channels 2–16 carry one note each with its own

- **pitch bend**, over the **Bend Range** (48 semitones by default, the MPE
  standard; set it to what your controller sends, e.g. 24 for some grid
  controllers),
- **pressure**, which sets the note's level (**Pressure > Level**: 0 leaves
  the level alone, 1 makes a note silent without pressure) and stands in for
  aftertouch where a Texture modulation (Animate, Vibrato, Cutoff LFO) is set
  to *Aftertouch*,
- **slide** (CC 74), which darkens the note below the middle and brightens
  it above (**Slide > Tone**; 0 turns it off).

Every part plays in all three: in the Texture's string mode a bent note gets
a divider of its own, so it bends alone while the others stay in tune. With
MPE on, the parts take notes from every channel; their own MIDI channel
setting does not apply. The same note on two channels (two rows of a grid
controller) sounds twice. A note without pressure plays at full level until
its first pressure message. The MPE settings belong to your setup, not to a
sound: presets do not store or change them, and Init leaves them alone; the
host session keeps them. The arpeggiator's notes have no per-note
expression.

## Programming the arpeggiator and sequencer

The arpeggiator / sequencer lives on the **ARP / SEQ** page: its controls at
the top, the grid of 32 steps below.

**1. Choose the parts.** It plays only the parts whose **Arp/Seq** switch is
**On** (in the "… Part" row of the Texture, Lines and Section pages). The
other parts keep playing normally — a pad can hold while Lines runs a sequence.

**2. Choose the mode.** **Off**; **Arp** plays the held keys one after
another; **Seq** runs the step sequencer.

**3. The controls.**

| Control | What it does |
|---|---|
| **Pattern** (Arp) | order: Up, Down, Up/Down, Random, Order (as played), Chord (all keys together) |
| **Octaves** (Arp) | over 1–4 octaves |
| **Rate** | note value per step: 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32 |
| **Gate** | note length as a share of the step (short = staccato) |
| **Swing** | delays every second step |
| **Hold** | keeps the keys after they are released; a new chord (after all keys were up) replaces them |
| **Tempo** | used only without a host tempo (Standalone); in a host the steps follow its tempo and, while it plays, sit on its grid |
| **Steps** (Seq) | length of the sequence, 1–32 steps |

**4. Edit the steps (Mode: Seq).**

- **Click** a column: step on or off (a hollow frame is a rest).
- **Drag up / down**: the step's velocity (the column's height).
- **Shift-drag**: its transpose in semitones, ±24 (shown under the column).
- **Alt-click**: tie — the note holds into the next step instead of
  starting again.

Steps beyond the length are dimmed and not played; the step that plays lights
up. Every step that is on plays the held keys moved by its transpose: one key
gives a melody, a held chord a rhythmic chord pattern.

**Presets to start from:** "Seq Pulse Strings" (16 steps with octave and fifth
jumps and accents), "Seq Lines Bass" (a bass line with a tie), "Arp Strings"
and "Arp Glass". Save your own with **Save**.

## Building

```bash
git clone --recursive <this repository>
cd stringmachine
cmake -B Builds -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build Builds
ctest --test-dir Builds --output-on-failure
```

Requires CMake 3.25+, Ninja and a C++20 compiler. `-DCHAI_LTO=ON` for a
link-time optimised release. Plugins land in `Builds/ChaiLatte_artefacts/Release/`.

**Preset renders** for listening and level checks:
`CHAI_RENDER_DIR=/tmp/wc Builds/Tests "[.render]"` writes one WAV per factory
preset (a chord held for 4 s).

## Layout

| Folder | Contents |
|---|---|
| `engine/` | the engine (`namespace chai`), header-only C++20, no JUCE |
| `plugin/` | JUCE processor and editor (`namespace chaiplug`) |
| `tests/` | Catch2 tests |
| `tools/extract/` | sample extraction: `sf2_multisound.py` (SoundFont), `vsco_multisound.py` (VSCO WAVs), `choir_multisound.py` (epic-choir zips), with their jobs |
| `tools/presets/` | the factory preset generator |
| `assets/samples/` | the factory multisounds with manifest and licence |
| `assets/presets/` | factory presets (generated by `tools/presets/make_presets.py`) |
| `assets/fonts/` | the panel's fonts (Roboto Condensed, Roboto Mono) with their licences |
| `assets/icon/` | the icon (SVG source; PNG rendered by `CHAI_ICON_SVG=assets/icon/chai_latte_icon.svg CHAI_ICON_PNG=assets/icon/chai_latte_icon.png Builds/Tests "[.icon]"`) |
| `docs/` | [PROVENANCE.md](docs/PROVENANCE.md) |

## License

AGPL-3.0-or-later, see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md).
Chai Latte is an independent project, not affiliated with or endorsed by
Waldorf Music.
