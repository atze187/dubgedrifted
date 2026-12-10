add_executable(dd_tests
    test_Smoke.cpp)
target_link_libraries(dd_tests PRIVATE dd_engine Catch2::Catch2WithMain)
include(Catch)
catch_discover_tests(dd_tests)
