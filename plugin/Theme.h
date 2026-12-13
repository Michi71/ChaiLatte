// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The panel's colours in one place: an espresso-brown plate with a crema
// accent, and a warm cream LCD with dark brown ink.
//
// The values are constexpr ARGB numbers, not juce::Colour objects: a static
// Colour copied from another static Colour in a different translation unit
// can be read before it is initialised.
#pragma once

#include <cstdint>

namespace wcplug::theme {

inline constexpr std::uint32_t back = 0xff15110f;     // behind everything
inline constexpr std::uint32_t panel = 0xff2a211c;    // section panels
inline constexpr std::uint32_t plateTop = 0xff4a3a30, plateBottom = 0xff2b211b;  // header plate
inline constexpr std::uint32_t accent = 0xffd9a866;   // crema
inline constexpr std::uint32_t accent2 = 0xff8fb7a8;  // a cool second trace (mod envelope)
inline constexpr std::uint32_t text = 0xffefe6da, dim = 0xffa39383;
inline constexpr std::uint32_t ledOff = 0xff3a2c22;
inline constexpr std::uint32_t lcdBack = 0xffd8c19a, lcdGlow = 0xfff1e2c2, lcdInk = 0xff2b1a10;

}  // namespace wcplug::theme
