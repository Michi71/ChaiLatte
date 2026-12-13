#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""Export whole multisounds from a SoundFont 2 as WAV + SFZ for Kong M100.

For each job entry the preset's zones at one velocity are walked key by key
(0..127); keys that resolve to the same sample, root and tuning become one
SFZ region. Samples are written once each as 16-bit mono WAV with a 'smpl'
chunk; one-shots longer than `max_seconds` are shortened with a fade, looped
samples end at their loop end. A manifest.json records the source, licence
and attribution of every file (tools/check_provenance.sh requires it).

Job file:
{
  "font": {"path": "MuseScore_General.sf2", "license": "MIT",
           "attribution": "...", "url": "...", "version": "0.2.0", "sha256": "..."},
  "multisounds": [
    {"id": "piano", "name": "Grand Piano", "bank": 0, "program": 0,
     "velocity": 100, "max_seconds": 4.0, "drum": false}
  ]
}

Usage: sf2_multisound.py JOB.json OUT_DIR [--font PATH]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sf2_parse import (GEN_INSTRUMENT, GEN_ROOT_KEY, GEN_SAMPLE_ID, GEN_SAMPLE_MODES,  # noqa: E402
                       Sf2, Zone, _signed, _tune_cents, parse_sf2)

GEN_START, GEN_END, GEN_LOOP_START, GEN_LOOP_END = 0, 1, 2, 3
GEN_START_COARSE, GEN_END_COARSE, GEN_LOOP_START_COARSE, GEN_LOOP_END_COARSE = 4, 12, 45, 50
GEN_PAN, GEN_ATTENUATION = 17, 48


def _gen(op: int, zone: Zone, glob: Zone | None, default: int = 0) -> int:
    if op in zone.gens:
        return _signed(zone.gens[op])
    if glob is not None and op in glob.gens:
        return _signed(glob.gens[op])
    return default


