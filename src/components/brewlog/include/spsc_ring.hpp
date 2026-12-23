#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace brewlog {

// Lock-free queue between one writing and one reading task, also across the cores.
template <typename T, size_t N>
class SpscRing {
    static_assert(N > 0 && (N & (N - 1)) == 0, "the size must be a power of two");

public:
    // Writer. A value that does not fit is dropped and counted.
    void push(const T &value)
    {
        const uint32_t head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) >= N) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        data_[head % N] = value;
        head_.store(head + 1, std::memory_order_release);
    }

    // Reader. Empty if there is nothing to read.
    std::optional<T> pop()
    {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) {
            return std::nullopt;
        }
        const T value = data_[tail % N];
        tail_.store(tail + 1, std::memory_order_release);
        return value;
    }

    // Since boot
    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

private:
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
    std::atomic<uint32_t> dropped_{0};
    std::array<T, N> data_{};
};

}  // namespace brewlog
