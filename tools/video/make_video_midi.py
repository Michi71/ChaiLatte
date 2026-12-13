#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""make_video_midi.py -- the score of the feature video, from one timeline.

Writes three files next to OUT.mid:
  OUT.mid              the notes
  OUT.automation.txt   presets, editor pages and control moves
                       ("seconds id value": "preset" takes a preset's name,
                       "page" a number, "gain" the level in dB of what
                       follows; every other id is a parameter)
  OUT.cues.json        captions, the controls to mark, where the scenes
                       change (the pictures cross-fade there), the end card

  make_video_midi.py video/score.mid
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

FPS = 30
TEXTURE, LINES, SECTION, FX, ARP = 0, 1, 2, 3, 4  # editor pages
TICKS = 960                                       # per second: 480 a quarter note at 120 bpm


class Score:
    def __init__(self) -> None:
        self.events: list[tuple[float, int, bytes]] = []  # seconds, order, message
        self.automation: list[tuple[float, str, str]] = []
        self.captions: list[dict] = []
        self.highlights: list[dict] = []

    # ---- MIDI
    def note(self, t: float, dur: float, pitch: int, vel: int = 90) -> None:
        self.events.append((t, 2, bytes([0x90, pitch, vel])))
        self.events.append((t + dur, 0, bytes([0x80, pitch, 0])))

    def chord(self, t: float, dur: float, pitches: list[int], vel: int = 84, strum: float = 0.0) -> None:
        for k, p in enumerate(pitches):
            self.note(t + k * strum, dur - k * strum, p, vel)

    # ---- the editor and the parameters
    def set(self, t: float, pid: str, value) -> None:
        self.automation.append((t, pid, value if isinstance(value, str) else f"{value:.4f}"))

    def preset(self, t: float, name: str, page: int, gain: float = 0.0) -> None:
        self.set(t, "gain", gain)
        self.set(t, "preset", name)
        self.set(t, "page", page)

    def ramp(self, t0: float, t1: float, pid: str, v0: float, v1: float) -> None:
        steps = max(1, round((t1 - t0) * FPS))
        for k in range(steps + 1):
            self.set(t0 + (t1 - t0) * k / steps, pid, v0 + (v1 - v0) * k / steps)
        self.highlight(pid, t0 - 0.3, t1 + 0.6)

    def caption(self, t0: float, t1: float, title: str, text: str) -> None:
        self.captions.append({"start": t0 + 0.15, "end": t1 - 0.15, "title": title, "text": text})

    def highlight(self, pid: str, t0: float, t1: float) -> None:
        self.highlights.append({"id": pid, "start": t0, "end": t1})

    def write_smf(self, path: Path) -> None:
        track = bytearray()
        now = 0
        for t, _, msg in sorted(self.events, key=lambda e: (e[0], e[1])):
            tick = round(t * TICKS)
            delta, now = tick - now, tick
            var = [delta & 0x7F]
            while delta > 0x7F:
                delta >>= 7
                var.insert(0, (delta & 0x7F) | 0x80)
            track += bytes(var) + msg
        track += b"\x00\xFF\x2F\x00"
        tempo = b"\x00\xFF\x51\x03" + (500000).to_bytes(3, "big")  # 120 bpm
        body = tempo + bytes(track)
        path.write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 480) + b"MTrk" + struct.pack(">I", len(body)) + body)


# D minor: Dm, Bb, F, C and, for the second half of a scene, Gm, Bb, Dm, A
VERSE = [[38, 50, 57, 62, 65, 69], [34, 46, 53, 57, 62, 65], [41, 53, 57, 60, 65, 69], [36, 48, 55, 60, 64, 67]]
CHORUS = [[43, 55, 58, 62, 65, 70], [34, 46, 53, 58, 62, 65], [38, 50, 57, 62, 65, 69], [33, 45, 57, 61, 64, 69]]


def chords(s: Score, t: float, voicings, length: float = 2.4, vel: int = 84, hold: float = 0.7) -> None:
    """One chord after another; the last is held `hold` seconds longer, up to
    the next scene, so that it rings out under it (the sound of every scene
    plays on into the next)."""
    for k, notes in enumerate(voicings):
        s.chord(t + 0.25 + k * length, length - 0.1 + (hold if k + 1 == len(voicings) else 0.0), notes, vel)