def resolve_key(sf: Sf2, bank: int, program: int, key: int, velocity: int):
    """The sounding sample for one key: dict or None. Instrument and preset
    generators combine as SF2 says (offsets add, tuning adds)."""
    preset = next((p for p in sf.presets if p[1] == program and p[2] == bank), None)
    if preset is None:
        raise SystemExit(f"no preset bank {bank} program {program}")
    _, _, _, pzones = preset
    pglobal = next((z for z in pzones if GEN_INSTRUMENT not in z.gens), None)
    for pz in pzones:
        if GEN_INSTRUMENT not in pz.gens:
            continue
        lo, hi = pz.key_range()
        vlo, vhi = pz.vel_range()
        if not (lo <= key <= hi and vlo <= velocity <= vhi):
            continue
        _, izones = sf.instruments[pz.gens[GEN_INSTRUMENT]]
        iglobal = next((z for z in izones if GEN_SAMPLE_ID not in z.gens), None)
        for iz in izones:
            if GEN_SAMPLE_ID not in iz.gens:
                continue
            lo, hi = iz.key_range()
            vlo, vhi = iz.vel_range()
            if not (lo <= key <= hi and vlo <= velocity <= vhi):
                continue
            idx = iz.gens[GEN_SAMPLE_ID]
            sh = sf.samples[idx]
            root = iz.gens.get(GEN_ROOT_KEY, 0xFFFF)
            if root > 127:
                root = sh.original_pitch if sh.original_pitch <= 127 else 60
            g = lambda op: _gen(op, iz, iglobal)  # noqa: E731 (instrument level only, as SF2 requires)
            start = sh.start + g(GEN_START) + 32768 * g(GEN_START_COARSE)
            end = sh.end + g(GEN_END) + 32768 * g(GEN_END_COARSE)
            ls = sh.loop_start + g(GEN_LOOP_START) + 32768 * g(GEN_LOOP_START_COARSE)
            le = sh.loop_end + g(GEN_LOOP_END) + 32768 * g(GEN_LOOP_END_COARSE)
            looped = (_gen(GEN_SAMPLE_MODES, iz, iglobal) & 1) == 1
            tune = _tune_cents(iz, iglobal) + _tune_cents(pz, pglobal) - sh.pitch_correction
            pan = _gen(GEN_PAN, iz, iglobal) + _gen(GEN_PAN, pz, pglobal)          # 0.1 %
            atten = _gen(GEN_ATTENUATION, iz, iglobal) + _gen(GEN_ATTENUATION, pz, pglobal)  # cB
            return {"sample": idx, "name": sh.name, "rate": sh.rate, "start": start, "end": end,
                    "loop_start": ls, "loop_end": le, "looped": looped and le > ls,
                    "root": root, "tune": tune,
                    # one side of a stereo pair is exported, centred (mono)
                    "pan": 0 if sh.type in (2, 4) else max(-100, min(100, pan // 5)),
                    "volume": -0.1 * max(0, atten) * 0.4}  # SF2 attenuation is applied at 0.4 in most players
    return None


def read16(sf: Sf2, a: int, b: int) -> list[int]:
    return list(struct.unpack_from(f"<{b - a}h", sf.smpl, a * 2))


def write_wav16(path: Path, frames: list[int], rate: int, root: int, loop: tuple[int, int] | None) -> None:
    data = struct.pack(f"<{len(frames)}h", *frames)
    fmt = struct.pack("<HHIIHH", 1, 1, rate, rate * 2, 2, 16)
    loops = [] if loop is None else [loop]
    smpl = struct.pack("<9I", 0, 0, round(1e9 / rate), root, 0, 0, 0, len(loops), 0)
    for ls, le in loops:
        smpl += struct.pack("<6I", 0, 0, ls, le - 1, 0, 0)   # end inclusive
    chunks = b"fmt " + struct.pack("<I", len(fmt)) + fmt
    chunks += b"smpl" + struct.pack("<I", len(smpl)) + smpl
    chunks += b"data" + struct.pack("<I", len(data)) + data + (b"\0" if len(data) & 1 else b"")
    path.write_bytes(b"RIFF" + struct.pack("<I", 4 + len(chunks)) + b"WAVE" + chunks)


def export(sf: Sf2, entry: dict, out: Path, written: dict, manifest: list, font: dict) -> dict:
    mid = entry["id"]
    vel = entry.get("velocity", 100)
    drum = entry.get("drum", False)
    max_s = entry.get("max_seconds", 4.0)
    keys = []
    for k in range(128):
        r = resolve_key(sf, entry["bank"], entry["program"], k, vel)
        keys.append(r)
    regions = []
    k = 0
    while k < 128:
        r = keys[k]
        if r is None:
            k += 1
            continue
        sig = (r["sample"], r["root"], r["tune"], r["start"], r["end"])
        hi = k
        while not drum and hi + 1 < 128 and keys[hi + 1] is not None and (
                keys[hi + 1]["sample"], keys[hi + 1]["root"], keys[hi + 1]["tune"],
                keys[hi + 1]["start"], keys[hi + 1]["end"]) == sig:
            hi += 1
        regions.append((k, hi, r))
        k = hi + 1

    lines = [f"// {entry['name']} -- exported from {font['file']} (bank {entry['bank']}, "
             f"program {entry['program']}, velocity {vel}) by tools/extract/sf2_multisound.py",
             f"// License: {font['license']}. {font['attribution']}", ""]
    for lo, hi, r in regions:
        key = (r["sample"], r["start"], r["end"], r["loop_start"], r["loop_end"], r["looped"])
        if key not in written:
            frames = read16(sf, r["start"], r["end"])
            loop = None
            # a loop that ends beyond max_seconds (long decaying samples such
            # as the piano) is not kept: the sample becomes a shortened one-shot
            keep_loop = r["looped"] and not drum and (r["loop_end"] - r["start"]) <= max_s * r["rate"]
            if keep_loop:
                ls, le = r["loop_start"] - r["start"], r["loop_end"] - r["start"]
                frames = frames[:le]
                loop = (ls, le)
            else:
                cap = int(max_s * r["rate"])
                if len(frames) > cap:
                    frames = frames[:cap]
                    fade = min(len(frames), int(0.05 * r["rate"]))
                    for i in range(fade):
                        frames[-fade + i] = int(frames[-fade + i] * (1 - (i + 1) / fade))
            fname = f"{mid}_{len([w for w in written if True]) :03d}.wav"
            write_wav16(out / fname, frames, r["rate"], r["root"], loop)
            written[key] = (fname, loop)
            manifest.append({"id": fname[:-4], "file": fname, "multisound": mid,
                             "source": {"font": font["file"], "font_version": font.get("version", ""),
                                        "sample_name": r["name"], "bank": entry["bank"],
                                        "program": entry["program"], "license": font["license"],
                                        "attribution": font["attribution"], "url": font.get("url", "")}})
        fname, loop = written[key]
        region = [f"<region> sample={fname}", f"lokey={lo}", f"hikey={hi}",
                  f"pitch_keycenter={r['root']}"]
        if r["tune"]:
            region.append(f"tune={r['tune']}")
        if r["pan"]:
            region.append(f"pan={r['pan']}")
        if r["volume"]:
            region.append(f"volume={r['volume']:.1f}")
        region.append("loop_mode=" + ("one_shot" if drum else ("loop_continuous" if loop else "no_loop")))
        lines.append(" ".join(region))
    (out / f"{mid}.sfz").write_text("\n".join(lines) + "\n")
    return {"id": mid, "name": entry["name"], "regions": len(regions)}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("job")
    ap.add_argument("out_dir")
    ap.add_argument("--font", help="path of the SF2 (overrides the job)")
    a = ap.parse_args(argv)
    job = json.loads(Path(a.job).read_text())
    font = dict(job["font"])
    for need in ("license", "attribution"):
        if not font.get(need):
            raise SystemExit(f"font needs '{need}'")
    path = Path(a.font or font["path"])
    if font.get("sha256"):
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if digest != font["sha256"]:
            raise SystemExit(f"{path}: sha256 {digest} does not match the job")
    font["file"] = path.name
    sf = parse_sf2(path)
    out = Path(a.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    for old in list(out.glob("*.wav")) + list(out.glob("*.sfz")):
        old.unlink()
    written: dict = {}
    manifest: list = []
    index = []
    for entry in job["multisounds"]:
        index.append(export(sf, entry, out, written, manifest, font))
    (out / "manifest.json").write_text(json.dumps({"multisounds": index, "samples": manifest}, indent=1) + "\n")
    total = sum(f.stat().st_size for f in out.glob("*.wav"))
    print(f"{len(index)} multisounds, {len(manifest)} samples, {total / 1e6:.1f} MB -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
