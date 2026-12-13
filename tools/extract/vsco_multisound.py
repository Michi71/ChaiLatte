#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""Turn VSCO 2 Community Edition string recordings into looped multisounds
(16-bit mono WAV + SFZ + manifest.json) for Chai Latte's Section part.

The recordings are long sustained notes without loop points. For each note:

  1. mix to mono, find the onset (first frame above -36 dB of the peak) and
     keep 5 ms before it;
  2. for a sustained articulation, search a loop: the end lies near
     `max_seconds`, the start at least `min_loop` seconds earlier and after
     `loop_after` seconds (past the attack). Candidates are scored by the
     normalised correlation of the material that the crossfade joins; the
     best one gets an equal-power crossfade of `xfade` seconds baked into
     the loop end, so the jump back to the loop start is seamless;
  3. a one-shot (pizzicato) is cut at `max_seconds` with a 30 ms fade;
  4. every note is set to the same sustain loudness (RMS of the loop, or of
     the first 300 ms of a one-shot), so that a multisound plays evenly;
     with `"level": "held"` the measure is instead the K-weighted loudness
     (ITU-R BS.1770) of the held note from 0.3 s to the loop end, attack
     included: closer to what is heard when the takes differ in attack or
     in how hard they are played.

Key ranges: each note covers the keys up to half-way to its neighbours; the
outer notes reach `stretch` semitones beyond their root.

Job file:
{
  "source": {"name": "VSCO 2 CE", "license": "CC0-1.0", "url": "...",
             "attribution": "..."},
  "multisounds": [
    {"id": "violins", "name": "Violins", "mode": "loop", "max_seconds": 5.0,
     "parts": [{"dir": "Strings/Violin Section/susVib", "match": "_v1\\.wav$",
                "lo": 0, "hi": 127}]}
  ]
}
`match` picks the files of one dynamic layer; `lo`/`hi` limit the roots a
part contributes (for the combined section), counted after `transpose`.
`transpose` (semitones) corrects the note names of a folder: VSCO's section
and contrabass recordings are named an octave low (middle C is "C3"; the
violin section's lowest note, G3, is "G2"), the solo violin's are not.
`gain_db` shifts the sustain
level of a part's notes (a take played harder sounds louder at the same
RMS).

