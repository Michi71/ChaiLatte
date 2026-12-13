// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// A multisound: prepared samples plus the zones that map them onto keys and
// velocities. Several zones may match one note (layers).
#pragma once

#include <string>
#include <vector>

#include "chai/sample.h"

namespace chai {

struct Zone {
    int sample = 0;          // index into Instrument::samples
    int loKey = 0, hiKey = 127;
    int loVel = 1, hiVel = 127;
    float rootKey = 60.0f;   // MIDI note at which the sample plays at its native rate
    float tuneCents = 0.0f;
    float gainDb = 0.0f;
    float pan = 0.0f;        // -1 left .. +1 right
    bool loop = true;        // only meaningful when the sample has loop points

    bool matches(int note, int vel) const { return note >= loKey && note <= hiKey && vel >= loVel && vel <= hiVel; }
};

struct Instrument {
    std::string name;
    std::vector<PreparedSample> samples;
    std::vector<Zone> zones;
};

}  // namespace chai
