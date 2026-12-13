# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
# The Waldo Creme engine: plain C++20, no JUCE dependency, testable on its own.
add_library(wc_engine INTERFACE)
add_library(wc::engine ALIAS wc_engine)
target_include_directories(wc_engine INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(wc_engine INTERFACE cxx_std_20)
