# Working rules for this repository

- Code, comments, commit messages and docs in English. Every source file
  starts with the SPDX header (`AGPL-3.0-or-later`, `2026 Michi71`).
- `engine/` stays plain C++20 without JUCE; the audio thread neither
  allocates nor locks (`ProgramReader::read` reads parameters by index).
- Parameter IDs (`plugin/Parameters.cpp`) are part of saved sessions and
  presets: never rename or remove one; add new ones at the end of their group.
  The 32 sequencer steps must stay one contiguous block of four values each.
- Factory presets are generated: edit `tools/presets/make_presets.py` and
  run it, never the JSON files by hand.
- Samples come only through the extraction tools and their pinned jobs;
  record source and licence in `THIRD_PARTY.md` and `docs/PROVENANCE.md`.
- `doc/` (the Crema manual and audio examples) is third-party research
  material: read it, never copy from it, never commit it.
- Before calling a change done: `cmake --build Builds && ctest --test-dir
  Builds --output-on-failure`; for level changes also render the presets
  (`CHAI_RENDER_DIR=… Builds/Tests "[.render]"`).
