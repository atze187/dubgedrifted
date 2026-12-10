add_library(dd_engine STATIC
    Version.h Version.cpp
    DspMath.h DspMath.cpp Rng.h Oscillator.h Oscillator.cpp Mixer.h
    VoiceAllocator.h VoiceAllocator.cpp
    Envelope.h Envelope.cpp
    Sync.h Sync.cpp Lfo.h Lfo.cpp
    RandomWalk.h Drift.h Drift.cpp RandomSource.h RandomSource.cpp
    ModIds.h ModMatrix.h ModMatrix.cpp
    MidiSources.h MidiSources.cpp
    fx/SvFilter.h fx/SvFilter.cpp fx/FilterBlock.h fx/FilterBlock.cpp)
target_include_directories(dd_engine PUBLIC ${PROJECT_SOURCE_DIR})
target_compile_features(dd_engine PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(dd_engine PRIVATE /W4 /permissive-)
endif()
