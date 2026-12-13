// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Entry point of the Tests target: pamplejuce_add_tests() gathers every
// tests/*.cpp into one executable linked against Catch2 without its main.
#include <juce_gui_basics/juce_gui_basics.h>

#include <catch2/catch_session.hpp>

int main(int argc, char* argv[]) {
    // The MessageManager for the processor, its APVTS, the editor and timers.
    juce::ScopedJuceInitialiser_GUI gui;
    return Catch::Session().run(argc, argv);
}
