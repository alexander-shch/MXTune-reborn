#include <catch2/catch_test_macros.hpp>
#include "parameter_updates.h"
#include "auto_tune.h"
#include <cmath>
#include <thread>

TEST_CASE("Parameter notifications coalesce and survive concurrent publication", "[threading][parameters]")
{
    parameter_updates updates;
    updates.publish(0);
    updates.publish(63);
    updates.publish(0);
    updates.publish(64);
    REQUIRE(updates.take() == (std::uint64_t{1} | (std::uint64_t{1} << 63)));
    REQUIRE(updates.take() == 0);

    // The host publishes values, while only the processing thread touches DSP.
    std::atomic<float> amount {0.5f};
    std::atomic<bool> done {false};
    auto_tune tune;
    int notes[12];
    for (auto& note : notes) note = 1;
    tune.set_note(notes);
    std::thread host([&]
    {
        for (int i = 0; i < 100000; ++i)
        {
            amount.store((i % 100) / 100.0f, std::memory_order_relaxed);
            updates.publish(0);
        }
        done.store(true, std::memory_order_release);
    });
    float result = 0.0f;
    while (!done.load(std::memory_order_acquire))
    {
        if (updates.take() & 1) tune.set_amount(amount.load(std::memory_order_relaxed));
        result = tune.tune(result * 0.0f + 0.25f);
    }
    host.join();
    if (updates.take() & 1) tune.set_amount(amount.load(std::memory_order_relaxed));
    REQUIRE(std::isfinite(tune.tune(result)));
}