def main(argv: list[str]) -> int:
    out = Path(argv[0] if argv else "score.mid")
    out.parent.mkdir(parents=True, exist_ok=True)
    s = Score()

    # 1. The string machine itself (the editor flies in); its registration opens.
    t = 0.3
    s.preset(t, "Chai Strings", TEXTURE, -3.0)
    s.set(t + 0.05, "tx_variation", 0.0)
    chords(s, t, VERSE, 2.5, hold=0.0)
    s.chord(t + 0.25 + 4 * 2.5, 0.95, [38, 50, 57, 62, 65, 69, 74], 80)
    s.ramp(t + 4.2, t + 8.4, "tx_variation", 0.0, 0.6)
    s.caption(3.3, 11.0, "A string machine of three parts",
              "Texture, Lines and Section: divide-down strings, a polysynth, sampled strings and choir")

    # 2. The ensemble, then the phaser.
    t = 11.5
    s.preset(t, "Phased Strings", TEXTURE, -3.5)
    s.set(t + 0.05, "tx_ensemble", 0.0)
    s.set(t + 0.05, "tx_depth", 0.0)
    chords(s, t, CHORUS)
    s.ramp(t + 1.2, t + 4.6, "tx_ensemble", 0.0, 0.85)
    s.ramp(t + 5.4, t + 8.8, "tx_depth", 0.0, 0.8)
    s.caption(t + 0.3, t + 10.0, "Ensemble and phaser",
              "The chorus that made the string machines – three kinds of it, and a phaser on top")

    # 3. A wavetable with its resonant filter.
    t = 22.0
    s.preset(t, "Resonant Sweep", TEXTURE, -6.0)
    s.set(t + 0.05, "tx_cutoff", 0.2)
    chords(s, t, VERSE)
    s.ramp(t + 1.2, t + 6.0, "tx_cutoff", 0.2, 0.85)
    s.ramp(t + 6.0, t + 8.8, "tx_cutoff", 0.85, 0.45)
    s.highlight("graph:Envelope", t + 1.0, t + 4.0)
    s.caption(t + 0.3, t + 10.0, "Wavetables and FM",
              "17 wavetables with a resonant filter, six FM types – the envelopes drawn as you set them")

    # 4. Lines: a legato lead with glide.
    t = 32.5
    s.preset(t, "Lines Lead", LINES, 5.0)
    line = [(0, 69, 1.0), (1, 72, 0.5), (1.5, 74, 1.5), (3, 72, 0.5), (3.5, 70, 0.5), (4, 69, 2.0), (6, 65, 1.0),
            (7, 67, 0.5), (7.5, 69, 2.0), (9.5, 62, 1.5)]
    for beat, pitch, beats in line:
        s.note(t + 0.3 + beat * 0.9, beats * 0.9 + (0.2 if beat == line[-1][0] else 0.05), pitch, 92)
    s.ramp(t + 4.0, t + 7.5, "ln_vibrato", 0.2, 0.8)
    s.highlight("ln_glide_time", t + 0.8, t + 3.6)
    s.caption(t + 0.3, t + 10.0, "Lines",
              "A polysynth for brass, leads and basses – poly, mono or legato, with glide")

    # 5. Section: the sampled choir; the keys it has no samples for are grey.
    t = 43.0
    s.preset(t, "Choir Aah", SECTION, 0.0)
    chords(s, t, [[50, 57, 62, 65], [53, 58, 62, 65], [53, 57, 60, 65], [52, 55, 60, 64]], 2.4, 88)
    s.highlight("graph:Keyboard", t + 0.8, t + 4.5)
    s.ramp(t + 5.0, t + 8.5, "sc_vibrato", 0.1, 0.6)
    s.caption(t + 0.3, t + 10.0, "Section",
              "Sampled strings and a four-part choir – the keys that play nothing are greyed out")

    # 6. The step sequencer, in tempo, from held chords.
    t = 53.5
    s.preset(t, "Seq Pulse Strings", ARP, -1.0)
    chords(s, t, CHORUS, 2.4, 86)
    s.highlight("graph:Steps", t + 0.8, t + 9.4)
    s.caption(t + 0.3, t + 10.0, "Arpeggiator and step sequencer",
              "Up to 32 steps with transpose, tie and velocity – in the host's tempo")

    # 7. A layer of all three parts; the reverb opens.
    t = 64.0
    s.preset(t, "Machine + Orchestra", FX, -2.5)
    s.set(t + 0.05, "fx2_mix", 0.15)
    chords(s, t, VERSE, 2.3, 92)
    s.chord(t + 0.25 + 4 * 2.3, 1.8, [38, 50, 57, 62, 65, 69, 74], 96)
    s.ramp(t + 2.0, t + 6.5, "fx2_mix", 0.15, 0.55)
    s.caption(t + 0.3, t + 11.0, "60 presets, two effects",
              "Layers and splits of the three parts, 14 effect types and a reverb with shimmer")

    end = t + 11.6
    s.write_smf(out)
    stem = out.with_suffix("")
    with open(f"{stem}.automation.txt", "w") as f:
        f.write("# seconds id value (written by tools/video/make_video_midi.py)\n")
        for sec, pid, value in sorted(s.automation, key=lambda a: a[0]):
            f.write(f"{sec:.4f} {pid} {value}\n")
    scenes = sorted(sec for sec, pid, _ in s.automation if pid == "preset")
    cues = {"fps": FPS, "length": end + 3.0, "end_card": end - 0.6,
            "captions": s.captions, "highlights": s.highlights, "scenes": scenes}
    Path(f"{stem}.cues.json").write_text(json.dumps(cues, indent=1) + "\n")
    print(f"wrote {out}, {stem}.automation.txt, {stem}.cues.json: {end + 3.0:.1f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
