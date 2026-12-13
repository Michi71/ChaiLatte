// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Which keys sound with a program: for the on-screen keyboard, which greys
// out the keys that play nothing. A key sounds when a part that is not
// silent takes it (its key range) and makes a sound there: Texture and
// Lines play every key they take, the Section only where its multisound has
// a zone (after the part's transpose and octave). The MIDI channel is not
// asked: the keyboard shows the keys, not a channel.
#pragma once

#include <algorithm>
#include <array>

#include "chai/instrument.h"
#include "chai/program.h"

namespace chai {

using KeyMap = std::array<bool, 128>;

// The keys the Section plays, before its part's key range: where its
// instrument has a zone, moved by the part's transpose and octave.
inline KeyMap sectionKeys(const SectionParams& s, const Instrument* inst) {
    KeyMap k{};
    if (!inst) return k;
    for (int n = 0; n < 128; ++n) {
        const int note = std::clamp(n + s.common.transpose, 0, 127);
        const int key = std::clamp(note + 12 * std::clamp(s.octave, -2, 2), 0, 127);
        k[static_cast<std::size_t>(n)] = std::any_of(inst->zones.begin(), inst->zones.end(), [key](const Zone& z) {
            return key >= z.loKey && key <= z.hiKey && z.loVel <= 127 && z.hiVel >= 1;
        });
    }
    return k;
}

inline KeyMap playableKeys(const Program& p, const Instrument* sectionInstrument) {
    KeyMap k{};
    const auto take = [&k](const PartCommon& c, const KeyMap* only) {
        if (c.volume <= 0.0f) return;
        for (int n = std::max(0, c.minNote); n <= std::min(127, c.maxNote); ++n) {
            const auto i = static_cast<std::size_t>(n);
            if (!only || (*only)[i]) k[i] = true;
        }
    };
    take(p.texture.common, nullptr);
    take(p.lines.common, nullptr);
    const KeyMap sec = sectionKeys(p.section, sectionInstrument);
    take(p.section.common, &sec);
    return k;
}

}  // namespace chai
