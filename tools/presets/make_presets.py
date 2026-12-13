#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""Writes the factory presets (assets/presets/*.json).

A preset names only the values it changes; the plugin fills in the defaults
(the init program, see engine/include/chai/program.h). Choices are written as
their labels. Knob values are 0..1 unless noted:

  envelope times: 0.001 * 20000**k seconds (0.5 = 0.14 s, 0.7 = 1 s, 0.8 = 2.8 s)
  Strings Variation: 0 Violin, 0.2 Viola, 0.4 Cello, 0.6 Brass, 0.8 Organ, 1 Choir

Run from the repository root:  python3 tools/presets/make_presets.py
"""
import json
import pathlib
import re

OUT = pathlib.Path(__file__).resolve().parents[2] / "assets" / "presets"

# Common shapes
PAD = {"tx_attack": 0.55, "tx_release": 0.66}
SLOW = {"tx_attack": 0.68, "tx_release": 0.72}
REVERB = {"fx2_on": "On", "fx2_mix": 0.3, "fx2_decay": 0.6}


def lines(volume=0.6, **kw):
    v = {"ln_volume": volume}
    v.update({"ln_" + k: x for k, x in kw.items()})
    return v


def section(instrument, volume=0.7, **kw):
    v = {"sc_instrument": instrument, "sc_volume": volume}
    v.update({"sc_" + k: x for k, x in kw.items()})
    return v


def P(name, category, *parts, **values):
    v = {}
    for p in parts:
        v.update(p)
    v.update(values)
    return name, category, v


PRESETS = [
    # ---- the string machine
    P("Chai Strings", "Strings", PAD, REVERB, tx_variation=0.0, tx_ensemble=0.65),
    P("Viola Ensemble", "Strings", PAD, REVERB, tx_variation=0.2, tx_ensemble=0.7, tx_vib_depth=0.15),
    P("Cello Section", "Strings", PAD, REVERB, tx_variation=0.4, tx_ensemble=0.55, tx_pitch=-12),
    P("Phased Strings", "Strings", PAD, REVERB, tx_variation=0.1, tx_depth=0.7, tx_ensemble=0.6),
    P("Wide Seventies", "Strings", SLOW, REVERB, tx_variation=0.25, tx_ens_type="Wide", tx_ensemble=0.85, tx_depth=0.35),
    P("Brass Machine", "Strings", REVERB, tx_variation=0.6, tx_attack=0.35, tx_release=0.5, tx_ensemble=0.4),
    P("Organ Strings", "Strings", REVERB, tx_variation=0.72, tx_attack=0.2, tx_release=0.45, tx_ens_type="Str+Ch"),
    P("Ghost Choir", "Strings", SLOW, REVERB, tx_variation=1.0, tx_ensemble=0.7, fx2_mix=0.4),
    P("Morphing Bows", "Strings", PAD, REVERB, tx_variation=0.2, tx_animate=0.35, tx_ani_speed=0.18, tx_ani_wave="Triangle"),
    P("Swell by Wheel", "Strings", PAD, REVERB, tx_variation=0.05, tx_animate=0.5, tx_ani_by="Mod Wheel", tx_vib_depth=0.25),
    P("Shimmer Strings", "Strings", SLOW, tx_variation=0.1, tx_volume=0.7, fx2_on="On", fx2_mix=0.4, fx2_decay=0.78, fx2_shimmer=0.55),
    P("Chorus Strings", "Strings", PAD, REVERB, tx_variation=0.15, fx1_on="On", fx1_type="Chorus 2", fx1_amount=0.6),
    P("Flanged Strings", "Strings", PAD, REVERB, tx_variation=0.3, fx1_on="On", fx1_type="Flanger 2", fx1_amount=0.55, fx1_control=0.25),

    # ---- wavetables
    P("Poly Glass", "Wavetable", PAD, REVERB, tx_type="Glass", tx_variation=0.3, tx_depth=0.4, tx_cutoff=0.55, tx_filter_env=0.3),
    P("Air Pad", "Wavetable", SLOW, REVERB, tx_type="Air Strings", tx_variation=0.2, tx_animate=0.3, tx_ani_speed=0.15, tx_cutoff=0.6),
    P("Formant Drift", "Wavetable", PAD, REVERB, tx_type="Formant", tx_variation=0.1, tx_animate=0.45, tx_ani_speed=0.2, tx_cutoff=0.62),
    P("Sync Lead", "Wavetable", REVERB, tx_type="Sync Sweep", tx_variation=0.1, tx_depth=0.7, tx_attack=0.1, tx_release=0.4,
      tx_mod_decay=0.55, tx_mod_sustain=0.2, tx_cutoff=0.65, tx_ensemble=0.2),
    P("Resonant Sweep", "Wavetable", PAD, REVERB, tx_type="Resonant", tx_cutoff=0.35, tx_resonance=0.55, tx_cut_depth=0.4, tx_cut_speed=0.25),
    P("Hollow Reeds", "Wavetable", REVERB, tx_type="Reed", tx_variation=0.4, tx_attack=0.3, tx_release=0.5, tx_cutoff=0.6),
    P("Spectral Bells", "Wavetable", REVERB, tx_type="Bell Air", tx_variation=0.5, tx_attack=0.05, tx_decay=0.72, tx_sustain=0.2,
      tx_release=0.68, tx_cutoff=0.7),
    P("Digital Fold", "Wavetable", REVERB, tx_type="Fold", tx_variation=0.2, tx_depth=0.6, tx_cutoff=0.8, tx_attack=0.15),
    P("Vibes Pad", "Wavetable", SLOW, REVERB, tx_type="Vibes", tx_variation=0.4, tx_animate=0.25, tx_cutoff=0.58),

    # ---- FM
    P("Chai E.Piano", "FM", REVERB, tx_type="FM E.Piano", tx_variation=0.35, tx_depth=0.6, tx_attack=0.05, tx_decay=0.75,
      tx_sustain=0.3, tx_release=0.5, tx_mod_decay=0.6, tx_mod_sustain=0.1, tx_ensemble=0.3, fx1_on="On", fx1_type="Tremolo"),
    P("Glass Bell", "FM", REVERB, tx_type="FM Bell", tx_variation=0.45, tx_depth=0.5, tx_attack=0.02, tx_decay=0.78,
      tx_sustain=0.0, tx_release=0.7, tx_mod_decay=0.62, tx_mod_sustain=0.0, tx_ensemble=0.2),
    P("FM Horns", "FM", REVERB, tx_type="FM Brass", tx_variation=0.5, tx_depth=0.7, tx_attack=0.3, tx_mod_attack=0.4,
      tx_mod_sustain=0.6, tx_ensemble=0.35),
    P("Drawbar FM", "FM", REVERB, tx_type="FM Organ", tx_variation=0.3, tx_attack=0.05, tx_release=0.3, tx_ens_type="Str+Ch"),
    P("FM Pad", "FM", SLOW, REVERB, tx_type="FM Pad", tx_variation=0.35, tx_depth=0.4, tx_animate=0.2, tx_feedback=0.2),

    # ---- sampled section
    P("Orchestra Strings", "Section", REVERB, section("Full Section", attack=0.35, release=0.45, expression=0.4),
      tx_volume=0.0),
    P("Silk Violins", "Section", REVERB, section("Violins", attack=0.3, release=0.5, vibrato=0.2), tx_volume=0.0),
    P("Low Celli", "Section", REVERB, section("Celli", attack=0.3, release=0.45, tone=0.8), tx_volume=0.0),
    P("Tremolo Tension", "Section", REVERB, section("Tremolo Section", volume=0.6, attack=0.25, release=0.4), tx_volume=0.0),
    P("Pizzicato", "Section", REVERB, section("Pizzicato", attack=0.0, release=0.35), tx_volume=0.0),
    P("Solo Violin", "Section", REVERB, section("Solo Violin", attack=0.3, release=0.45, vibrato=0.25, expression=0.5),
      tx_volume=0.0),
    P("GM Slow Strings", "Section", REVERB, section("GM Slow Strings", release=0.5), tx_volume=0.0),
    P("Harp", "Section", REVERB, section("GM Harp", attack=0.0, release=0.55), tx_volume=0.0),

    # ---- layers
    P("Machine + Orchestra", "Layer", PAD, REVERB, section("Full Section", volume=0.55, attack=0.4, release=0.5, ensemble=0.3),
      tx_variation=0.1, tx_volume=0.6),
    P("Strings + Brass Lines", "Layer", PAD, REVERB, lines(0.45, shape=0.55, detune=0.2, attack=0.35, decay=0.6),
      tx_variation=0.15),
    P("Choir + Celli", "Layer", SLOW, REVERB, section("Celli", volume=0.6, attack=0.45, release=0.5),
      tx_variation=1.0, tx_volume=0.7),
    P("Masala Dream", "Layer", SLOW, section("GM Choir Aah", volume=0.45, ensemble=0.6), tx_variation=0.2,
      fx2_on="On", fx2_mix=0.4, fx2_decay=0.75, fx2_shimmer=0.35),

    # ---- splits
    P("Celli | Strings", "Split", PAD, REVERB, section("Celli", volume=0.75, max_note=54, attack=0.3), tx_min_note=55,
      tx_variation=0.05),
    P("Pizz Bass | Pad", "Split", REVERB, section("Pizzicato", volume=0.8, max_note=52, attack=0.0),
      tx_min_note=53, tx_variation=0.25, tx_attack=0.55, tx_release=0.66),
    P("Lines Bass | Strings", "Split", PAD, REVERB, lines(0.75, shape=0.15, select="Saw", octave=-1, mode="Mono",
      glide="Legato", max_note=52, decay=0.55, send="Direct"), tx_min_note=53, tx_variation=0.1),

    # ---- lines
    P("Lines Poly", "Lines", REVERB, lines(0.8, shape=0.3, detune=0.15, attack=0.1, decay=0.55), tx_volume=0.0),
    P("Lines Brass", "Lines", REVERB, lines(0.8, shape=0.6, detune=0.25, attack=0.32, decay=0.6, vibrato=0.4),
      tx_volume=0.0),
    P("Lines Pluck", "Lines", REVERB, lines(0.8, shape=0.8, select="Pulse", pwm=0.5, attack=0.0, decay=0.45, env="Trigger"),
      tx_volume=0.0),
    P("Lines Lead", "Lines", REVERB, lines(1.0, shape=0.45, mode="Legato", glide="Legato", glide_time=0.25, vibrato=0.5,
      attack=0.05, decay=0.55), tx_volume=0.0, fx1_on="On", fx1_type="Delay 2", fx1_amount=0.3),

    # ---- arpeggios and sequences
    P("Arp Strings", "Arp/Seq", REVERB, tx_variation=0.1, tx_attack=0.1, tx_release=0.45, tx_arp="On",
      arp_mode="Arp", arp_pattern="Up/Down", arp_octaves=2, arp_division="1/16", arp_gate=0.5),
    P("Arp Glass", "Arp/Seq", REVERB, tx_type="Glass", tx_variation=0.35, tx_attack=0.05, tx_decay=0.55, tx_sustain=0.7, tx_volume=1.0,
      tx_release=0.5, tx_arp="On", arp_mode="Arp", arp_pattern="Up", arp_octaves=3, arp_division="1/8T",
      fx1_on="On", fx1_type="Delay 1", fx1_amount=0.35),
    P("Seq Pulse Strings", "Arp/Seq", REVERB, tx_variation=0.05, tx_attack=0.05, tx_release=0.35, tx_arp="On",
      arp_mode="Seq", arp_division="1/16", arp_gate=0.45, seq_length=16,
      **{f"seq{k}_on": ("On" if k % 4 != 3 else "Off") for k in range(1, 17)},
      **{f"seq{k}_tr": t for k, t in zip(range(1, 17), [0, 0, 12, 0, 7, 0, 12, 0, 0, 0, 12, 0, 5, 0, 12, 7])},
      **{f"seq{k}_vel": v for k, v in zip(range(1, 17), [1.0, 0.6, 0.8, 0.6] * 4)}),
    P("Seq Lines Bass", "Arp/Seq", lines(1.0, shape=0.2, octave=-1, mode="Mono", decay=0.45, env="Trigger", arp="On",
      send="Direct"), tx_volume=0.0, arp_mode="Seq", arp_division="1/16", seq_length=8,
      **{f"seq{k}_tr": t for k, t in zip(range(1, 9), [0, 0, 12, 0, 3, 0, 10, 12])},
      **{f"seq{k}_tie": "On" for k in (4,)}),

    # ---- the sampled choir (epic-choir / VocalSet); new presets go last, so
    # that the existing ones keep their program numbers
    P("Choir Aah", "Section", REVERB, section("Choir Aah", attack=0.45, release=0.55, vibrato=0.1), tx_volume=0.0, fx2_mix=0.35),
    P("Choir Ooh", "Section", REVERB, section("Choir Ooh", attack=0.5, release=0.6, tone=0.7), tx_volume=0.0, fx2_mix=0.35),
    P("Strings + Choir", "Layer", PAD, REVERB, section("Choir Aah", volume=0.55, attack=0.5, release=0.55, ensemble=0.25),
      tx_variation=0.1, tx_volume=0.6),
    P("Ooh Machine", "Layer", SLOW, REVERB, section("Choir Ooh", volume=0.75, attack=0.55, release=0.6, ensemble=0.4),
      tx_variation=1.0, tx_volume=0.75, tx_ensemble=0.7, fx2_mix=0.4),
    P("Choir Oh", "Section", REVERB, section("Choir Oh", attack=0.5, release=0.6, tone=0.75, vibrato=0.1), tx_volume=0.0,
      fx2_mix=0.35),
    P("Bright Ee Choir", "Section", REVERB, section("Choir Ee", attack=0.45, release=0.55, tone=0.9), tx_volume=0.0,
      fx2_mix=0.4, fx2_decay=0.7),
    P("Eh Choir Swell", "Section", REVERB, section("Choir Eh", volume=0.8, attack=0.5, release=0.6, expression=0.55), tx_volume=0.0,
      fx2_mix=0.35),
    P("Glass Ee", "Layer", PAD, REVERB, section("Choir Ee", volume=0.8, attack=0.5, release=0.6, ensemble=0.3),
      tx_type="Glass", tx_variation=0.3, tx_volume=0.8, tx_cutoff=0.55),
    P("Oh Strings", "Layer", SLOW, REVERB, section("Choir Oh", volume=0.6, attack=0.55, release=0.6, ensemble=0.3),
      tx_variation=0.25, tx_volume=0.6, tx_ens_type="Wide", tx_ensemble=0.75),
    # dry and nearly mono (side signal about -21 dB): a little ensemble, no effects
    P("Dry Strings", "Strings", PAD, tx_variation=0.06, tx_ensemble=0.2, fx2_on="Off", tx_volume=0.6),
]


def slug(name):
    return re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.glob("*.json"):
        old.unlink()
    names = set()
    for i, (name, category, values) in enumerate(PRESETS):
        assert name not in names, name
        names.add(name)
        doc = {"format": 1, "type": "program", "name": name, "category": category, "values": values}
        (OUT / f"p{i:03d}_{slug(name)}.json").write_text(json.dumps(doc, indent=1, sort_keys=True, ensure_ascii=False) + "\n")
    print(f"{len(PRESETS)} presets in {OUT}")


if __name__ == "__main__":
    main()
