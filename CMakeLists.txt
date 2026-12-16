# SPDX-License-Identifier: AGPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Michi71
#
# Chai Latte -- Pamplejuce layout, as in Kong M100 and Donald D500: JUCE, the Pamplejuce
# cmake helpers (sudara/cmake-includes) and clap-juce-extensions are git
# submodules; the engine is its own library in engine/, the plugin code
# lives in plugin/, the tests in tests/.
cmake_minimum_required(VERSION 3.25)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PamplejuceVersion)
# CPM 0.42.0, kept in the repository (MIT, SHA-256 2020b4fc...ce8a). The
# Pamplejuce bootstrap (cmake/CPM.cmake, also included by cmake/Tests.cmake)
# downloads it, which failed in CI; with the file already in place and its
# hash matching, CMake's file(DOWNLOAD) skips the download.
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/tools/cmake/CPM_0.42.0.cmake" DESTINATION "${CMAKE_BINARY_DIR}/cmake")
include(CPM)
include(PamplejuceMacOS)
# 10.15, so the plugins load on Catalina; the template's 10.14 no longer
# builds with the libc++ of current SDKs
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version" FORCE)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(JUCEDefaults)

set(PROJECT_NAME "ChaiLatte")
set(PRODUCT_NAME "Chai Latte")
set(COMPANY_NAME "Michi71")
set(BUNDLE_ID "de.michi71.chailatte")
set(FORMATS AU VST3)

# Same reason as in Kong M100 and Donald D500: the unsigned Windows .exe trips a generic
# virus-scanner heuristic, so the standalone is opt-in there. Tried in 1.3.1:
# Microsoft Defender took the release's .exe for an unwanted program
# (Program:Win32/Wacapew.C!ml), built with LTO and without; the VST3 and CLAP
# of the same build passed every scanner. Until the app is code-signed, the
# releases leave it out.
if(WIN32)
    option(CHAI_STANDALONE "Build the standalone app" OFF)
else()
    option(CHAI_STANDALONE "Build the standalone app" ON)
endif()
if(CHAI_STANDALONE)
    list(PREPEND FORMATS Standalone)
endif()

option(CHAI_LTO "Link-time optimisation of the plugin binaries" ON)

set(CMAKE_POLICY_DEFAULT_CMP0141 NEW CACHE STRING "" FORCE)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded CACHE STRING "" FORCE)

project(${PROJECT_NAME} VERSION ${CURRENT_VERSION})

include(PamplejuceLog)
include(PamplejuceFunctions)

add_subdirectory(JUCE)
add_subdirectory(modules/clap-juce-extensions EXCLUDE_FROM_ALL)

# The engine: plain C++20, no JUCE.
add_subdirectory(engine)

juce_add_plugin("${PROJECT_NAME}"
    COMPANY_NAME "${COMPANY_NAME}"
    COMPANY_COPYRIGHT "Copyright 2026 Michi71, AGPL-3.0-or-later"
    COMPANY_WEBSITE "https://github.com/Michi71/ChaiLatte"
    BUNDLE_ID "${BUNDLE_ID}"
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Mi71
    PLUGIN_CODE ChLt
    # rendered from assets/icon/chai_latte_icon.svg by Builds/Tests "[.icon]"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/chai_latte_icon.png"
    FORMATS "${FORMATS}"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    PRODUCT_NAME "${PRODUCT_NAME}")

clap_juce_extensions_plugin(TARGET "${PROJECT_NAME}"
    CLAP_ID "${BUNDLE_ID}"
    CLAP_FEATURES instrument synthesizer stereo)

# Factory presets (tools/presets/make_presets.py), compiled in.
file(GLOB CHAI_FACTORY_PRESETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/presets/*.json")
juce_add_binary_data(ChaiLattePresets HEADER_NAME PresetData.h NAMESPACE PresetData SOURCES ${CHAI_FACTORY_PRESETS})
set_target_properties(ChaiLattePresets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# Factory multisounds: VSCO 2 CE strings (tools/extract/vsco_multisound.py)
# and MuseScore General strings (tools/extract/sf2_multisound.py), each with
# its SFZ files and manifest. Two targets: both folders have a manifest.json.
file(GLOB CHAI_VSCO_SAMPLES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/vsco_strings/*.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/vsco_strings/*.sfz"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/vsco_strings/manifest.json")
juce_add_binary_data(ChaiLatteVsco HEADER_NAME VscoData.h NAMESPACE VscoData SOURCES ${CHAI_VSCO_SAMPLES})
set_target_properties(ChaiLatteVsco PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
file(GLOB CHAI_GM_SAMPLES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/musescore_strings/*.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/musescore_strings/*.sfz"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/musescore_strings/manifest.json")
juce_add_binary_data(ChaiLatteGm HEADER_NAME GmData.h NAMESPACE GmData SOURCES ${CHAI_GM_SAMPLES})
set_target_properties(ChaiLatteGm PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
# The mixed choir from epic-choir / VocalSet (tools/extract/choir_multisound.py).
file(GLOB CHAI_CHOIR_SAMPLES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/epic_choir/*.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/epic_choir/*.sfz"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/samples/epic_choir/manifest.json")
juce_add_binary_data(ChaiLatteChoir HEADER_NAME ChoirData.h NAMESPACE ChoirData SOURCES ${CHAI_CHOIR_SAMPLES})
set_target_properties(ChaiLatteChoir PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# The panel's fonts, so that it looks the same on every system (as Donald D500).
file(GLOB CHAI_FONTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/*.ttf")
juce_add_binary_data(ChaiLatteFonts HEADER_NAME FontData.h NAMESPACE FontData SOURCES ${CHAI_FONTS})
set_target_properties(ChaiLatteFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

add_library(SharedCode INTERFACE)
target_compile_features(SharedCode INTERFACE cxx_std_20)
if(MSVC)
  target_compile_options(SharedCode INTERFACE /Zc:__cplusplus)
endif()

file(GLOB_RECURSE SourceFiles CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/plugin/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/plugin/*.h")
target_sources(SharedCode INTERFACE ${SourceFiles})

target_compile_definitions(SharedCode
    INTERFACE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    CMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
    VERSION="${CURRENT_VERSION}"
    PRODUCT_NAME_WITHOUT_VERSION="Chai Latte")

target_link_libraries(SharedCode
    INTERFACE
    chai::engine
    ChaiLattePresets
    ChaiLatteVsco
    ChaiLatteGm
    ChaiLatteChoir
    ChaiLatteFonts
    juce_audio_utils
    juce_audio_processors
    juce_dsp
    juce_gui_basics
    juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
if(CHAI_LTO)
  target_link_libraries(SharedCode INTERFACE juce::juce_recommended_lto_flags)
endif()

target_link_libraries("${PROJECT_NAME}" PRIVATE SharedCode)

# One Tests target from tests/*.cpp.
pamplejuce_add_tests(SOURCE_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/plugin")
add_library(TestWarnings INTERFACE)
if(NOT MSVC)
  target_compile_options(TestWarnings INTERFACE -Wno-float-equal)
endif()
target_link_libraries(Tests PRIVATE TestWarnings)

include(GitHubENV)
