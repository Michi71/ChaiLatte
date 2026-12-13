#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
"""SoundFont 2 parser (taken over from Donald D500's tools/extract, same
author and licence). Kong M100 uses parse_sf2() and the data classes from
sf2_multisound.py; the attack/loop cutter below is D500's and kept as is.

Extract attack transients and loops from SoundFont 2 files.

Reads a job file (JSON) that names the fonts -- each with its license and
attribution, which are mandatory -- and the samples to cut. Writes 24-bit
mono WAVs with a 'smpl' chunk (unity note, pitch fraction, loop points)
and a manifest.json that records where every sample came from.

Standard library only: the SF2 parser is our own (RIFF, pdta, sdta).

Job file:
{
  "fonts": {
    "fluid": {"path": "FluidR3_GM.sf2", "license": "MIT",
              "attribution": "FluidR3_GM by Frank Wen"}
  },
  "samples": [
    {"id": "marimba_attack", "font": "fluid", "bank": 0, "program": 12,
     "key": 60, "category": "attack", "length_ms": 250, "fade_ms": 40},
    {"id": "flute_loop", "font": "fluid", "bank": 0, "program": 73,
     "key": 72, "category": "loop"}
  ]
}

Usage: sf2_extract.py JOB.json OUT_DIR [--font ID=PATH] [--keep-going]
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

# Generator operators (SF2.04 spec, section 8.1.2).
GEN_KEY_RANGE = 43
GEN_VEL_RANGE = 44
GEN_INSTRUMENT = 41
GEN_SAMPLE_ID = 53
GEN_SAMPLE_MODES = 54
GEN_ROOT_KEY = 58
GEN_COARSE_TUNE = 51   # semitones, signed
GEN_FINE_TUNE = 52     # cents, signed

ONSET_THRESHOLD_DB = -50.0


class Sf2Error(Exception):
    pass


@dataclass
class SampleHeader:
    name: str
    start: int
    end: int
    loop_start: int
    loop_end: int
    rate: int
    original_pitch: int
    pitch_correction: int
    link: int
    type: int


@dataclass
class Zone:
    gens: dict[int, int] = field(default_factory=dict)

    def key_range(self) -> tuple[int, int]:
        v = self.gens.get(GEN_KEY_RANGE)
        return (0, 127) if v is None else (v & 0xFF, (v >> 8) & 0xFF)

    def vel_range(self) -> tuple[int, int]:
        v = self.gens.get(GEN_VEL_RANGE)
        return (0, 127) if v is None else (v & 0xFF, (v >> 8) & 0xFF)


@dataclass
class Sf2:
    presets: list[tuple[str, int, int, list[Zone]]]   # name, program, bank, zones
    instruments: list[tuple[str, list[Zone]]]
    samples: list[SampleHeader]
    smpl: bytes
    sm24: bytes | None


def _chunks(data: bytes, offset: int, end: int):
    while offset + 8 <= end:
        cid, size = struct.unpack_from("<4sI", data, offset)
        body = offset + 8
        yield cid.decode("latin-1"), body, size
        offset = body + size + (size & 1)


def _cstr(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("latin-1").strip()


def _zones(bags: list[tuple[int, int]], gens: list[tuple[int, int]], first: int, last: int) -> list[Zone]:
    zones = []
    for b in range(first, last):
        z = Zone()
        for g in range(bags[b][0], bags[b + 1][0]):
            op, amount = gens[g]
            z.gens[op] = amount
        zones.append(z)
    return zones


def parse_sf2(path: Path) -> Sf2:
    data = path.read_bytes()
    if len(data) < 12 or data[0:4] != b"RIFF" or data[8:12] != b"sfbk":
        raise Sf2Error(f"{path}: not a SoundFont 2 file")
    lists: dict[str, tuple[int, int]] = {}
    for cid, body, size in _chunks(data, 12, len(data)):
        if cid == "LIST":
            lists[data[body:body + 4].decode("latin-1")] = (body + 4, body + size)
    if "sdta" not in lists or "pdta" not in lists:
        raise Sf2Error(f"{path}: missing sdta or pdta")

    smpl = sm24 = None
    for cid, body, size in _chunks(data, *lists["sdta"]):
        if cid == "smpl":
            smpl = data[body:body + size]
        elif cid == "sm24":
            sm24 = data[body:body + size]
    if smpl is None:
        raise Sf2Error(f"{path}: no smpl chunk")

    pd: dict[str, bytes] = {}
    for cid, body, size in _chunks(data, *lists["pdta"]):
        pd[cid] = data[body:body + size]
    for need in ("phdr", "pbag", "pgen", "inst", "ibag", "igen", "shdr"):
        if need not in pd:
            raise Sf2Error(f"{path}: missing {need}")

    def records(cid: str, fmt: str):
        size = struct.calcsize(fmt)
        raw = pd[cid]
        return [struct.unpack_from(fmt, raw, i) for i in range(0, len(raw) - size + 1, size)]

    phdr = records("phdr", "<20sHHHIII")
    pbag = [(g, m) for g, m in records("pbag", "<HH")]
    pgen = [(op, amt) for op, amt in records("pgen", "<HH")]
    inst = records("inst", "<20sH")
    ibag = [(g, m) for g, m in records("ibag", "<HH")]
    igen = [(op, amt) for op, amt in records("igen", "<HH")]
    shdr = records("shdr", "<20sIIIIIBbHH")

    presets = []
    for i in range(len(phdr) - 1):   # last record is the EOP terminator
        name, program, bank, bag, *_ = phdr[i]
        presets.append((_cstr(name), program, bank, _zones(pbag, pgen, bag, phdr[i + 1][3])))
    instruments = []
    for i in range(len(inst) - 1):   # last record is EOI
        instruments.append((_cstr(inst[i][0]), _zones(ibag, igen, inst[i][1], inst[i + 1][1])))
    samples = [SampleHeader(_cstr(s[0]), *s[1:]) for s in shdr[:-1]]   # last is EOS
    return Sf2(presets, instruments, samples, smpl, sm24)


def _signed(v: int) -> int:
    return v - 0x10000 if v > 0x7FFF else v


def _tune_cents(zone: Zone, global_zone: Zone | None) -> int:
    """coarseTune * 100 + fineTune of a zone; a global zone supplies defaults."""
    def gen(op: int) -> int:
        if op in zone.gens:
            return _signed(zone.gens[op])
        if global_zone is not None and op in global_zone.gens:
            return _signed(global_zone.gens[op])
        return 0
    return 100 * gen(GEN_COARSE_TUNE) + gen(GEN_FINE_TUNE)


@dataclass
class Resolved:
    preset: str
    sample: SampleHeader
    sample_index: int
    root_key: int
    looped: bool
    tune_cents: int = 0   # coarse + fine tune of the instrument and preset zones


def resolve(sf: Sf2, bank: int, program: int, key: int, velocity: int = 100) -> Resolved:
    preset = next((p for p in sf.presets if p[1] == program and p[2] == bank), None)
    if preset is None:
        raise Sf2Error(f"no preset bank {bank} program {program}")
    name, _, _, pzones = preset
    pglobal = next((z for z in pzones if GEN_INSTRUMENT not in z.gens), None)
    for pz in pzones:
        if GEN_INSTRUMENT not in pz.gens:
            continue   # global zone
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
            looped = (iz.gens.get(GEN_SAMPLE_MODES, 0) & 1) == 1
            # SF2 adds the preset zone's tuning to the instrument zone's.
            tune = _tune_cents(iz, iglobal) + _tune_cents(pz, pglobal)
            return Resolved(name, sh, idx, root, looped, tune)
    raise Sf2Error(f"preset '{name}' has no sample for key {key}")


def sample_frames(sf: Sf2, sh: SampleHeader) -> list[int]:
    """The sample as 24-bit integers (sm24 low bytes when present)."""
    n = sh.end - sh.start
    hi = struct.unpack_from(f"<{n}h", sf.smpl, sh.start * 2)
    if sf.sm24 is not None and len(sf.sm24) >= sh.end:
        lo = sf.sm24[sh.start:sh.end]
        return [(h << 8) | lo[i] for i, h in enumerate(hi)]
    return [h << 8 for h in hi]


def onset(x: list[int], threshold_db: float = ONSET_THRESHOLD_DB) -> int:
    """First frame above threshold (relative to the peak), moved back to the
    zero crossing before it."""
    peak = max((abs(v) for v in x), default=0)
    if peak == 0:
        raise Sf2Error("silent sample")
    limit = peak * 10.0 ** (threshold_db / 20.0)
    i = next(i for i, v in enumerate(x) if abs(v) > limit)
    while i > 0 and (x[i - 1] > 0) == (x[i] > 0) and x[i - 1] != 0:
        i -= 1
    if i > 0 and x[i - 1] == 0:   # start on the zero sample itself
        i -= 1
    return i


def next_zero_crossing(x: list[int], i: int) -> int:
    while i + 1 < len(x) and (x[i] > 0) == (x[i + 1] > 0) and x[i] != 0:
        i += 1
    return min(i + 1, len(x))


@dataclass
class Cut:
    frames: list[int]
    loop: tuple[int, int] | None
    onset: int


def cut_attack(x: list[int], rate: int, length_ms: float, fade_ms: float) -> Cut:
    start = onset(x)
    end = next_zero_crossing(x, min(len(x) - 1, start + int(rate * length_ms / 1000.0)))
    y = x[start:end]
    fade = min(len(y), int(rate * fade_ms / 1000.0))
    for i in range(fade):   # raised-cosine fade to silence
        g = 0.5 + 0.5 * math.cos(math.pi * (i + 1) / fade)
        y[len(y) - fade + i] = int(round(y[len(y) - fade + i] * g))
    return Cut(y, None, start)


def cut_loop(x: list[int], sh: SampleHeader) -> Cut:
    ls, le = sh.loop_start - sh.start, sh.loop_end - sh.start
    if not (0 <= ls < le <= len(x)):
        raise Sf2Error(f"sample '{sh.name}' has no usable loop")
    start = min(onset(x), ls)
    return Cut(x[start:le], (ls - start, le - start), start)


def _smpl_chunk(rate: int, root_key: int, cents: float, loop: tuple[int, int] | None) -> bytes:
    """WAV 'smpl' chunk. The pitch fraction raises the unity note by
    fraction / 2^32 semitones, so a root below root_key is written as
    (root_key - 1) plus a fraction."""
    period_ns = int(round(1e9 / rate))
    root = root_key + cents / 100.0
    unity = math.floor(root)
    fraction = int(round((root - unity) * 2 ** 32)) & 0xFFFFFFFF
    loops = [] if loop is None else [struct.pack("<IIIIII", 0, 0, loop[0], loop[1] - 1, 0, 0)]
    head = struct.pack("<IIIIIIIII", 0, 0, period_ns, unity, fraction, 0, 0, len(loops), 0)
    return head + b"".join(loops)


def write_wav24(path: Path, frames: list[int], rate: int, root_key: int, cents: float,
                loop: tuple[int, int] | None) -> None:
    pcm = bytearray()
    for v in frames:
        v = max(-0x800000, min(0x7FFFFF, v))
        pcm += struct.pack("<i", v)[:3]
    fmt = struct.pack("<HHIIHH", 1, 1, rate, rate * 3, 3, 24)
    smpl = _smpl_chunk(rate, root_key, cents, loop)

    def chunk(cid: bytes, body: bytes) -> bytes:
        return cid + struct.pack("<I", len(body)) + body + (b"\0" if len(body) & 1 else b"")

    body = b"WAVE" + chunk(b"fmt ", fmt) + chunk(b"smpl", smpl) + chunk(b"data", bytes(pcm))
    path.write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)


def run(job_path: Path, out_dir: Path, font_paths: dict[str, Path] | None = None,
        keep_going: bool = False) -> dict:
    job = json.loads(job_path.read_text())
    fonts = job.get("fonts", {})
    for fid, path in (font_paths or {}).items():
        if fid not in fonts:
            raise Sf2Error(f"--font: unknown font '{fid}'")
        fonts[fid]["path"] = str(path)
    for fid, f in fonts.items():
        for need in ("path", "license", "attribution"):
            if not f.get(need):
                raise Sf2Error(f"font '{fid}': '{need}' is required")
    out_dir.mkdir(parents=True, exist_ok=True)
    parsed: dict[str, Sf2] = {}
    entries = []
    skipped = []
    for s in job.get("samples", []):
        try:
            entries.append(_extract_one(s, fonts, parsed, job_path, out_dir))
        except Sf2Error as e:
            if not keep_going:
                raise
            skipped.append({"id": s.get("id"), "reason": str(e)})
    manifest = {"version": 1, "samples": entries}
    if skipped:
        manifest["skipped"] = skipped
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


def _extract_one(s: dict, fonts: dict, parsed: dict, job_path: Path, out_dir: Path) -> dict:
    f = fonts.get(s["font"])
    if f is None:
        raise Sf2Error(f"sample '{s['id']}': unknown font '{s['font']}'")
    font_path = (job_path.parent / f["path"]).resolve()
    if s["font"] not in parsed:
        parsed[s["font"]] = parse_sf2(font_path)
    sf = parsed[s["font"]]
    r = resolve(sf, s.get("bank", 0), s["program"], s["key"], s.get("velocity", 100))
    x = sample_frames(sf, r.sample)
    if s["category"] == "attack":
        cut = cut_attack(x, r.sample.rate, s.get("length_ms", 300), s.get("fade_ms", 40))
    elif s["category"] == "loop":
        cut = cut_loop(x, r.sample)
    else:
        raise Sf2Error(f"sample '{s['id']}': category must be 'attack' or 'loop'")
    # A positive pitch correction means the recording is sharp of its
    # nominal key, so it plays at nominal pitch from a root that much higher
    # -- SF2 applies the correction on playback; we fold it into the root.
    # Coarse / fine tune of the zones raise playback pitch like the correction.
    cents = float(r.sample.pitch_correction + r.tune_cents)
    file = f"{s['id']}.wav"
    write_wav24(out_dir / file, cut.frames, r.sample.rate, r.root_key, -cents, cut.loop)
    return {
        "id": s["id"],
        "file": file,
        "category": s["category"],
        "source": {
            "font": font_path.name,
            "license": f["license"],
            "attribution": f["attribution"],
            "preset": r.preset,
            "bank": s.get("bank", 0),
            "program": s["program"],
            "key": s["key"],
            "sample_name": r.sample.name,
        },
        "root_note": round(r.root_key - cents / 100.0, 4),
        "sample_rate": r.sample.rate,
        "frames": len(cut.frames),
        "loop": None if cut.loop is None else {"start": cut.loop[0], "end": cut.loop[1]},
        "extraction": {
            "onset_threshold_db": ONSET_THRESHOLD_DB,
            "onset_frame": cut.onset,
            "length_ms": s.get("length_ms", 300) if s["category"] == "attack" else None,
            "fade_ms": s.get("fade_ms", 40) if s["category"] == "attack" else None,
        },
    }


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("job", type=Path)
    ap.add_argument("out_dir", type=Path)
    ap.add_argument("--font", action="append", default=[], metavar="ID=PATH",
                    help="override a font path from the job file")
    ap.add_argument("--keep-going", action="store_true",
                    help="skip samples that cannot be cut and list them in the manifest")
    a = ap.parse_args(argv)
    fonts = {}
    for spec in a.font:
        fid, sep, path = spec.partition("=")
        if not sep:
            ap.error(f"--font expects ID=PATH, got '{spec}'")
        fonts[fid] = Path(path)
    try:
        m = run(a.job, a.out_dir, fonts, a.keep_going)
    except Sf2Error as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    print(f"wrote {len(m['samples'])} samples to {a.out_dir}")
    for sk in m.get("skipped", []):
        print(f"skipped {sk['id']}: {sk['reason']}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
