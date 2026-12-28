cmake_minimum_required(VERSION 3.22)

# macOS: build a universal binary (Apple Silicon + Intel) that runs on macOS 11+
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")

# The version: releases set it from their tag (v1.2.3 -> 1.2.3); the update checker compares against it.
set(EDP_VERSION "1.1.1" CACHE STRING "EDP Sampler version")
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

# The interface font, Inter (SIL Open Font License: Resources/Fonts/Inter-LICENSE.txt), built in
juce_add_binary_data(EdpFonts SOURCES Resources/Fonts/Inter-Regular.ttf Resources/Fonts/Inter-Bold.ttf)

# Two plugins from the same code: EDP Sampler (multisampled instruments) and EDP Drum Rack (128 pads).
# EDP Sampler keeps the original plugin ID, so existing projects still find it.
function(edp_add_plugin target name code kind categories)
    juce_add_plugin(${target}
        COMPANY_NAME                "EDP"
        PRODUCT_NAME                "${name}"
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
        PLUGIN_CODE                 ${code}
        AU_MAIN_TYPE                kAudioUnitType_MusicDevice
        VST3_CATEGORIES             ${categories}
        FORMATS                     AU VST3 Standalone)

    file(GLOB EDP_HEADERS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Source/*.h)   # listed so they show up in Xcode and IDEs
    target_sources(${target} PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/NativeText.cpp
        Source/ReaperGlue.cpp
        ${EDP_HEADERS})
    source_group(TREE ${CMAKE_SOURCE_DIR}/Source PREFIX Source FILES ${EDP_HEADERS}
        Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/NativeText.cpp Source/ReaperGlue.cpp)
    if(APPLE)
        target_sources(${target} PRIVATE Source/NativeText.mm)   # native text fields (typing spaces in REAPER)
    endif()

    target_compile_definitions(${target} PUBLIC
        EDP_PLUGIN_KIND=${kind}
        EDP_VERSION_STRING="${EDP_VERSION}"
        EDP_GITHUB_REPO="ebbnflow98/EDP-Sampler"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(${target}
        PRIVATE
            EdpFonts
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endfunction()

#              target        name             code  kind (0 drums, 1 keys)  VST3 categories
edp_add_plugin(EdpSampler    "EDP Sampler"    Sfz1  1  "Instrument;Sampler")
edp_add_plugin(EdpDrumRack   "EDP Drum Rack"  Drk1  0  "Instrument;Drum")
