# Choir samples: licence and notices

The audio files and SFZ programs in this folder are licensed under the
Creative Commons Attribution 4.0 International licence (CC BY 4.0):
https://creativecommons.org/licenses/by/4.0/legalcode

They are derived from **epic-choir v1.0** by thepok
(https://github.com/thepok/epic-choir, release
https://github.com/thepok/epic-choir/releases/tag/v1.0), CC BY 4.0, which is
itself a derived work of **VocalSet**:

> Wilkins, J., Prem Seetharaman, Alison Wahl, & Bryan Pardo. (2018).
> VocalSet: A Singing Voice Dataset (Version 1.2) [Dataset]. Zenodo.
> https://doi.org/10.5281/zenodo.1442513 — CC BY 4.0.
> Paper: "VocalSet: A Singing Voice Dataset", Proceedings of the 19th
> International Society for Music Information Retrieval Conference (ISMIR),
> Paris, 2018.

Credit, as asked for by epic-choir:

> Choir samples derived from VocalSet (Wilkins, Seetharaman, Wahl, Pardo
> 2018), CC BY 4.0, https://doi.org/10.5281/zenodo.1442513 — epic-choir by
> thepok

## Changes

- epic-choir (by thepok): segments of VocalSet's long tones, scales and
  arpeggios cut, pitch-shifted by at most 2 semitones, sustains extended from
  their own audio, level-matched, placed in a simulated hall and summed per
  note into soprano, alto, tenor and bass section samples.
- Chai Latte (by Michi71, `tools/extract/choir_multisound.py`, job
  `tools/extract/jobs/epic_choir.json`): of the mf samples on "ah", "oo", "oh", "ee" and "eh",
  every voice part that has a sample at a note was mixed to mono, set to the
  same loudness and summed with the others; the sum was trimmed at its onset,
  looped with a baked equal-power crossfade and normalised.

No endorsement by the VocalSet authors or by thepok is implied.
