// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The sampled strings compiled into the plugin: VSCO 2 CE (assets/samples/
// vsco_strings, CC0) first, then the GM strings from MuseScore General
// (assets/samples/musescore_strings, MIT). WAV + SFZ were written by the
// tools in tools/extract. Loaded and prepared once per process.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include <chai/section.h>

namespace chaiplug {

// Names in library order (from the manifests, without loading any audio).
const std::vector<std::string>& factorySampleNames();

// The prepared multisounds, same order. The first call loads them (about
// 45 MB of PCM); later calls return the same library.
const chai::Library& factorySamples();

}  // namespace chaiplug
