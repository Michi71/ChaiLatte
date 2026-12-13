// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Builds an chai::Instrument from an .sfz file and the WAV / AIFF / FLAC
// files it names. Runs on the message thread; not real-time safe.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>
#include <memory>

#include <chai/instrument.h>

namespace chaiplug {

struct LoadResult {
    std::shared_ptr<const chai::Instrument> instrument;  // null on failure
    juce::StringArray messages;                          // warnings or the error
};

// Loop points: loop_start / loop_end from the file, else the sample's own
// (WAV smpl, AIFF inst). Loops play unless loop_mode is no_loop / one_shot.
// Stereo files are mixed to mono; files over 60 s are skipped.
LoadResult loadSfz(const juce::File& sfzFile);

// The same from SFZ text; `open` returns a stream for a sample path as the
// SFZ names it (nullptr if missing). Used for the embedded factory samples.
using SampleOpener = std::function<std::unique_ptr<juce::InputStream>(const juce::String&)>;
LoadResult loadSfzText(const juce::String& name, const juce::String& text, const SampleOpener& open);

}  // namespace chaiplug
