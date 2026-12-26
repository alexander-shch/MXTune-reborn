#pragma once

#include <atomic>
#include <cstdint>

// Coalesces parameter notifications from any number of host threads. Values
// live in the host parameters; the consumer reads them after taking the mask.
class parameter_updates
{
public:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
                  "Lock-free parameter updates require 64-bit atomics");

    void publish(unsigned index) noexcept
    {
        if (index < 64)
            pending.fetch_or(std::uint64_t{1} << index, std::memory_order_release);
    }

    std::uint64_t take() noexcept { return pending.exchange(0, std::memory_order_acquire); }

private:
    std::atomic<std::uint64_t> pending {0};
};
