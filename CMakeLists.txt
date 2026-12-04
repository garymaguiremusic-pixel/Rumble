cmake_minimum_required(VERSION 3.22)

project(TechnoRumble VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# ------------------------------------------------------------------------------
# Options
option(RUMBLE_BUILD_PLUGIN      "Build the VST3 plugin"                                         ON)
option(RUMBLE_BUILD_STANDALONE  "Also build a standalone app for testing"                       OFF)
option(RUMBLE_BUILD_TESTS       "Build the unit tests (downloads Catch2)"                       ON)
option(RUMBLE_COPY_AFTER_BUILD  "Install the plugin into the user plugin folder after building" OFF)
option(RUMBLE_BUILD_SCREENSHOT  "Build a tool that renders the editor to PNGs (docs/)"          OFF)
set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (leave empty to download JUCE 8.0.4)")
set(CATCH2_DIR "" CACHE PATH "Path to a local Catch2 checkout (leave empty to download Catch2 3.7.1)")

if(MSVC)
    add_compile_options(/utf-8)
endif()

# Build number shown in the plugin's bottom bar (the git commit), so it's clear which build is loaded
execute_process(COMMAND git rev-parse --short=7 HEAD WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                OUTPUT_VARIABLE RUMBLE_BUILD_ID OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT RUMBLE_BUILD_ID)
    set(RUMBLE_BUILD_ID "dev")
endif()

# ------------------------------------------------------------------------------
# JUCE
include(FetchContent)
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable(JUCE)
endif()

# ------------------------------------------------------------------------------
# DSP core: no GUI, shared by the plugin, the tests and the tools
set(RUMBLE_DSP_SOURCES
    Source/DSP/Modules.cpp
    Source/DSP/RumbleChain.cpp
    Source/DSP/Punch.cpp
    Source/DSP/Processing.cpp
    Source/DSP/Blend.cpp
    Source/DSP/RumbleEngine.cpp
    Source/DSP/OfflineRenderer.cpp)

# State, presets and the processor (shared by the plugin, the tests and the screenshot tool)
set(RUMBLE_PLUGIN_CORE_SOURCES
    Source/Parameters.cpp
    Source/State/ChainState.cpp
    Source/State/PresetManager.cpp
    Source/State/FactoryPresets.cpp
    Source/PluginProcessor.cpp)

set(RUMBLE_UI_SOURCES
    Source/PluginEditor.cpp
    Source/UI/Shared/CustomLookAndFeel.cpp
    Source/UI/Shared/VirusComponents.cpp
    Source/UI/Widgets.cpp
    Source/UI/Displays.cpp
    Source/UI/ChainCard.cpp
    Source/UI/ChainEditor.cpp
    Source/UI/ProcessingPanel.cpp
    Source/UI/BlendPanel.cpp
    Source/UI/LibraryPanel.cpp
    Source/UI/DragAudioHandle.cpp)

set(RUMBLE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    RUMBLE_BUILD_ID="${RUMBLE_BUILD_ID}")

set(RUMBLE_MODULES
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp)

# ------------------------------------------------------------------------------
# Plugin: a VST3 instrument (MIDI in triggers the punch; optional sidechain input)
if(RUMBLE_BUILD_PLUGIN)
    set(RUMBLE_FORMATS VST3)
    if(RUMBLE_BUILD_STANDALONE)
        list(APPEND RUMBLE_FORMATS Standalone)
    endif()

    if(CMAKE_CROSSCOMPILING)
        set(RUMBLE_VST3_MANIFEST FALSE)
    else()
        set(RUMBLE_VST3_MANIFEST TRUE)
    endif()

    # Same manufacturer as Virus Delay, MelodyMagic and KickDrum, so hosts list them under one vendor.
    juce_add_plugin(TechnoRumble
        PRODUCT_NAME                "TechnoRumble"
        COMPANY_NAME                "VirusDelay Project"
        BUNDLE_ID                   com.virusdelayproject.technorumble
        PLUGIN_MANUFACTURER_CODE    Vdpj
        PLUGIN_CODE                 Trmb
        FORMATS                     ${RUMBLE_FORMATS}
        IS_SYNTH                    TRUE
        NEEDS_MIDI_INPUT            TRUE
        NEEDS_MIDI_OUTPUT           FALSE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        VST3_CATEGORIES             Instrument Drum
        VST3_AUTO_MANIFEST          ${RUMBLE_VST3_MANIFEST}
        COPY_PLUGIN_AFTER_BUILD     ${RUMBLE_COPY_AFTER_BUILD})

    target_sources(TechnoRumble PRIVATE ${RUMBLE_DSP_SOURCES} ${RUMBLE_PLUGIN_CORE_SOURCES} ${RUMBLE_UI_SOURCES})
    target_include_directories(TechnoRumble PRIVATE Source)
    target_compile_definitions(TechnoRumble PUBLIC ${RUMBLE_DEFINITIONS})
    target_link_libraries(TechnoRumble
        PRIVATE
            ${RUMBLE_MODULES}
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    # Windows release builds also write debug symbols to a separate .pdb (never shipped
    # inside the plugin), so crash dumps from hosts can be turned into readable stacks.
    if(MSVC)
        foreach(target TechnoRumble TechnoRumble_VST3 TechnoRumble_Standalone)
            if(TARGET ${target})
                target_compile_options(${target} PRIVATE "$<$<CONFIG:Release>:/Zi>")
                target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")
            endif()
        endforeach()
    endif()

    if(RUMBLE_BUILD_SCREENSHOT)
        juce_add_console_app(TechnoRumbleScreenshot PRODUCT_NAME "TechnoRumbleScreenshot")
        target_sources(TechnoRumbleScreenshot PRIVATE tools/screenshot_main.cpp
            ${RUMBLE_DSP_SOURCES} ${RUMBLE_PLUGIN_CORE_SOURCES} ${RUMBLE_UI_SOURCES})
        target_include_directories(TechnoRumbleScreenshot PRIVATE Source)
        set(RUMBLE_SHOT_DEFINITIONS ${RUMBLE_DEFINITIONS})
        list(REMOVE_ITEM RUMBLE_SHOT_DEFINITIONS JUCE_MODAL_LOOPS_PERMITTED=0)
        target_compile_definitions(TechnoRumbleScreenshot PRIVATE ${RUMBLE_SHOT_DEFINITIONS}
            JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="TechnoRumble")
        target_link_libraries(TechnoRumbleScreenshot PRIVATE ${RUMBLE_MODULES} juce::juce_recommended_config_flags)
    endif()
endif()

# ------------------------------------------------------------------------------
# Unit tests (Catch2): DSP modules, randomiser rules, state save / load
if(RUMBLE_BUILD_TESTS)
    if(CATCH2_DIR)
        add_subdirectory(${CATCH2_DIR} ${CMAKE_BINARY_DIR}/Catch2)
    else()
        FetchContent_Declare(Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG        v3.7.1
            GIT_SHALLOW    ON)
        FetchContent_MakeAvailable(Catch2)
    endif()

    enable_testing()
    juce_add_console_app(TechnoRumbleTests PRODUCT_NAME "TechnoRumbleTests")
    file(GLOB RUMBLE_TEST_SOURCES CONFIGURE_DEPENDS Tests/*.cpp)
    target_sources(TechnoRumbleTests PRIVATE ${RUMBLE_TEST_SOURCES} ${RUMBLE_DSP_SOURCES} ${RUMBLE_PLUGIN_CORE_SOURCES})
    target_include_directories(TechnoRumbleTests PRIVATE Source)
    target_compile_definitions(TechnoRumbleTests PRIVATE ${RUMBLE_DEFINITIONS} RUMBLE_HEADLESS=1 JucePlugin_Name="TechnoRumble")
    target_link_libraries(TechnoRumbleTests PRIVATE ${RUMBLE_MODULES} Catch2::Catch2WithMain juce::juce_recommended_config_flags)
    add_test(NAME TechnoRumbleTests COMMAND TechnoRumbleTests)
endif()
