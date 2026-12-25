cmake_minimum_required(VERSION 3.22)

project(TheCapture VERSION 0.1.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.12
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(TheCapture
    COMPANY_NAME "Umberfield Audio"
    PLUGIN_MANUFACTURER_CODE uFx1
    PLUGIN_CODE Capt
    FORMATS VST3 Standalone AU
    PRODUCT_NAME "TheCapture"
    BUNDLE_ID com.ufxaudio.thecapture
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "TheCapture needs your audio input to process it."
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Analyzer
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/icons/icon-small.png")

# JUCE has just made an .ico or .icns from the PNGs. Use the hand-drawn ones instead: they have a simpler drawing for the
# smallest sizes.
get_target_property(APP_ICON_FILE TheCapture JUCE_ICON_FILE)
if(APP_ICON_FILE)
    get_filename_component(APP_ICON_EXT "${APP_ICON_FILE}" EXT)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/icons/icon${APP_ICON_EXT}" "${APP_ICON_FILE}" COPYONLY)
endif()

target_sources(TheCapture PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/Look.h
    Source/dsp/CaptureDsp.h)

target_compile_definitions(TheCapture PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(TheCapture
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Optional ASIO driver support (Windows). Steinberg's ASIO SDK is not bundled: download it from Steinberg,
# and put its "common" folder inside this repo (for example copy asiosdk from TheWorkshop). If it is
# not found the app still builds and uses the normal Windows audio drivers. Check the SDK's licence
# terms (GPLv3 or Steinberg proprietary) before sharing a build with ASIO inside.
if(WIN32)
    # Low-latency option that needs no extra SDK or driver: shows up in Settings as
    # "Windows Audio (Exclusive Mode)".
    target_compile_definitions(TheCapture PUBLIC JUCE_WASAPI_EXCLUSIVE=1)

    # Find iasiodrv.h anywhere in the repo (any SDK folder layout), ignoring build output.
    file(GLOB_RECURSE TC_ASIO_HDR "${CMAKE_CURRENT_SOURCE_DIR}/*iasiodrv.h")
    list(FILTER TC_ASIO_HDR EXCLUDE REGEX "/build/")
    if(TC_ASIO_HDR)
        list(GET TC_ASIO_HDR 0 TC_ASIO_FIRST)
        get_filename_component(TC_ASIO_DIR "${TC_ASIO_FIRST}" DIRECTORY)
        message(STATUS "ASIO enabled, SDK headers in ${TC_ASIO_DIR}")

        # JUCE's ASIO code was written for the old SDK, where ASIOInt32 was 'long'. The new open-source SDK
        # declares it as int32_t. Both are 32 bits on Windows (same layout), but C++ treats the pointer types
        # as different. We patch a COPY of the SDK headers in the build folder (the repo is not modified).
        set(TC_ASIO_PATCHED "${CMAKE_BINARY_DIR}/asio_patched")
        file(REMOVE_RECURSE "${TC_ASIO_PATCHED}")
        file(MAKE_DIRECTORY "${TC_ASIO_PATCHED}")
        # Copy ONLY the SDK's header files (never the whole folder: it may be the repo root).
        file(GLOB TC_ASIO_COPY
            "${TC_ASIO_DIR}/asio*.h"
            "${TC_ASIO_DIR}/iasiodrv.h"
            "${TC_ASIO_DIR}/combase.h"
            "${TC_ASIO_DIR}/wxdebug.h")
        file(COPY ${TC_ASIO_COPY} DESTINATION "${TC_ASIO_PATCHED}")
        if(EXISTS "${TC_ASIO_PATCHED}/asio.h")
            file(READ "${TC_ASIO_PATCHED}/asio.h" TC_ASIO_TEXT)
            string(REPLACE "typedef int32_t ASIOInt32;"   "typedef long ASIOInt32;"           TC_ASIO_TEXT "${TC_ASIO_TEXT}")
            string(REPLACE "typedef uint32_t ASIOUInt32;" "typedef unsigned long ASIOUInt32;" TC_ASIO_TEXT "${TC_ASIO_TEXT}")
            file(WRITE "${TC_ASIO_PATCHED}/asio.h" "${TC_ASIO_TEXT}")
            message(STATUS "ASIO headers patched for JUCE (long-based types)")
        endif()

        target_compile_definitions(TheCapture PUBLIC JUCE_ASIO=1 IEEE754_64FLOAT=1 NATIVE_INT64=0)
        target_include_directories(TheCapture PUBLIC "${TC_ASIO_PATCHED}")
    else()
        message(STATUS "ASIO SDK not found - building without ASIO")
    endif()
endif()

# JUCE-free test of the measurement maths (no framework needed)
enable_testing()
add_executable(CaptureTest tests/CaptureTest.cpp)
target_include_directories(CaptureTest PRIVATE Source/dsp)
add_test(NAME CaptureTest COMMAND CaptureTest)
