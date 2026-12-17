add_library(dd_engine STATIC
    Version.h Version.cpp
    DspMath.h DspMath.cpp Rng.h Oscillator.h Oscillator.cpp Mixer.h
    VoiceAllocator.h VoiceAllocator.cpp
    Envelope.h Envelope.cpp
    Sync.h Sync.cpp Lfo.h Lfo.cpp
    RandomWalk.h Drift.h Drift.cpp RandomSource.h RandomSource.cpp
    ModIds.h ModMatrix.h ModMatrix.cpp
    MidiSources.h MidiSources.cpp
    EngineParams.h Engine.h Engine.cpp
    fx/SvFilter.h fx/SvFilter.cpp fx/FilterBlock.h fx/FilterBlock.cpp
    fx/Saturator.h fx/Saturator.cpp fx/Resonator.h fx/Resonator.cpp
    fx/Bitcrush.h fx/Bitcrush.cpp fx/TextureBlock.h fx/TextureBlock.cpp
    fx/TapeDelay.h fx/TapeDelay.cpp fx/DelayBlock.h fx/DelayBlock.cpp
    fx/PrimeTable.h fx/PrimeTable.cpp fx/FdnTank.h fx/FdnTank.cpp fx/FdnReverb.h fx/FdnReverb.cpp
    fx/PitchShifter.h fx/PitchShifter.cpp fx/ShimmerReverb.h fx/ShimmerReverb.cpp
    fx/SpaceBlock.h fx/SpaceBlock.cpp
    fx/Limiter.h fx/OutputStage.h fx/OutputStage.cpp fx/FxChain.h fx/FxChain.cpp)
target_include_directories(dd_engine PUBLIC ${PROJECT_SOURCE_DIR})
target_compile_features(dd_engine PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(dd_engine PRIVATE /W4 /permissive-)
endif()
