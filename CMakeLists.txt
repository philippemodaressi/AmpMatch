cmake_minimum_required(VERSION 3.22)
project(AmpMatch VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

# Hämtar JUCE automatiskt första gången du konfigurerar (kräver internet + git).
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(AmpMatch
    COMPANY_NAME              "Hemmabygge"
    PLUGIN_MANUFACTURER_CODE  Hmby
    PLUGIN_CODE               Ampm
    FORMATS                   VST3 AU Standalone
    PRODUCT_NAME              "Amp Match"
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD   FALSE
    VST3_CATEGORIES           Fx Distortion
    AU_MAIN_TYPE              kAudioUnitType_Effect)

target_sources(AmpMatch PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(AmpMatch PRIVATE Source)
if(MSVC)
    target_compile_options(AmpMatch PRIVATE /utf-8)
endif()

target_compile_definitions(AmpMatch PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(AmpMatch
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Fristående test av DSP-kärnan (ingen JUCE behövs)
option(AMPMATCH_TESTS "Bygg offline-testet" OFF)
if(AMPMATCH_TESTS)
    add_executable(match_test tests/match_test.cpp)
    target_include_directories(match_test PRIVATE Source)
endif()
