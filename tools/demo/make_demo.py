#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""A song of about three and a half minutes, every sound of it the plugin.

Writes the score (a MIDI file) and the list of tracks into clips/work, has the
hidden test `Builds/Tests "[.song]"` play each track through its own instance
of the plugin with a factory preset, then sets levels and panorama, sums the
stems, limits the sum and encodes it: clips/ChaiLatte-Demo-Song.mp3. Run from
the repository's root after a build:

    python3 tools/demo/make_demo.py             # render the stems and mix
    python3 tools/demo/make_demo.py --mix-only  # mix the stems there are

Needs numpy, scipy and ffmpeg. `clips/` is ignored by git.

D minor, 88 bpm, 76 bars:
   1-24  intro and verse: Chai Strings, Choir Ooh, harp, pizzicato bass
  25-40  chorus: the sequenced strings and bass, the Lines lead, Choir Aah
  41-48  break: tremolo strings, glass bells
  49-64  climax: machine + orchestra, solo violin, brass lines, glass arpeggio
  65-76  outro: back to the strings and the choir, the last chord rings
"""
import os
import random
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / "clips" / "work"
OUT = ROOT / "clips" / "ChaiLatte-Demo-Song.mp3"
BPM, PPQ, BARS = 88.0, 480, 76
BAR = 4 * PPQ
RATE = 48000

# name: (pad voicing, three notes for the choir and the stabs, bass root)
CHORDS = {
    "Dm": ((50, 57, 62, 65, 69), (57, 62, 65), 38),
    "Bb": ((46, 53, 57, 62, 65), (58, 62, 65), 34),
    "F": ((53, 57, 60, 65, 69), (57, 60, 65), 41),
    "C": ((48, 55, 62, 64, 67), (55, 60, 64), 36),
    "Gm": ((43, 50, 58, 62, 65), (55, 58, 62), 43),
    "A": ((45, 52, 55, 61, 64), (57, 61, 64), 33),
}
VERSE, CHORUS, BREAK = ("Dm", "Bb", "F", "C"), ("Gm", "Bb", "Dm", "A"), ("Bb", "Gm", "Bb", "A")


def chord_name(bar):  # bars count from 1, a chord lasts two bars
    for first, last, prog in ((1, 24, VERSE), (25, 40, CHORUS), (41, 48, BREAK), (49, 56, CHORUS),
                              (57, 72, VERSE)):
        if first <= bar <= last:
            return prog[((bar - first) // 2) % 4]
    return "Dm"


def chord(bar):
    return CHORDS[chord_name(bar)]


class Score:
    def __init__(self):
        self.events = []  # (tick, order, bytes)

    def note(self, channel, key, start, length, velocity):
        self.events.append((int(start), 1, bytes([0x90 | (channel - 1), key, max(1, min(127, int(velocity)))])))
        self.events.append((int(start + length), 0, bytes([0x80 | (channel - 1), key, 0])))

    def write(self, path):
        def varlen(n):
            out = [n & 0x7F]
            while n > 0x7F:
                n >>= 7
                out.append((n & 0x7F) | 0x80)
            return bytes(reversed(out))

        tempo = int(60_000_000 / BPM)
        body = b"\x00\xff\x51\x03" + tempo.to_bytes(3, "big")
        last = 0
        for tick, _, data in sorted(self.events, key=lambda e: (e[0], e[1])):
            body += varlen(tick - last) + data
            last = tick
        body += b"\x00\xff\x2f\x00"
        path.write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, PPQ) + b"MTrk" + struct.pack(">I", len(body)) + body)


def at(bar, beat=0.0):  # the tick of a beat (from 0) in a bar (from 1)
    return (bar - 1) * BAR + beat * PPQ


# the sequenced bass: root, octave and fifth, for major and minor chords alike
BASS_STEPS = {f"seq{k}_tr": t for k, t in zip(range(1, 9), (0, 0, 12, 0, 7, 0, 12, 7))}

# (channel, stem, preset, level in dB against the pad, balance -1..1, parameters)
TRACKS = [
    (1, "pad", "Chai Strings", 0.0, 0.0, {}),
    (2, "choir", "Choir Ooh", -4.0, -0.15, {}),
    (3, "harp", "Harp", -7.0, 0.35, {}),
    (4, "pizz", "Pizzicato", -6.0, -0.1, {}),
    (5, "pulse", "Seq Pulse Strings", -6.0, -0.25, {}),
    (6, "bass", "Seq Lines Bass", -3.0, 0.0, BASS_STEPS),
    (7, "lead", "Lines Lead", -2.5, 0.1, {}),
    (8, "aah", "Choir Aah", -5.0, 0.15, {}),
    (9, "tremolo", "Tremolo Tension", -3.0, 0.0, {}),
    (10, "bells", "Glass Bell", -9.0, 0.3, {}),
    (11, "orchestra", "Machine + Orchestra", 1.5, 0.0, {}),
    (12, "violin", "Solo Violin", -1.0, -0.1, {}),
    (13, "brass", "Lines Brass", -6.5, 0.2, {}),
    (14, "glass", "Arp Glass", -13.0, -0.3, {}),
]


def spans(first, last):  # the first bar of every chord from bar `first` to bar `last`
    return range(first, last + 1, 2)


def compose():
    score = Score()
    rng = random.Random(71)

    # pad: intro to the break, then the outro; every chord held two bars and a little into the next
    for bar in list(spans(1, 40)) + list(spans(65, 72)):
        for key in chord(bar)[0]:
            score.note(1, key, at(bar), 2 * BAR + 120, 76)
    for key in chord(73)[0]:
        score.note(1, key, at(73), 4 * BAR, 72)
    # choir ooh: bars 5 to 24, the break and the outro
    for bar in list(spans(5, 24)) + list(spans(41, 48)) + list(spans(65, 72)):
        for key in chord(bar)[1]:
            score.note(2, key, at(bar), 2 * BAR + 60, 70)
    for key in (57, 62, 65):
        score.note(2, key, at(73), 4 * BAR, 64)
    # harp: eighths up and down the chord in the verse, quarters in the outro
    for bar in range(9, 25):
        tones = sorted(k + 12 for k in chord(bar)[0][1:])
        line = tones + tones[-2:0:-1]
        for step in range(8):
            score.note(3, line[step % len(line)], at(bar, step * 0.5), PPQ, 66 + 14 * (step % 4 == 0))
    for bar in range(65, 75):
        tones = sorted(k + 12 for k in chord(bar)[0][1:])
        for step in range(4):
            score.note(3, tones[step % len(tones)], at(bar, step), 2 * PPQ, 60 - 2 * (bar - 65))
    # pizzicato: the bass of the verse, root and octave
    for bar in range(13, 25):
        root = chord(bar)[2] + 12
        for beat, key in ((0, root), (1.5, root), (2, root + 12), (3, root + 7)):
            score.note(4, key, at(bar, beat), PPQ // 2, 84 if beat == 0 else 70)
    # the sequenced strings (16ths) and bass: the chorus and the climax hold the chords
    for bar in list(spans(25, 40)) + list(spans(49, 64)):
        for key in chord(bar)[0][1:]:
            score.note(5, key, at(bar), 2 * BAR - 30, 80)
        score.note(6, chord(bar)[2] + 12, at(bar), 2 * BAR - 30, 96)
    # lead: two phrases of eight bars in the chorus; (bar, beat, key, beats)
    phrase = [(0, 0, 70, 2), (0, 2, 69, 1), (0, 3, 67, 1), (1, 0, 65, 3), (1, 3, 67, 1),
              (2, 0, 69, 2), (2, 2, 70, 1), (2, 3, 72, 1), (3, 0, 74, 4),
              (4, 0, 72, 2), (4, 2, 70, 1), (4, 3, 69, 1), (5, 0, 65, 2), (5, 2, 69, 2),
              (6, 0, 67, 1.5), (6, 1.5, 64, 0.5), (6, 2, 61, 2), (7, 0, 64, 4)]
    answer = phrase[:9] + [(4, 0, 74, 2), (4, 2, 72, 1), (4, 3, 70, 1), (5, 0, 69, 4),
                           (6, 0, 67, 2), (6, 2, 64, 2), (7, 0, 69, 4)]

    def play(channel, first, notes, shift=0, velocity=88):
        for i, (bar, beat, key, beats) in enumerate(notes):
            last = i + 1 == len(notes)
            score.note(channel, key + shift, at(first + bar, beat), beats * PPQ + (-40 if last else 20),
                       velocity + rng.randint(-6, 6))

    play(7, 25, phrase)
    play(7, 33, answer)
    # choir aah: the chorus
    for bar in spans(25, 40):
        for key in chord(bar)[1]:
            score.note(8, key, at(bar), 2 * BAR + 60, 72)
    # break: tremolo strings, glass bells
    for bar in spans(41, 48):
        for key in chord(bar)[0][1:]:
            score.note(9, key, at(bar), 2 * BAR - 30, 84)
    bells = [(41, 0, 81), (41, 1.5, 77), (42, 0, 74), (43, 0, 79), (43, 1.5, 74), (44, 0, 70),
             (45, 0, 81), (45, 1.5, 77), (46, 0, 74), (46, 2, 77), (47, 0, 76), (47, 2, 73), (48, 0, 69)]
    for bar, beat, key in bells:
        score.note(10, key, at(bar, beat), 2 * PPQ, 80)
    for bar in range(65, 73, 2):  # and a few in the outro
        score.note(10, chord(bar)[1][-1] + 12, at(bar, 2), 2 * PPQ, 64)
    # climax: machine + orchestra, the violin with the chorus an octave up, then a line of its own
    for bar in spans(49, 64):
        for key in chord(bar)[0]:
            score.note(11, key, at(bar), 2 * BAR + 120, 82)
    play(12, 49, phrase, shift=12, velocity=96)
    counter = [(0, 0, 81, 6), (1, 2, 79, 1), (1, 3, 77, 1), (2, 0, 77, 4), (3, 0, 74, 2), (3, 2, 77, 2),
               (4, 0, 81, 6), (5, 2, 84, 2), (6, 0, 79, 6), (7, 2, 76, 2)]
    play(12, 57, counter, velocity=100)
    for bar in spans(57, 64):  # brass swells under the violin's own line
        for key in chord(bar)[1]:
            score.note(13, key, at(bar), 2 * BAR - 60, 84)
    for bar in spans(49, 64):  # the glass arpeggio on the chord
        for key in chord(bar)[1]:
            score.note(14, key, at(bar), 2 * BAR - 30, 70)
    return score


def render():
    WORK.mkdir(parents=True, exist_ok=True)
    compose().write(WORK / "score.mid")
    lines = [f"tempo {BPM}"]
    for channel, stem, preset, _, _, sets in TRACKS:
        lines.append(f"track {channel} {stem} preset {preset}")
        lines += [f"set {stem} {name} {value}" for name, value in sets.items()]
    (WORK / "tracks.txt").write_text("\n".join(lines) + "\n")
    env = dict(os.environ, CHAI_SONG_MIDI="clips/work/score.mid", CHAI_SONG_TRACKS="clips/work/tracks.txt",
               CHAI_SONG_DIR="clips/work")
    subprocess.run([str(ROOT / "Builds" / "Tests"), "[.song]"], cwd=ROOT, env=env, check=True)


def mix():
    total = None
    for _, stem, _, level, balance, _ in TRACKS:
        rate, audio = wavfile.read(WORK / f"{stem}.wav")
        assert rate == RATE
        audio = audio.astype(np.float64)
        # the level of the stem where it sounds: the mean square of its louder half-seconds
        frames = audio[: len(audio) // (RATE // 2) * (RATE // 2)].reshape(-1, RATE // 2, 2)
        power = (frames ** 2).mean(axis=(1, 2))
        power = np.sort(power[power > power.max() * 1e-3])
        loud = np.sqrt(power[len(power) // 2:].mean())
        gain = 0.1 / loud * 10 ** (level / 20)
        left, right = min(1.0, 1.0 - balance), min(1.0, 1.0 + balance)
        audio = audio * gain * np.array([left, right])
        print(f"{stem:10s} peak {np.abs(audio).max():.3f}  rms where it sounds {loud:.4f}  gain {20 * np.log10(gain):+.1f} dB")
        total = audio if total is None else total + audio
    seconds = BARS * 240.0 / BPM
    total = total[: int((seconds + 7.0) * RATE)]
    fade_in, fade_out = int(1.5 * RATE), int(7.0 * RATE)
    total[:fade_in] *= np.linspace(0.0, 1.0, fade_in)[:, None] ** 2
    total[-fade_out:] *= np.linspace(1.0, 0.0, fade_out)[:, None] ** 2
    total = signal.sosfilt(signal.butter(2, 25.0, "highpass", fs=RATE, output="sos"), total, axis=0)
    total *= 0.11 / np.sqrt((total ** 2).mean())  # the level the peaks are rounded off at
    total = np.tanh(total * 1.2) / 1.2  # the peaks rounded off
    total *= 0.89 / np.abs(total).max()
    print(f"sum: {len(total) / RATE:.1f} s, peak {np.abs(total).max():.2f}, "
          f"rms {20 * np.log10(np.sqrt((total ** 2).mean())):.1f} dB")
    wavfile.write(WORK / "mix.wav", RATE, total.astype(np.float32))
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", str(WORK / "mix.wav"), "-codec:a", "libmp3lame",
                    "-b:a", "256k", "-metadata", "title=Chai Latte Demo Song", str(OUT)], check=True)
    print(OUT)


if __name__ == "__main__":
    if "--mix-only" not in sys.argv:
        render()
    mix()
