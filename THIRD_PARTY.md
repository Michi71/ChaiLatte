# Third-party material

## Build dependencies (git submodules / fetched at build time)

| Project | License | Shipped in the binary |
|---|---|---|
| JUCE | AGPL-3.0 (or commercial) | yes |
| clap-juce-extensions | MIT | yes (CLAP wrapper) |
| CLAP SDK (via clap-juce-extensions) | MIT | yes |
| Steinberg VST3 SDK (via JUCE) | MIT | yes |
| Pamplejuce cmake helpers (sudara/cmake-includes) | MIT | no |
| CPM.cmake 0.42.0 (`tools/cmake/`, kept in the repository) | MIT | no |
| Catch2 (tests only) | BSL-1.0 | no |

## Fonts

`assets/fonts/` holds the fonts of the editor; they are compiled into the plugin.

- Roboto Condensed (Regular, Bold), Copyright 2011 Google Inc., Apache
  License 2.0: [assets/fonts/LICENSE-RobotoCondensed.txt](assets/fonts/LICENSE-RobotoCondensed.txt).
- Roboto Mono (Regular), Copyright 2015 The Roboto Mono Project Authors,
  SIL Open Font License 1.1: [assets/fonts/OFL-RobotoMono.txt](assets/fonts/OFL-RobotoMono.txt).

## Factory samples: VSCO 2 Community Edition (CC0 1.0)

`assets/samples/vsco_strings/` holds 8 multisounds (95 samples, about 36 MB,
16-bit mono) made from the string samples of VSCO 2: Community Edition with
`tools/extract/vsco_multisound.py` (job: `tools/extract/jobs/vsco_strings.json`):
mixed to mono, trimmed at the onset, looped with a baked equal-power
crossfade, normalised, and placed at the pitch they sound (the section and
contrabass recordings name their notes an octave low). They are compiled
into the plugin.

**VSCO 2: Community Edition by Versilian Studios / Sam Gossner**, recorded by
Sam Gossner and Simon Dalzell (Ivy Audio), sample cutting by Elan Hickler
(Soundemote). Homepage: https://versilian-studios.com/vsco-community/ —
source: https://github.com/sgossner/VSCO-2-CE

Released under CC0 1.0 ([assets/samples/vsco_strings/LICENSE-CC0.txt](assets/samples/vsco_strings/LICENSE-CC0.txt)).
The authors ask that the samples are not sold on their own, that
improvements are kept open, and for credit with a link to the homepage, as
given here and in the plugin's about box.

## Factory samples: MuseScore_General.sf2 v0.2 (MIT)

`assets/samples/musescore_strings/` holds 7 multisounds (67 samples, about
9 MB) exported from MuseScore_General.sf2 v0.2 with
`tools/extract/sf2_multisound.py` (job: `tools/extract/jobs/musescore_strings.json`,
which pins the SHA-256 of the source file): GM programs 45–47, 49–51 and 53.
They are compiled into the plugin.

Source: https://ftp.osuosl.org/pub/musescore/soundfont/MuseScore_General/

The full license, including the notices that must accompany every
derivative work, is in
[assets/samples/musescore_strings/LICENSE.md](assets/samples/musescore_strings/LICENSE.md).

- FluidR3 (original version) by Frank Wen, Copyright (c) 2000-02
- Mono conversion (FluidR3Mono) by Michael Cowgill, Copyright (c) 2014-17
- Adaptation for MuseScore_General.sf2 by S. Christian Collins, Copyright (c) 2018-19

Released under the MIT license.

## Factory samples: epic-choir v1.0 / VocalSet (CC BY 4.0)

`assets/samples/epic_choir/` holds 5 multisounds (Choir Aah, Ooh, Oh, Ee and
Eh; 85 samples, about 44 MB, 16-bit mono) made with `tools/extract/choir_multisound.py`
(job: `tools/extract/jobs/epic_choir.json`, which pins the SHA-256 of the four
release zips). For each note, the soprano, alto, tenor and bass samples that
cover it (dynamic mf) were mixed to mono, set to the same loudness, summed,
looped with a baked equal-power crossfade and normalised. They are compiled
into the plugin.

> Choir samples derived from VocalSet (Wilkins, Seetharaman, Wahl, Pardo
> 2018), CC BY 4.0, https://doi.org/10.5281/zenodo.1442513 — epic-choir by
> thepok, CC BY 4.0, https://github.com/thepok/epic-choir

- VocalSet: Wilkins, J., Prem Seetharaman, Alison Wahl, & Bryan Pardo
  (2018). *VocalSet: A Singing Voice Dataset* (Version 1.2). Zenodo.
  https://doi.org/10.5281/zenodo.1442513 — CC BY 4.0.
- epic-choir v1.0 by thepok (a derived work of VocalSet: cut, pitch-shifted by
  at most 2 semitones, sustains extended, placed in a simulated hall, summed
  per note), https://github.com/thepok/epic-choir/releases/tag/v1.0 — CC BY 4.0.

The samples in this folder were changed again (mixed across voice parts,
looped, levelled). No endorsement by the VocalSet authors or by thepok is
implied. Licence and notices: [assets/samples/epic_choir/LICENSE.md](assets/samples/epic_choir/LICENSE.md).
The credit is also shown in the plugin's about box.

## Code shared with the sibling projects

The sample reader (`engine/include/chai/sinc.h`, `sample.h`, `instrument.h`,
`sfz.h`), the effect building blocks in `engine/include/chai/fx/`, the SFZ
loader and MIDI learn in `plugin/` come from Kong M100 (same author, same
licence).
