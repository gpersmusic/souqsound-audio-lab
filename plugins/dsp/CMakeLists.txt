add_library(souq_dsp STATIC
    src/biquad.cpp
    src/compressor.cpp
    src/limiter.cpp
    src/loudness.cpp
    src/master_chain.cpp
    src/stereo.cpp
    src/truepeak.cpp)
target_include_directories(souq_dsp PUBLIC include)
target_compile_features(souq_dsp PUBLIC cxx_std_17)
set_target_properties(souq_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(souq_dsp PRIVATE /W4)
else()
    target_compile_options(souq_dsp PRIVATE -Wall -Wextra)
endif()
