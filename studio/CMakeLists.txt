# SouqSound Studio: the free SouqSound DAW.
#   cmake -S studio -B studio/build -DCMAKE_BUILD_TYPE=Release
#   cmake --build studio/build --parallel
#
# Built on Tracktion Engine (audio and MIDI tracks, recording, plugin hosting, mixing,
# rendering) and JUCE. The ten SouqSound plugins are compiled into the application from
# plugins/, so they need no separate install; third-party VST3 (and AU on macOS) can be
# added too.
cmake_minimum_required(VERSION 3.22)
project(SouqSoundStudio VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(SOUQ_CHECK_LICENCES "Check SouqSound plugin licences (off: development build)" ON)
option(SOUQ_STUDIO_TESTS "Build the headless test runner" ON)

include(FetchContent)
# JUCE 9 (same licence terms as JUCE 8): the Tracktion Engine below needs it. The
# plugins' sources, compiled into the studio, build with it unchanged.
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.7
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Tracktion Engine, as JUCE modules (its own JUCE submodule is not used).
# Dual GPL3 / commercial licence: SouqSound uses the commercial licence.
# Pinned to a develop commit of 3 Dec 2026 (3.5.0, built on JUCE 9): the last release,
# v3.2.0 (May 2025), does not build with current JUCE.
FetchContent_Declare(tracktion_engine
    GIT_REPOSITORY https://github.com/Tracktion/tracktion_engine.git
    GIT_TAG a0d03c5d7f2c6c24c7c25f6e8ead39e7cccf2d99
    GIT_SUBMODULES ""
    SOURCE_SUBDIR do-not-add)
FetchContent_MakeAvailable(tracktion_engine)
juce_add_modules(ALIAS_NAMESPACE tracktion
    ${tracktion_engine_SOURCE_DIR}/modules/tracktion_core
    ${tracktion_engine_SOURCE_DIR}/modules/tracktion_graph
    ${tracktion_engine_SOURCE_DIR}/modules/tracktion_engine)

set(SOUQ_PLUGINS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../plugins)
add_subdirectory(${SOUQ_PLUGINS_DIR}/dsp ${CMAKE_BINARY_DIR}/souq_dsp)

# licences: same public key and site as the plugins
set(SOUQ_SITE_URL "https://souqsoundlab.com" CACHE STRING "Site the studio signs in to")
set(SOUQ_LICENSE_MODULUS "")
if(SOUQ_CHECK_LICENCES AND EXISTS "${SOUQ_PLUGINS_DIR}/common/license_public_key.txt")
    file(READ "${SOUQ_PLUGINS_DIR}/common/license_public_key.txt" SOUQ_LICENSE_MODULUS)
    string(STRIP "${SOUQ_LICENSE_MODULUS}" SOUQ_LICENSE_MODULUS)
endif()
if(SOUQ_LICENSE_MODULUS STREQUAL "")
    message(STATUS "SouqSound Studio: development build, plugin licences are not checked")
endif()
configure_file(${SOUQ_PLUGINS_DIR}/common/souq_license_config.h.in
    "${CMAKE_BINARY_DIR}/generated/souq_license_config.h" @ONLY)

# The SouqSound plugins' sources. Each defines createPluginFilter(); it is renamed per
# plugin so that all ten live in one program (see src/SouqPlugins.cpp).
set(SOUQ_EMBEDDED_PLUGINS master mixdoctor room vocalstyles keys beats strings chop synth pads)
set(SOUQ_PLUGIN_SOURCES)
foreach(P ${SOUQ_EMBEDDED_PLUGINS})
    foreach(F PluginProcessor.cpp PluginEditor.cpp)
        set(SRC ${SOUQ_PLUGINS_DIR}/${P}/src/${F})
        list(APPEND SOUQ_PLUGIN_SOURCES ${SRC})
        set_source_files_properties(${SRC} PROPERTIES
            COMPILE_DEFINITIONS "createPluginFilter=souqCreate_${P}")
    endforeach()
endforeach()

# Everything except main(): shared by the application and the test runner
add_library(souq_studio_core STATIC
    src/SouqPlugins.cpp
    src/StudioEngine.cpp
    ${SOUQ_PLUGIN_SOURCES})
target_include_directories(souq_studio_core PUBLIC
    src
    ${SOUQ_PLUGINS_DIR}/common
    ${CMAKE_BINARY_DIR}/generated)
target_compile_definitions(souq_studio_core PUBLIC
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=1
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="SouqSound Studio"
    JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)
target_link_libraries(souq_studio_core
    PUBLIC
        souq_dsp
        tracktion::tracktion_core
        tracktion::tracktion_graph
        tracktion::tracktion_engine
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_dsp
        juce::juce_recommended_config_flags)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(souq_studio_core PUBLIC atomic)
endif()
if(APPLE)
    target_compile_options(souq_studio_core PUBLIC -fno-aligned-allocation)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU")
    target_compile_options(souq_studio_core PUBLIC -Wno-unknown-pragmas)
endif()

juce_add_gui_app(SouqSoundStudio
    PRODUCT_NAME "SouqSound Studio"
    COMPANY_NAME "SouqSound"
    BUNDLE_ID "com.souqsound.studio"
    VERSION ${PROJECT_VERSION}
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SouqSound Studio enregistre votre voix et vos instruments."
    PLUGINHOST_AU TRUE)
target_sources(SouqSoundStudio PRIVATE
    src/Main.cpp
    src/MainComponent.cpp
    src/TrackViews.cpp)
target_link_libraries(SouqSoundStudio PRIVATE
    souq_studio_core
    juce::juce_recommended_warning_flags)

if(SOUQ_STUDIO_TESTS)
    juce_add_console_app(souq_studio_tests PRODUCT_NAME "souq_studio_tests")
    target_sources(souq_studio_tests PRIVATE tests/StudioTests.cpp)
    target_link_libraries(souq_studio_tests PRIVATE souq_studio_core)
endif()
