// Standalone ThreadSanitizer check using the production handoff and DSP.
// MXTUNE_TEST_UNSAFE_BASELINE deliberately reproduces the old direct writes.
#include "auto_tune.h"
#include "parameter_updates.h"
#include <atomic>
#include <cstdio>
#include <thread>

int main()
{
    auto_tune tune;
    int notes[12];
    for (auto& note : notes) note = 1;
    tune.set_note(notes);
    parameter_updates updates;
    std::atomic<float> amount {1.0f};
    std::atomic<bool> start {false};
    std::atomic<bool> done {false};
    std::thread host([&]
    {
        while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
        for (int i = 0; i < 100000; ++i)
        {
#ifdef MXTUNE_TEST_UNSAFE_BASELINE
            tune.set_amount((i % 100) / 100.0f);
#else
            amount.store((i % 100) / 100.0f, std::memory_order_relaxed);
            updates.publish(0);
#endif
        }
        done.store(true, std::memory_order_release);
    });
    float sum = 0.0f;
    start.store(true, std::memory_order_release);
    for (int i = 0; i < 100000 || !done.load(std::memory_order_acquire); ++i)
    {
#ifndef MXTUNE_TEST_UNSAFE_BASELINE
        if (updates.take() & 1) tune.set_amount(amount.load(std::memory_order_relaxed));
#endif
        sum += tune.tune(0.25f);
    }
    host.join();
    std::printf("Completed handoff: %f\n", sum);
}
