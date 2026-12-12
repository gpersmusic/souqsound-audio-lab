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
    add_subdirectory(master)
    add_subdirectory(mixdoctor)
    add_subdirectory(room)
    add_subdirectory(vocalstyles)
endif()
