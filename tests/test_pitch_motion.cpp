#include "pitch_motion.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <limits>

namespace
{
struct SnapToZero { float tune(float) { return 0.0f; } };
struct Identity { float tune(float pitch) { return pitch; } };

double outputAmplitude(float drift, float vibrato, double frequency, bool snap)
{
    pitch_motion motion;
    SnapToZero snapper;
    Identity identity;
    constexpr double pi = 3.14159265358979323846;
    constexpr float dt = 0.005f;
    double sine = 0, cosine = 0;
    for (int i = 0; i < 1600; ++i)
    {
        const double phase = 2 * pi * frequency * i * dt;
        const float input = static_cast<float>(std::sin(phase));
        const float correction = snap ? motion.correction(input, dt, snapper, drift, vibrato)
                                      : motion.correction(input, dt, identity, drift, vibrato);
        if (i >= 800)
        {
            sine += (input + correction) * std::sin(phase);
            cosine += (input + correction) * std::cos(phase);
        }
    }
    return 2.0 * std::hypot(sine, cosine) / 800.0;
}
}

TEST_CASE("Pitch motion preserves legacy correction at zero settings", "[pitch-motion]")
{
    pitch_motion motion;
    SnapToZero tuner;
    for (float pitch : {-3.5f, 0.25f, 7.0f})
        REQUIRE(motion.correction(pitch, 0.005f, tuner, 0.0f, 0.0f) == Catch::Approx(-pitch));
    REQUIRE(motion.correction(std::numeric_limits<float>::quiet_NaN(), 0.005f, tuner, 1, 1) == 0.0f);
}

TEST_CASE("Pitch motion controls separate modulation and slow drift", "[pitch-motion]")
{
    REQUIRE(outputAmplitude(0, 0, 6, true) < 0.01);
    REQUIRE(outputAmplitude(0, 1, 6, true) > 0.7);
    REQUIRE(outputAmplitude(0, 1, 0.75, false) == Catch::Approx(1.0).margin(0.02));
    REQUIRE(outputAmplitude(1, 1, 0.75, false) < 0.8);
    REQUIRE(outputAmplitude(1, 1, 6, false) > 0.65);
}

TEST_CASE("Pitch motion resets after unvoiced gaps", "[pitch-motion]")
{
    pitch_motion motion;
    Identity tuner;
    motion.correction(0, 0.01f, tuner, 1, 1);
    motion.correction(2, 0.01f, tuner, 1, 1);
    motion.unvoiced(0.11f);
    REQUIRE(motion.correction(8, 0.01f, tuner, 1, 1) == Catch::Approx(0.0f));
    REQUIRE(std::isfinite(motion.correction(8, 0, tuner, -2, 4)));
}
