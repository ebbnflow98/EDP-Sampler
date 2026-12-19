cmake_minimum_required(VERSION 3.22)

# macOS: build a universal binary (Apple Silicon + Intel) that runs on macOS 11+
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")

# The version: releases set it from their tag (v1.2.3 -> 1.2.3); the update checker compares against it.
set(EDP_VERSION "1.0.0" CACHE STRING "EDP Sampler version")
project(EdpSampler VERSION ${EDP_VERSION})

# Copy the built plugins into /Library/Audio/Plug-Ins (on for your Mac, off on GitHub's build machines).
option(EDP_INSTALL_AFTER_BUILD "Copy the plugins into the system plug-in folders after building" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Use a local JUCE checkout if you pass -DJUCE_DIR=/path/to/JUCE, otherwise download it.
if(DEFINED JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.15
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(EdpSampler
    COMPANY_NAME                "EDP"
    PRODUCT_NAME                "EDP Sampler"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VERSION                     ${EDP_VERSION}
    COPY_PLUGIN_AFTER_BUILD     ${EDP_INSTALL_AFTER_BUILD}
    VST3_COPY_DIR               "/Library/Audio/Plug-Ins/VST3"
    AU_COPY_DIR                 "/Library/Audio/Plug-Ins/Components"
    PLUGIN_MANUFACTURER_CODE    Dsmp
    PLUGIN_CODE                 Sfz1
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument Sampler
    FORMATS                     AU VST3 Standalone)

target_sources(EdpSampler PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/NativeText.cpp
    Source/ReaperGlue.cpp)
if(APPLE)
    target_sources(EdpSampler PRIVATE Source/NativeText.mm)   # native text fields (typing spaces in REAPER)
endif()

target_compile_definitions(EdpSampler PUBLIC
    EDP_VERSION_STRING="${EDP_VERSION}"
    EDP_GITHUB_REPO="ebbnflow98/EDP-Sampler"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(EdpSampler
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
