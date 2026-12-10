#include <catch2/catch_test_macros.hpp>
#include <string>

#include "engine/Version.h"

TEST_CASE("version string is not empty") {
    REQUIRE(std::string(dd::versionString()) == "0.1.0");
}
