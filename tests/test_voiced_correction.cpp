#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "voiced_correction.h"
#include <cmath>
#include <limits>

TEST_CASE("Correction returns to neutral on unvoiced frames", "[voicing][regression]")
{
    voiced_correction correction;
    REQUIRE(correction.update(3.0f, true, 0.005f) == Catch::Approx(3.0f));
    REQUIRE(correction.update(-9.0f, false, 0.005f) == Catch::Approx(2.25f));
    REQUIRE(correction.update(99.0f, false, 0.015f) == Catch::Approx(0.0f).margin(0.00001f));
    REQUIRE(correction.update(99.0f, false, 0.1f) == 0.0f);
    REQUIRE(correction.update(-2.0f, true, 0.005f) == Catch::Approx(-2.0f));
    correction.reset();
    REQUIRE(correction.update(5.0f, false, 0.01f) == 0.0f);
}

TEST_CASE("Correction fades consistently across detector frame durations", "[voicing][regression]")
{
    for (float frame : {0.0005f, 0.001f, 0.005f, 0.01f})
    {
        CAPTURE(frame);
        voiced_correction correction;
        const int steps = static_cast<int>(std::round(0.01f / frame));
        float result = 0.0f;
        for (int i = 0; i < steps; ++i)
            result = correction.update(-4.0f, true, frame);
        REQUIRE(result == Catch::Approx(-4.0f).margin(0.0001f));
        for (int i = 0; i < steps; ++i)
            result = correction.update(100.0f, false, frame);
        REQUIRE(result == Catch::Approx(-2.0f).margin(0.0001f));
        for (int i = 0; i < steps; ++i)
            result = correction.update(100.0f, false, frame);
        REQUIRE(result == Catch::Approx(0.0f).margin(0.0001f));
    }
}

TEST_CASE("Invalid correction data cannot contaminate the fade", "[voicing][regression]")
{
    voiced_correction correction;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(correction.update(2.0f, true, 0.005f) == Catch::Approx(2.0f));
    REQUIRE(correction.update(nan, true, 0.01f) == Catch::Approx(1.0f));
    REQUIRE(correction.update(9.0f, true, nan) == Catch::Approx(1.0f));
    REQUIRE(correction.update(9.0f, true, -1.0f) == Catch::Approx(1.0f));
    REQUIRE(correction.update(9.0f, true, 0.0f) == Catch::Approx(1.0f));
    REQUIRE(correction.update(0.0f, false, 0.02f) == 0.0f);
}
