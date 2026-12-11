add_executable(dd_tests
    test_Smoke.cpp test_Rng.cpp test_Oscillator.cpp test_VoiceAllocator.cpp test_Envelope.cpp
    test_Sync.cpp test_Lfo.cpp test_ModMatrix.cpp
    test_Drift.cpp test_RandomSource.cpp test_MidiSources.cpp test_Filter.cpp test_Texture.cpp test_Delay.cpp
    test_Reverb.cpp test_Shimmer.cpp test_FxChain.cpp test_Engine.cpp TestUtil.h)
target_link_libraries(dd_tests PRIVATE dd_engine Catch2::Catch2WithMain)
include(Catch)
catch_discover_tests(dd_tests)
