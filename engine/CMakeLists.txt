# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
# The Chai Latte engine: plain C++20, no JUCE dependency, testable on its own.
add_library(chai_engine INTERFACE)
add_library(chai::engine ALIAS chai_engine)
target_include_directories(chai_engine INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(chai_engine INTERFACE cxx_std_20)