Usage: vsco_multisound.py JOB.json SOURCE_DIR OUT_DIR
"""
from __future__ import annotations

import argparse
import contextlib
import json
import re
import shutil
import struct
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

NOTE_RE = re.compile(r"_([A-G])(#?)(-?\d)(?=_)")
PITCH = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def note_of(name: str) -> int | None:
    m = NOTE_RE.search(name)
    if not m:
        return None
    return (int(m.group(3)) + 1) * 12 + PITCH[m.group(1)] + (1 if m.group(2) else 0)


def read_wav(path: Path) -> tuple[np.ndarray, int]:
    """Mono float -1..1. 16 and 24 bit PCM (the two formats of VSCO 2 CE)."""
    with wave.open(str(path), "rb") as w:
        ch, width, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(n)
    if width == 2:
        x = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    elif width == 3:
        b = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3)
        v = (b[:, 0].astype(np.int32) | (b[:, 1].astype(np.int32) << 8) | (b[:, 2].astype(np.int32) << 16))
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v.astype(np.float64) / float(1 << 23)
    else:
        raise SystemExit(f"{path}: {8 * width}-bit samples are not handled")
    return x.reshape(-1, ch).mean(axis=1), rate


def write_wav16(path: Path, x: np.ndarray, rate: int, root: int, loop: tuple[int, int] | None) -> None:
    pcm = np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2").tobytes()
    fmt = struct.pack("<HHIIHH", 1, 1, rate, rate * 2, 2, 16)
    chunks = b"fmt " + struct.pack("<I", len(fmt)) + fmt
    if loop:
        smpl = struct.pack("<9I", 0, 0, int(1e9 / rate), root, 0, 0, 0, 1, 0)
        smpl += struct.pack("<6I", 0, 0, loop[0], loop[1] - 1, 0, 0)  # end inclusive
        chunks += b"smpl" + struct.pack("<I", len(smpl)) + smpl
    chunks += b"data" + struct.pack("<I", len(pcm)) + pcm
    path.write_bytes(b"RIFF" + struct.pack("<I", 4 + len(chunks)) + b"WAVE" + chunks)


def onset(x: np.ndarray, rate: int) -> int:
    peak = np.max(np.abs(x)) or 1.0
    above = np.nonzero(np.abs(x) > peak * 10 ** (-36 / 20))[0]
    return max(0, int(above[0]) - int(0.005 * rate)) if len(above) else 0


def find_loop(x: np.ndarray, rate: int, end: int, after: float, min_loop: float, xfade: float) -> tuple[int, int, float]:
    """(start, end, score). The end is moved within 50 ms to a rising zero
    crossing; the start is searched in 2 ms steps, then refined around the
    best step frame by frame."""
    xf = int(xfade * rate)
    win = xf  # what the crossfade joins: the xf frames before each point
    lo = max(int(after * rate), win + 1)
    hi = end - int(min_loop * rate)
    if hi <= lo:
        raise ValueError("sample too short for a loop")
    seg = x[end - int(0.05 * rate):end]
    zc = np.nonzero((seg[:-1] < 0) & (seg[1:] >= 0))[0]
    if len(zc):
        end = end - int(0.05 * rate) + int(zc[-1]) + 1
    ref = x[end - win:end]
    ref = ref - ref.mean()
    nref = np.sqrt(np.dot(ref, ref)) or 1.0
    tail = int(0.004 * rate)
    a = x[end - tail:end]
    na = np.sqrt(np.dot(a, a)) or 1.0

    def score(s: int) -> float:
        c = x[s - win:s]
        c = c - c.mean()
        nc = np.sqrt(np.dot(c, c)) or 1.0
        # the last few ms matter most: the waveforms must line up at the joint
        b = x[s - tail:s]
        nb = np.sqrt(np.dot(b, b)) or 1.0
        return 0.5 * float(np.dot(ref, c) / (nref * nc)) + 0.5 * float(np.dot(a, b) / (na * nb))

    step = max(1, int(0.002 * rate))
    best = max(range(lo, hi, step), key=score)
    best = max(range(max(lo, best - step), min(hi, best + step)), key=score)
    return best, end, score(best)


def bake_crossfade(x: np.ndarray, start: int, end: int, xf: int) -> np.ndarray:
    y = x[:end].copy()
    t = (np.arange(xf) + 0.5) / xf
    a, b = np.cos(t * np.pi / 2), np.sin(t * np.pi / 2)
    # gains for partly correlated material: keep the level through the fade
    u, v = x[end - xf:end], x[start - xf:start]
    r = np.clip(np.dot(u, v) / ((np.sqrt(np.dot(u, u)) * np.sqrt(np.dot(v, v))) or 1.0), 0.0, 1.0)
    norm = 1.0 / np.sqrt(1.0 + 2.0 * r * a * b)
    y[end - xf:end] = (u * a + v * b) * norm
    return y


def k_weighted_db(x: np.ndarray, rate: int) -> float:
    """Mean square after the BS.1770 K-weighting (shelf + high-pass), in dB."""
    from scipy.signal import bilinear, lfilter

    # the two analogue prototypes of BS.1770 (shelf, high-pass), their corners
    # prewarped for the bilinear transform: at 48 kHz this gives the standard's
    # coefficients, at other rates the same curve
    def warp(f: float) -> float:
        return 2 * rate * np.tan(np.pi * f / rate)

    f0, g, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    w = warp(f0)
    vh, vb = 10 ** (g / 20), 10 ** (g / 40)
    b1, a1 = bilinear([vh, vb * w / q, w * w], [1, w / q, w * w], rate)
    w2 = warp(38.13547087602444)
    b2, a2 = bilinear([1, 0, 0], [1, w2 / 0.5003270373238773, w2 * w2], rate)
    b2 = b2 / b2[0]  # the standard's high-pass passes 1 at the top: [1, -2, 1]
    y = lfilter(b2, a2, lfilter(b1, a1, x))
    return 10 * np.log10(np.mean(y ** 2) + 1e-20)


def process(path: Path, entry: dict, gain_db: float = 0.0) -> tuple[np.ndarray, int, tuple[int, int] | None, dict]:
    x, rate = read_wav(path)
    x = x[onset(x, rate):]
    info: dict = {}
    max_n = int(entry.get("max_seconds", 5.0) * rate)
    if entry["mode"] == "loop":
        end = min(max_n, len(x) - int(0.3 * rate))
        xf = int(entry.get("xfade", 0.25) * rate)
        s, e, sc = find_loop(x, rate, end, entry.get("loop_after", 1.0), entry.get("min_loop", 1.2),
                             entry.get("xfade", 0.25))
        y = bake_crossfade(x, s, e, xf)
        loop: tuple[int, int] | None = (s, e)
        level = np.sqrt(np.mean(y[s:e] ** 2))
        if entry.get("level") == "held":
            level = 10 ** (k_weighted_db(y[int(0.3 * rate):e], rate) / 20)
        info = {"loop_start": s, "loop_end": e, "loop_score": round(sc, 3)}
    else:
        y = x[:max_n].copy()
        fade = min(len(y), int(0.03 * rate))
        y[len(y) - fade:] *= np.linspace(1.0, 0.0, fade)
        loop = None
        level = np.sqrt(np.mean(y[: int(0.3 * rate)] ** 2))
    target = 10 ** ((entry.get("rms_db", -18.0) + gain_db) / 20)
    y *= target / (level or 1.0)
    peak = np.max(np.abs(y))
    if peak > 0.98:  # a strong attack: keep it unclipped, the note a little softer
        y *= 0.98 / peak
        info["limited_db"] = round(20 * np.log10(0.98 / peak), 1)
    return y, rate, loop, info


def alias(entry: dict, out: Path, source: dict, done: dict[str, list[tuple[int, str, str]]]) -> dict:
    """A multisound made of other multisounds' notes, by root range: an SFZ
    only, no new WAV."""
    notes: list[tuple[int, str, str]] = []
    for part in entry["parts"]:
        for root, fname, mode in done[part["from"]]:
            if part.get("lo", 0) <= root <= part.get("hi", 127):
                notes.append((root, fname, mode))
    notes.sort()
    stretch = entry.get("stretch", 12)
    lines = [f"// {entry['name']} -- {source['name']} ({source['license']}), notes of "
             + ", ".join(p["from"] for p in entry["parts"]) + " by root range", f"// {source['attribution']}", ""]
    for i, (root, fname, mode) in enumerate(notes):
        lo = max(0, root - stretch) if i == 0 else (notes[i - 1][0] + root) // 2 + 1
        hi = min(127, root + stretch) if i == len(notes) - 1 else (root + notes[i + 1][0]) // 2
        lines.append(f"<region> sample={fname} lokey={lo} hikey={hi} pitch_keycenter={root} loop_mode={mode}")
    (out / f"{entry['id']}.sfz").write_text("\n".join(lines) + "\n")
    return {"id": entry["id"], "name": entry["name"], "regions": len(notes)}


def export(entry: dict, src: Path, out: Path, source: dict, manifest: list,
           done: dict[str, list[tuple[int, str, str]]]) -> dict:
    notes: list[tuple[int, Path, float]] = []
    for part in entry["parts"]:
        rx = re.compile(part["match"])
        for f in sorted((src / part["dir"]).glob("*.wav")):
            n = note_of(f.name)
            if n is not None:
                n += part.get("transpose", 0)
            if n is None or not rx.search(f.name) or not (part.get("lo", 0) <= n <= part.get("hi", 127)):
                continue
            if any(k == n for k, _, _ in notes):  # one file per root
                continue
            notes.append((n, f, part.get("gain_db", 0.0)))
    if not notes:
        raise SystemExit(f"{entry['id']}: no files")
    notes.sort()
    stretch = entry.get("stretch", 12)
    mid = entry["id"]
    lines = [f"// {entry['name']} -- {source['name']} ({source['license']}), prepared by "
             "tools/extract/vsco_multisound.py", f"// {source['attribution']}", ""]
    for i, (root, f, gain) in enumerate(notes):
        lo = max(0, root - stretch) if i == 0 else (notes[i - 1][0] + root) // 2 + 1
        hi = min(127, root + stretch) if i == len(notes) - 1 else (root + notes[i + 1][0]) // 2
        y, rate, loop, info = process(f, entry, gain)
        fname = f"{mid}_{root:03d}.wav"
        write_wav16(out / fname, y, rate, root, loop)
        manifest.append({"id": fname[:-4], "file": fname, "multisound": mid,
                         "source": {"collection": source["name"], "file": str(f.relative_to(src)),
                                    "license": source["license"], "attribution": source["attribution"],
                                    "url": source["url"]}, **info})
        mode = "loop_continuous" if loop else "one_shot"
        lines.append(f"<region> sample={fname} lokey={lo} hikey={hi} pitch_keycenter={root} loop_mode={mode}")
        done.setdefault(mid, []).append((root, fname, mode))
    (out / f"{mid}.sfz").write_text("\n".join(lines) + "\n")
    return {"id": mid, "name": entry["name"], "regions": len(notes)}


@contextlib.contextmanager
def staged(out: Path):
    """A fresh directory beside `out`; on success its files replace the
    samples, multisounds and manifest in `out`, on failure it goes away."""
    stage = Path(tempfile.mkdtemp(prefix=f".{out.name}.", dir=out.parent))
    try:
        yield stage
        for old in list(out.glob("*.wav")) + list(out.glob("*.sfz")):
            old.unlink()
        for f in stage.iterdir():
            f.replace(out / f.name)
    finally:
        shutil.rmtree(stage, ignore_errors=True)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("job")
    ap.add_argument("source_dir")
    ap.add_argument("out_dir")
    a = ap.parse_args(argv)
    job = json.loads(Path(a.job).read_text())
    source = job["source"]
    for need in ("license", "attribution", "url"):
        if not source.get(need):
            raise SystemExit(f"source needs '{need}'")
    out = Path(a.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    manifest: list = []
    done: dict[str, list[tuple[int, str, str]]] = {}
    # everything is written aside first: a failed run leaves the samples there are
    with staged(out) as stage:
        index = [alias(e, stage, source, done) if e.get("mode") == "alias"
                 else export(e, Path(a.source_dir), stage, source, manifest, done) for e in job["multisounds"]]
        (stage / "manifest.json").write_text(json.dumps({"multisounds": index, "samples": manifest}, indent=1) + "\n")
    total = sum(f.stat().st_size for f in out.glob("*.wav"))
    weak = [s["id"] for s in manifest if s.get("loop_score", 1.0) < 0.6]
    print(f"{len(index)} multisounds, {len(manifest)} samples, {total / 1e6:.1f} MB -> {out}")
    if weak:
        print("loops with a low score (listen to them):", ", ".join(weak))
    return 0


if __name__ == "__main__":
    sys.exit(main())
