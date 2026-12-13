// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The panel's colours in one place: a dark spiced-tea plate with a cinnamon
// accent, and a milky chai LCD with dark brown ink.
//
// The values are constexpr ARGB numbers, not juce::Colour objects: a static
// Colour copied from another static Colour in a different translation unit
// can be read before it is initialised.
#pragma once

#include <cstdint>

namespace chaiplug::theme {

inline constexpr std::uint32_t back = 0xff15110f;     // behind everything
inline constexpr std::uint32_t panel = 0xff2a211c;    // section panels
inline constexpr std::uint32_t plateTop = 0xff4a3a30, plateBottom = 0xff2b211b;  // header plate
inline constexpr std::uint32_t accent = 0xffd98f52;   // cinnamon
inline constexpr std::uint32_t accent2 = 0xff9cbf8e;  // cardamom  // a cool second trace (mod envelope)
inline constexpr std::uint32_t text = 0xffefe6da, dim = 0xffa39383;
inline constexpr std::uint32_t ledOff = 0xff3a2c22;
inline constexpr std::uint32_t lcdBack = 0xffdcc3a2, lcdGlow = 0xfff4e6d2, lcdInk = 0xff2b1a10;

}  // namespace chaiplug::theme
