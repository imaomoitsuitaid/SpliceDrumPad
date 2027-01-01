cmake_minimum_required(VERSION 3.22)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" UT_VERSION)
string(STRIP "${UT_VERSION}" UT_VERSION)
project(UtauTrack VERSION ${UT_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(UtauTrack
    COMPANY_NAME "SFTune"
    PRODUCT_NAME "UTAU Track"
    PLUGIN_MANUFACTURER_CODE Sftn
    PLUGIN_CODE Utrk
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument
    FORMATS VST3)
target_sources(UtauTrack PRIVATE Source/Lyrics.cpp Source/ReaperTrack.cpp Source/Singer.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp HotReload/HotReloadCore.cpp)
target_compile_definitions(UtauTrack PUBLIC UT_VERSION_STRING="${UT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
if(MSVC)
    target_compile_options(UtauTrack PUBLIC /utf-8)
endif()
option(UT_MINIMAL_X11 "Linux build without ALSA and optional X11 extensions" OFF)
if(UT_MINIMAL_X11)
    target_compile_definitions(UtauTrack PUBLIC JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XSHM=0 JUCE_USE_XRENDER=0 JUCE_ALSA=0 JUCE_JACK=0)
endif()
target_link_libraries(UtauTrack
    PRIVATE juce::juce_audio_utils juce_vst3_headers
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# What is shipped: a shell that the DAW loads, with the plug-in as an exchangeable file next to it
include(HotReload/HotReload.cmake)
hot_reload_bundle(UtauTrack "UTAU Track" ${UT_VERSION})

option(UT_BUILD_TESTS "Build the test program" OFF)
if(UT_BUILD_TESTS)
    target_compile_definitions(UtauTrack PUBLIC JUCE_MODAL_LOOPS_PERMITTED=1)
    juce_add_console_app(PluginTest PRODUCT_NAME "PluginTest")
    target_sources(PluginTest PRIVATE Tests/PluginTest.cpp)
    target_include_directories(PluginTest PRIVATE Source $<TARGET_PROPERTY:UtauTrack,INCLUDE_DIRECTORIES>)
    target_compile_definitions(PluginTest PRIVATE $<TARGET_PROPERTY:UtauTrack,COMPILE_DEFINITIONS>)
    target_link_libraries(PluginTest PRIVATE UtauTrack)
endif()
