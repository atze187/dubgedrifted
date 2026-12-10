add_library(dd_engine STATIC
    Version.h Version.cpp)
target_include_directories(dd_engine PUBLIC ${PROJECT_SOURCE_DIR})
target_compile_features(dd_engine PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(dd_engine PRIVATE /W4 /permissive-)
endif()
