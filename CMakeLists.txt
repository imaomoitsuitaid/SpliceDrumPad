cmake_minimum_required(VERSION 3.22)

# The version comes from the VERSION file.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" SDP_VERSION_FILE)
string(STRIP "${SDP_VERSION_FILE}" SDP_VERSION_FILE)
set(SDP_VERSION "${SDP_VERSION_FILE}" CACHE STRING "Plugin version (major.minor.patch)")

# GitHub repository for "Update now", owner/repo. Empty = no update checks.
set(SDP_GITHUB_REPO "" CACHE STRING "owner/repo for update checks")

project(SpliceDrumPad VERSION ${SDP_VERSION} LANGUAGES C CXX)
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

juce_add_plugin(SpliceDrumPad
    COMPANY_NAME "SFTune"
    PRODUCT_NAME "Splice Drum Pad"
    PLUGIN_MANUFACTURER_CODE Sftn
    PLUGIN_CODE Sdpd
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Drum
    FORMATS VST3 Standalone)

target_sources(SpliceDrumPad PRIVATE Source/Model.cpp Source/Presets.cpp Source/Library.cpp Source/Engine.cpp Source/ReaperHost.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp
    Source/UpdateChecker.cpp HotReload/HotReloadCore.cpp)

target_compile_definitions(SpliceDrumPad PUBLIC
    SDP_GITHUB_REPO="${SDP_GITHUB_REPO}" SDP_VERSION_STRING="${SDP_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

option(SDP_MINIMAL_X11 "Linux build without ALSA and optional X11 extensions (CI / headless)" OFF)
if(SDP_MINIMAL_X11)
    target_compile_definitions(SpliceDrumPad PUBLIC
        JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XSHM=0 JUCE_USE_XRENDER=0 JUCE_ALSA=0 JUCE_JACK=0)
endif()

target_link_libraries(SpliceDrumPad
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_cryptography juce_vst3_headers
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(NOT SDP_BUILD_TESTS)
    target_link_libraries(SpliceDrumPad PUBLIC juce::juce_recommended_lto_flags)
endif()

# ---- What is shipped: the shell that the DAW loads, with the plug-in as an exchangeable file next to it ----
include(HotReload/HotReload.cmake)
hot_reload_bundle(SpliceDrumPad "Splice Drum Pad" ${SDP_VERSION})

# the bundle as built, exchanged while it plays; part of every Windows build
option(SDP_BUILD_HOTRELOAD_TEST "Build the test of the exchange without a restart" OFF)
if(SDP_BUILD_HOTRELOAD_TEST)
    juce_add_console_app(HotReloadTest PRODUCT_NAME "HotReloadTest")
    target_sources(HotReloadTest PRIVATE Tests/HotReloadTest.cpp)
    target_compile_definitions(HotReloadTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XSHM=0 JUCE_USE_XRENDER=0 JUCE_ALSA=0 JUCE_JACK=0)
    target_link_libraries(HotReloadTest PRIVATE juce::juce_audio_processors juce::juce_audio_formats PUBLIC juce::juce_recommended_config_flags)
endif()

# ---- tests; not needed for the plug-in ----
option(SDP_BUILD_TESTS "Build the test program" OFF)
if(SDP_BUILD_TESTS)
    target_compile_definitions(SpliceDrumPad PUBLIC JUCE_MODAL_LOOPS_PERMITTED=1)
    juce_add_console_app(PluginTest PRODUCT_NAME "PluginTest")
    target_sources(PluginTest PRIVATE Tests/PluginTest.cpp)
    target_include_directories(PluginTest PRIVATE Source $<TARGET_PROPERTY:SpliceDrumPad,INCLUDE_DIRECTORIES>)
    target_compile_definitions(PluginTest PRIVATE $<TARGET_PROPERTY:SpliceDrumPad,COMPILE_DEFINITIONS>)
    target_link_libraries(PluginTest PRIVATE SpliceDrumPad)
    if(MSVC)
        target_link_options(PluginTest PRIVATE /STACK:16777216)    # one long function with whole projects in it; the default is 1 MB
    endif()

    juce_add_console_app(HostTest PRODUCT_NAME "HostTest")
    target_sources(HostTest PRIVATE Tests/HostTest.cpp)
    target_compile_definitions(HostTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XSHM=0 JUCE_USE_XRENDER=0 JUCE_ALSA=0 JUCE_JACK=0)
    target_link_libraries(HostTest PRIVATE juce::juce_audio_processors PUBLIC juce::juce_recommended_config_flags)
endif()
