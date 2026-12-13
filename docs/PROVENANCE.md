# Provenance

Chai Latte follows the way the Waldorf Crema works — a string machine with
registrations, an ensemble, a second synth part, two effects and an
arpeggiator / sequencer — as described in its public manual. It contains no
code, wavetables, samples or presets of that instrument; its manual and
audio examples were used for listening and reading only and are not part of
this repository (`doc/` is ignored by git).

## Synthesis

| What | Method | Source of the target |
|---|---|---|
| Divider bank (`strings.h`) | 12 phase accumulators at the top octave (MIDI 120–131), every key a power-of-two division read analytically (`frac((c + i·inc) / 2^k)`), wrap at 2^12 cycles; optional slow drift per master | the principle of divide-down organs and string machines; own implementation |
| Footages | 16', 8', 4' as polyBLEP saw and square of the divisions | textbook polyBLEP |
| Registrations | six fixed mixes of footages and waves, each with its own filter chain (high-pass, low-pass, peaks); Choir: a three-formant bank ("ah"); Brass: a per-voice low-pass that swells open | own design, voiced by ear |
| Variation morph | equal-power crossfade between neighbouring registrations, weights ramped per control block | own design |
| String phaser | four first-order allpasses with a slow LFO | textbook |
| Ensemble (`ensemble.h`) | three modulated delay taps, LFOs at 0.63 Hz and 5.9 Hz with 120° offsets; three spreads | the classic BBD ensemble structure; own values |
| Wavetables (`wavetable.h`) | 17 tables × 16 waves built from own additive / spectral recipes by inverse FFT, 10 band-limited mip levels | own recipes, no instrument's waves as target |
| FM (`fm.h`) | four sine operators, six fixed algorithms with ratios and levels chosen by ear | textbook FM |
| Lines (`lines.h`) | polyBLEP saw / pulse with sub oscillator, a Shape macro over four voicings, ZDF state-variable low-pass | own design |
| Envelope times (`dsp.h`) | `0.001 s · 20000^k` (1 ms … 20 s) | own choice |
| LFO rates | `0.05 Hz · 800^k` (0.05 … 40 Hz) | the range in the public manual |
| Effects (`effects.h`, `fx/`) | modulated delays (chorus, flanger), allpass phasers, tremolo, ADAA drive, delays; FDN reverb (8 lines, Hadamard) with an octave-up shimmer (a pitch shifter: two crossfaded taps sliding through a 60 ms window) in its feedback | textbook structures; own values |
| Arpeggiator / sequencer (`arp.h`) | six patterns, 1–4 octaves, divisions 1/4 … 1/32 with triplets, swing; 32 steps with transpose, tie and velocity | the feature set of the instrument; own implementation |

## Samples

| Folder | Source | Licence | Pinned by |
|---|---|---|---|
| `assets/samples/vsco_strings/` | VSCO 2 CE, git commit `440300901dfe9275fd84e0b7763af1f8443ae62e` | CC0 1.0 | `tools/extract/jobs/vsco_strings.json` (directories and file patterns) |
| `assets/samples/musescore_strings/` | MuseScore_General.sf2 v0.2 | MIT | `tools/extract/jobs/musescore_strings.json` (SHA-256 `ee51d2c4…8b9bf3`) |
| `assets/samples/epic_choir/` | epic-choir v1.0 release zips (S, A, T, B), derived from VocalSet 1.2 (`VocalSet11.zip`, md5 `0c093962…3b649b81` per epic-choir's SOURCE.json) | CC BY 4.0 | `tools/extract/jobs/epic_choir.json` (SHA-256 of all four zips) |

Every audio file in a sample folder is listed in that folder's
`manifest.json`; each SFZ names its source and licence in its header.

## Presets

All 60 factory presets are written by `tools/presets/make_presets.py` from
values chosen by ear; none is a copy of a preset of another instrument.
