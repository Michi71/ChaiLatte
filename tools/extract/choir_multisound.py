#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""Turn the epic-choir release (an SATB vowel choir derived from VocalSet,
CC BY 4.0) into looped mixed-choir multisounds (16-bit mono WAV + SFZ +
manifest.json) for Chai Latte's Section part.

The release comes as one zip per voice part (S, A, T, B); every part has a
sample per whole tone (C, D, E, F#, G#, A#) for five vowels and three
dynamics. The samples are read straight from the zips, whose SHA-256 the
job pins. For one multisound (a vowel at one dynamic) and each root:

  1. take every part that has a sample at that root (`parts`, optionally
     limited by `lo` / `hi` or by `skip`, a list of roots to leave out:
     a section singing breathily at the top of its range hisses in a
     loop), mix each to mono, cut it at its onset and set
     it to the same sustain loudness, so that no part covers the others;
  2. sum them: a unison of the parts whose range holds the note, thinner at
     the ends of the range (one part), fuller in the middle;
  3. loop and level the sum as tools/extract/vsco_multisound.py does (its
     loop search, baked equal-power crossfade and loudness are reused).

The `f` dynamic of the release clips in most samples; use `p` or `mf`.

Job file:
{
  "source": {"name": "...", "license": "CC-BY-4.0", "url": "...", "attribution": "...",
             "zips": {"S": {"file": "epic-choir-v1.0-S.zip", "sha256": "..."}, ...}},
  "multisounds": [
    {"id": "choir_aah", "name": "Choir Aah", "vowel": "ah", "dynamic": "mf",
     "parts": ["S", "A", "T", "B"], "max_seconds": 5.5}
  ]
}

Usage: choir_multisound.py JOB.json ZIP_DIR OUT_DIR
"""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import io
import json
import re
import sys
import wave
import zipfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vsco_multisound as vm  # noqa: E402  (the loop search and WAV writer)

NAME_RE = re.compile(r"^samples/([SATB])/\1_([a-z]+)_(p|mf|f)_([A-G])(s?)(\d)\.wav$")
PITCH = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def read_wav_bytes(data: bytes) -> tuple[np.ndarray, int]:
    """Mono float -1..1 from 16-bit PCM."""
    with wave.open(io.BytesIO(data), "rb") as w:
        ch, width, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(n)
    if width != 2:
        raise SystemExit(f"unexpected sample width {width}")
    x = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    return x.reshape(-1, ch).mean(axis=1), rate


def index(zips: dict[str, zipfile.ZipFile]) -> dict[tuple[str, str, str, int], tuple[str, str]]:
    """(part, vowel, dynamic, root) -> (part, member name)."""
    out = {}
    for part, z in zips.items():
        for name in z.namelist():
            m = NAME_RE.match(name)
            if not m or m.group(1) != part:
                continue
            root = (int(m.group(6)) + 1) * 12 + PITCH[m.group(4)] + (1 if m.group(5) else 0)
            out[(part, m.group(2), m.group(3), root)] = (part, name)
    return out


def sustain_rms(x: np.ndarray, rate: int) -> float:
    """The level of the held vowel: 1 to 4 s after the onset."""
    seg = x[int(1.0 * rate):int(4.0 * rate)]
    if len(seg) < rate // 2:
        raise ValueError(f"{len(x) / rate:.2f} s is too short for a sustain level")
    level = float(np.sqrt(np.mean(seg ** 2)))
    if not np.isfinite(level) or level <= 0.0:
        raise ValueError("silent or broken sustain")
    return level


def mix(members: list[tuple[str, str]], zips: dict[str, zipfile.ZipFile]) -> tuple[np.ndarray, int]:
    parts, rate = [], None
    for part, name in members:
        x, r = read_wav_bytes(zips[part].read(name))
        if rate not in (None, r):
            raise SystemExit("mixed sample rates")
        rate = r
        x = x[vm.onset(x, r):]
        try:
            parts.append(x / sustain_rms(x, r))
        except ValueError as err:
            raise SystemExit(f"{name}: {err}") from err
    n = min(len(x) for x in parts)
    return sum(x[:n] for x in parts) / len(parts), rate


def export(entry: dict, zips: dict[str, zipfile.ZipFile], idx: dict, out: Path, source: dict,
           manifest: list) -> dict:
    roots: dict[int, list[tuple[str, str]]] = {}
    for p in entry["parts"]:
        part, lo, hi = (p, 0, 127) if isinstance(p, str) else (p["part"], p.get("lo", 0), p.get("hi", 127))
        skip = set() if isinstance(p, str) else set(p.get("skip", []))
        for (pt, vowel, dyn, root), member in idx.items():
            if pt == part and vowel == entry["vowel"] and dyn == entry["dynamic"] and lo <= root <= hi and root not in skip:
                roots.setdefault(root, []).append(member)
    if not roots:
        raise SystemExit(f"{entry['id']}: no samples")
    notes = sorted(roots)
    stretch = entry.get("stretch", 4)
    mid = entry["id"]
    lines = [f"// {entry['name']} -- {source['name']} ({source['license']}), prepared by "
             "tools/extract/choir_multisound.py", f"// {source['attribution']}", ""]
    max_s = entry.get("max_seconds", 5.5)
    xfade = entry.get("xfade", 0.25)
    for i, root in enumerate(notes):
        lo = max(0, root - stretch) if i == 0 else (notes[i - 1] + root) // 2 + 1
        hi = min(127, root + stretch) if i == len(notes) - 1 else (root + notes[i + 1]) // 2
        x, rate = mix(roots[root], zips)
        end = min(int(max_s * rate), len(x) - int(0.3 * rate))
        s, e, sc = vm.find_loop(x, rate, end, entry.get("loop_after", 1.0), entry.get("min_loop", 2.0), xfade)
        y = vm.bake_crossfade(x, s, e, int(xfade * rate))
        y *= 10 ** (entry.get("rms_db", -18.0) / 20) / (np.sqrt(np.mean(y[s:e] ** 2)) or 1.0)
        info: dict = {"loop_start": s, "loop_end": e, "loop_score": round(sc, 3), "parts": len(roots[root])}
        peak = float(np.max(np.abs(y)))
        if peak > 0.98:
            y *= 0.98 / peak
            info["limited_db"] = round(20 * np.log10(0.98 / peak), 1)
        fname = f"{mid}_{root:03d}.wav"
        vm.write_wav16(out / fname, y, rate, root, (s, e))
        manifest.append({"id": fname[:-4], "file": fname, "multisound": mid,
                         "source": {"collection": source["name"],
                                    "files": [f"{source['zips'][p]['file']}:{n}" for p, n in roots[root]],
                                    "license": source["license"], "attribution": source["attribution"],
                                    "url": source["url"]}, **info})
        lines.append(f"<region> sample={fname} lokey={lo} hikey={hi} pitch_keycenter={root} loop_mode=loop_continuous")
    (out / f"{mid}.sfz").write_text("\n".join(lines) + "\n")
    return {"id": mid, "name": entry["name"], "regions": len(notes)}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("job")
    ap.add_argument("zip_dir")
    ap.add_argument("out_dir")
    a = ap.parse_args(argv)
    job = json.loads(Path(a.job).read_text())
    source = job["source"]
    for need in ("license", "attribution", "url", "zips"):
        if not source.get(need):
            raise SystemExit(f"source needs '{need}'")
    out = Path(a.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    manifest: list = []
    with contextlib.ExitStack() as files:
        zips = {}
        for part, z in source["zips"].items():
            path = Path(a.zip_dir) / z["file"]
            if sha256(path) != z["sha256"]:
                raise SystemExit(f"{path}: SHA-256 differs from the job")
            zips[part] = files.enter_context(zipfile.ZipFile(path))
        idx = index(zips)
        # written aside first: a failed run leaves the samples there are
        with vm.staged(out) as stage:
            multisounds = [export(e, zips, idx, stage, source, manifest) for e in job["multisounds"]]
            (stage / "manifest.json").write_text(
                json.dumps({"multisounds": multisounds, "samples": manifest}, indent=1) + "\n")
    total = sum(f.stat().st_size for f in out.glob("*.wav"))
    weak = [s["id"] for s in manifest if s.get("loop_score", 1.0) < 0.6]
    print(f"{len(multisounds)} multisounds, {len(manifest)} samples, {total / 1e6:.1f} MB -> {out}")
    if weak:
        print("loops with a low score (listen to them):", ", ".join(weak))
    return 0


if __name__ == "__main__":
    sys.exit(main())
