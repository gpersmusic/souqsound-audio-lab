add_library(souq_dsp STATIC
    src/beats.cpp
    src/biquad.cpp
    src/chop.cpp
    src/compressor.cpp
    src/correction_chain.cpp
    src/fft.cpp
    src/keys.cpp
    src/limiter.cpp
    src/loudness.cpp
    src/maqam.cpp
    src/master_chain.cpp
    src/pads.cpp
    src/room_correction.cpp
    src/mix_analysis.cpp
    src/stereo.cpp
    src/strings.cpp
    src/synth_engine.cpp
    src/truepeak.cpp
    src/vocal.cpp)
target_include_directories(souq_dsp PUBLIC include)
target_compile_features(souq_dsp PUBLIC cxx_std_17)
set_target_properties(souq_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(souq_dsp PRIVATE /W4)
else()
    target_compile_options(souq_dsp PRIVATE -Wall -Wextra)
endif()
