#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "auto_tune.h"
#include <cmath>

// All 12 semitones in scale, none flagged for snapping (value 0 = in scale but no snap)
static int no_snap[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

// C major: C D E F G A B (snapping enabled on each note)
static int c_major[12] = {1, -1, 1, -1, 1, 1, -1, 1, -1, 1, -1, 1};

TEST_CASE("auto_tune passthrough when no snapping active", "[auto_tune]") {
    auto_tune at;
    at.set_note(no_snap);
    // With lowersnap/uppersnap both 0, pitch passes through unchanged
    REQUIRE(at.tune( 0.0f) == Catch::Approx( 0.0f).margin(0.001f));
    REQUIRE(at.tune( 5.0f) == Catch::Approx( 5.0f).margin(0.001f));
    REQUIRE(at.tune(-12.0f) == Catch::Approx(-12.0f).margin(0.001f));
}

TEST_CASE("auto_tune shift adds semitones to output", "[auto_tune]") {
    auto_tune at;
    at.set_note(no_snap);
    at.set_shift(1.0f);
    REQUIRE(at.tune(0.0f) == Catch::Approx(1.0f).margin(0.001f));
    REQUIRE(at.tune(5.0f) == Catch::Approx(6.0f).margin(0.001f));
}

TEST_CASE("auto_tune negative shift", "[auto_tune]") {
    auto_tune at;
    at.set_note(no_snap);
    at.set_shift(-2.0f);
    REQUIRE(at.tune(5.0f) == Catch::Approx(3.0f).margin(0.001f));
}

TEST_CASE("auto_tune pull=1 locks output to fixed pitch", "[auto_tune]") {
    auto_tune at;
    at.set_note(no_snap);
    at.set_pull(1.0f);
    at.set_fixed(5.0f);
    REQUIRE(at.tune( 0.0f) == Catch::Approx(5.0f).margin(0.001f));
    REQUIRE(at.tune(-10.0f) == Catch::Approx(5.0f).margin(0.001f));
}

TEST_CASE("auto_tune output clamped at upper limit", "[auto_tune]") {
    auto_tune at;
    at.set_note(no_snap);
    at.set_shift(100.0f);
    REQUIRE(at.tune(0.0f) <= 24.0f);
}

TEST_CASE("auto_tune output clamped at lower limit", "[auto_tune]") {
    auto_tune at;
    at.set_note(no_snap);
    at.set_shift(-100.0f);
    REQUIRE(at.tune(0.0f) >= -48.0f);
}

TEST_CASE("auto_tune C stays on C in C major", "[auto_tune]") {
    auto_tune at;
    at.set_note(c_major);
    at.set_amount(1.0f);
    REQUIRE(at.tune(0.0f) == Catch::Approx(0.0f).margin(0.01f));
}

TEST_CASE("auto_tune D stays on D in C major", "[auto_tune]") {
    auto_tune at;
    at.set_note(c_major);
    at.set_amount(1.0f);
    REQUIRE(at.tune(2.0f) == Catch::Approx(2.0f).margin(0.01f));
}

TEST_CASE("auto_tune C# is pulled toward adjacent scale notes in C major", "[auto_tune]") {
    auto_tune at;
    at.set_note(c_major);
    at.set_amount(1.0f);
    // C# (1.0) is between C (0) and D (2); result must be between them
    float result = at.tune(1.0f);
    REQUIRE(result >= 0.0f);
    REQUIRE(result <= 2.0f);
}

TEST_CASE("auto_tune amount=0 disables correction - out-of-key note unchanged", "[auto_tune]") {
    auto_tune at;
    at.set_note(c_major);
    at.set_amount(0.0f);
    // C# is out of C major but amount=0 means no snapping applied
    REQUIRE(at.tune(1.0f) == Catch::Approx(1.0f).margin(0.01f));
}

TEST_CASE("auto_tune pull=0.5 blends input and fixed pitch", "[auto_tune]") {
    auto_tune at;
    at.set_note(no_snap);
    at.set_pull(0.5f);
    at.set_fixed(10.0f);
    // outpitch before correction = 0.5*0 + 0.5*10 = 5.0; no_snap → no further correction
    REQUIRE(at.tune(0.0f) == Catch::Approx(5.0f).margin(0.01f));
}

TEST_CASE("auto_tune all-negative scale falls back to chromatic", "[auto_tune]") {
    static int empty_scale[12] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    auto_tune at;
    at.set_note(empty_scale);
    at.set_amount(1.0f);
    // Chromatic fallback: every semitone is a valid target, C# lands on C#
    REQUIRE(at.tune(1.0f) == Catch::Approx(1.0f).margin(0.01f));
    REQUIRE(at.tune(0.0f) == Catch::Approx(0.0f).margin(0.01f));
}

TEST_CASE("auto_tune amount=1 pulls note toward nearest scale note", "[auto_tune]") {
    auto_tune at;
    at.set_note(c_major);
    at.set_amount(1.0f);
    // 0.1 semitones above C — closer to C than to D, so correction pulls it toward C (0)
    float result = at.tune(0.1f);
    REQUIRE(result >= 0.0f);       // not below C
    REQUIRE(result < 0.1f);        // pulled toward C, not left at input
}

TEST_CASE("Chromatic and major scales repeat across octaves", "[auto_tune][regression]")
{
    int chromatic[12], major[12];
    for (int root = 0; root < 12; ++root)
    {
        for (int i = 0; i < 12; ++i)
        {
            chromatic[i] = 1;
            const int degree = (i - root + 12) % 12;
            major[i] = (degree == 0 || degree == 2 || degree == 4 || degree == 5 ||
                        degree == 7 || degree == 9 || degree == 11) ? 1 : -1;
        }
        auto_tune tune;
        tune.set_smooth(0.0f);
        tune.set_amount(1.0f);
        for (auto* scale : {chromatic, major})
        {
            tune.set_note(scale);
            for (int pitch = -24; pitch <= 9; ++pitch)
            {
                CAPTURE(root, pitch);
                const float result = tune.tune(pitch + 0.13f);
                const float octave = tune.tune(pitch + 12.13f);
                REQUIRE(std::isfinite(result));
                REQUIRE(octave == Catch::Approx(result + 12.0f).margin(0.002f));
                const int nearest = static_cast<int>(std::round(result));
                REQUIRE(result == Catch::Approx(static_cast<float>(nearest)).margin(0.01f));
                REQUIRE(scale[(nearest % 12 + 12) % 12] > 0);
            }
        }
    }
}

TEST_CASE("Zero correction amount preserves fractional pitches across octaves", "[auto_tune][regression]")
{
    int scale[12] = {1, -1, 1, -1, 1, 1, -1, 1, -1, 1, -1, 1};
    auto_tune tune;
    tune.set_note(scale);
    tune.set_amount(0.0f);
    for (int i = -30; i <= 23; ++i)
    {
        const float input = i + 0.37f;
        CAPTURE(input);
        REQUIRE(tune.tune(input) == Catch::Approx(input).margin(0.001f));
    }
}
