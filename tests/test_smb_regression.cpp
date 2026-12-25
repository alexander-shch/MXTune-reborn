#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "pitch_shifter_smb.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace {
constexpr double pi = 3.14159265358979323846;

std::vector<float> render(float difference, double frequency, int rate, int count)
{
    pitch_shifter_smb shifter(rate);
    shifter.update_shifter_variables(0.0f, difference);
    std::vector<float> result;
    result.reserve(count);
    for (int i = 0; i < count; ++i)
        result.push_back(shifter.shifter(0.35f * std::sin(2 * pi * frequency * i / rate)));
    return result;
}

double tone_energy(const std::vector<float>& signal, double frequency, int rate)
{
    double real = 0, imaginary = 0;
    for (std::size_t i = 4096; i < signal.size(); ++i)
    {
        const double phase = 2 * pi * frequency * i / rate;
        real += signal[i] * std::cos(phase);
        imaginary += signal[i] * std::sin(phase);
    }
    return real * real + imaginary * imaginary;
}
}

TEST_CASE("SMB clamps extreme and non-finite pitch ratios", "[smb][regression]")
{
    for (float sign : {-1.0f, 1.0f})
    {
        const auto boundary = render(sign * 12.0f, 440, 44100, 8192);
        const auto extreme = render(sign * 48.0f, 440, 44100, 8192);
        REQUIRE(extreme == boundary);
    }
    const auto unity = render(0.0f, 440, 44100, 8192);
    REQUIRE(render(std::numeric_limits<float>::quiet_NaN(), 440, 44100, 8192) == unity);
    REQUIRE(render(std::numeric_limits<float>::infinity(), 440, 44100, 8192) == unity);
}

TEST_CASE("SMB moves sustained tones in the requested direction", "[smb][regression]")
{
    for (int rate : {44100, 48000, 96000})
    {
        CAPTURE(rate);
        for (float shift : {-12.0f, 12.0f})
        {
            CAPTURE(shift);
            const auto output = render(shift, 440, rate, 24576);
            REQUIRE(std::all_of(output.begin(), output.end(), [](float v) { return std::isfinite(v); }));
            const double shifted = 440 * std::pow(2.0, shift / 12.0);
            REQUIRE(tone_energy(output, shifted, rate) > 4 * tone_energy(output, 440, rate));
            REQUIRE(tone_energy(output, shifted, rate) > 1.0);
        }
    }
}
