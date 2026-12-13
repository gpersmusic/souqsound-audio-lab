# SouqSound plugins: shared real-time DSP (no JUCE dependency) and the JUCE plugins.
#   cmake -B build                       -> DSP library + test tool only
#   cmake -B build -DSOUQ_PLUGINS=ON     -> also the plugins (downloads JUCE)
cmake_minimum_required(VERSION 3.22)
project(SouqSoundPlugins VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

option(SOUQ_PLUGINS "Build the JUCE plugins" OFF)

add_subdirectory(dsp)

add_executable(souq_dsp_cli tools/souq_dsp_cli.cpp)
target_link_libraries(souq_dsp_cli PRIVATE souq_dsp)

if(SOUQ_PLUGINS)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
    if(APPLE)
        set(SOUQ_FORMATS VST3 AU Standalone)
    else()
        set(SOUQ_FORMATS VST3 Standalone)
    endif()
    # licences: the server's public modulus and the site the plugins sign in to
    set(SOUQ_SITE_URL "https://souqsoundlab.com" CACHE STRING "Site the plugins sign in to")
    set(SOUQ_LICENSE_MODULUS "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/common/license_public_key.txt")
        file(READ "${CMAKE_CURRENT_SOURCE_DIR}/common/license_public_key.txt" SOUQ_LICENSE_MODULUS)
        string(STRIP "${SOUQ_LICENSE_MODULUS}" SOUQ_LICENSE_MODULUS)
    endif()
    if(SOUQ_LICENSE_MODULUS STREQUAL "")
        message(WARNING "No common/license_public_key.txt: development build, licences are not checked")
    endif()
    configure_file(common/souq_license_config.h.in "${CMAKE_BINARY_DIR}/generated/souq_license_config.h" @ONLY)
    juce_add_console_app(souq_license_check PRODUCT_NAME "souq_license_check")
    target_sources(souq_license_check PRIVATE tools/souq_license_check.cpp)
    target_include_directories(souq_license_check PRIVATE common "${CMAKE_BINARY_DIR}/generated")
    target_compile_definitions(souq_license_check PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(souq_license_check PRIVATE juce::juce_core juce::juce_cryptography juce::juce_events
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    add_subdirectory(master)
    add_subdirectory(mixdoctor)
    add_subdirectory(room)
    add_subdirectory(vocalstyles)
    add_subdirectory(keys)
    add_subdirectory(beats)
    add_subdirectory(strings)
    add_subdirectory(chop)
    add_subdirectory(synth)
    add_subdirectory(pads)
endif()
