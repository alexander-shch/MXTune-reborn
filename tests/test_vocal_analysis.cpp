#include "vocal_analysis.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <limits>

TEST_CASE("Vibrato analysis estimates rate and depth after removing drift", "[analysis][vibrato]")
{
    std::vector<vocal_analysis::pitch_frame> frames;
    constexpr double pi = 3.14159265358979323846;
    for (int i = 0; i < 150; ++i)
    {
        const double t = 20.0 + i * 0.01;
        frames.push_back({t, static_cast<float>(-5.0 + 0.3 * (t - 20.0)
            + 0.35 * std::sin(2 * pi * 5.5 * (t - 20.0))), 0.98f});
    }
    const auto estimate = vocal_analysis::estimate_vibrato(frames);
    REQUIRE(estimate.rate_hz == Catch::Approx(5.5f).margin(0.06f));
    REQUIRE(estimate.depth_semitones == Catch::Approx(0.35f).margin(0.02f));
    REQUIRE(estimate.confidence > 0.95f);
}

TEST_CASE("Vibrato analysis rejects short flat unvoiced and invalid contours", "[analysis][vibrato]")
{
    std::vector<vocal_analysis::pitch_frame> frames;
    REQUIRE(vocal_analysis::estimate_vibrato(frames).rate_hz == 0.0f);
    for (int i = 0; i < 100; ++i)
        frames.push_back({i * 0.01, i * 0.01f, 0.95f});
    REQUIRE(vocal_analysis::estimate_vibrato(frames).rate_hz == 0.0f);
    for (auto& f : frames) f.confidence = 0.1f;
    frames.push_back({2, std::numeric_limits<float>::quiet_NaN(), 1});
    frames.push_back({std::numeric_limits<double>::infinity(), 1, 1});
    REQUIRE(vocal_analysis::estimate_vibrato(frames).rate_hz == 0.0f);
}

TEST_CASE("Transient analysis finds distinct attacks and ignores silence", "[analysis][transient]")
{
    constexpr int rate = 48000;
    std::vector<float> audio(rate, 0.0f);
    constexpr double pi = 3.14159265358979323846;
    for (int start : {rate / 10, rate / 2, 4 * rate / 5})
        for (int i = 0; i < rate / 20; ++i)
            audio[start + i] = 0.4f * std::sin(2 * pi * 440 * i / rate);
    const auto attacks = vocal_analysis::detect_transients(audio.data(), audio.size(), rate);
    REQUIRE(attacks.size() == 3);
    REQUIRE(attacks[0] == Catch::Approx(0.1).margin(0.01));
    REQUIRE(attacks[1] == Catch::Approx(0.5).margin(0.01));
    REQUIRE(attacks[2] == Catch::Approx(0.8).margin(0.01));
    REQUIRE(vocal_analysis::detect_transients(nullptr, 100, rate).empty());
    REQUIRE(vocal_analysis::detect_transients(audio.data(), audio.size(), 0).empty());
}
