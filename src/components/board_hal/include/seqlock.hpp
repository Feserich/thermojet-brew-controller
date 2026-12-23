#pragma once

#include <atomic>
#include <cstring>
#include <type_traits>

#include "freertos/FreeRTOS.h"

// Snapshot with one writer (task or ISR) and any number of lock-free readers on both cores.
// The writer masks interrupts on its core for the short copy. Otherwise a higher-priority reader
// on the same core could preempt it mid-write and spin forever.
//
// The methods are always inlined: as a template they would otherwise be emitted as separate
// functions in flash, even when called from an ISR in IRAM.
template <typename T>
class Seqlock {
    static_assert(std::is_trivially_copyable_v<T>);

public:
    constexpr Seqlock() = default;
    Seqlock(const Seqlock &) = delete;
    Seqlock &operator=(const Seqlock &) = delete;

    [[gnu::always_inline]] inline void write(const T &value)
    {
        const UBaseType_t irq = portSET_INTERRUPT_MASK_FROM_ISR();
        const unsigned seq = seq_.load(std::memory_order_relaxed);
        seq_.store(seq + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        std::memcpy(&data_, &value, sizeof(T));
        seq_.store(seq + 2, std::memory_order_release);
        portCLEAR_INTERRUPT_MASK_FROM_ISR(irq);
    }

    [[gnu::always_inline]] inline T read() const
    {
        T value;
        unsigned before, after;
        do {
            before = seq_.load(std::memory_order_acquire);
            std::memcpy(&value, &data_, sizeof(T));
            std::atomic_thread_fence(std::memory_order_acquire);
            after = seq_.load(std::memory_order_relaxed);
        } while ((before & 1u) || before != after);
        return value;
    }

private:
    std::atomic<unsigned> seq_{0};
    T data_{};
};
