#pragma once

#include <atomic>
#include <cstdint>
#include <span>

#include "sample.hpp"

namespace brewlog {

// The newest samples in a given memory, addressed by their number since boot. One task writes,
// any task may read at the same time.
class SampleRing {
public:
    constexpr SampleRing() = default;

    // Before the first use. Without memory the ring stays empty.
    void init(std::span<Sample> memory) { memory_ = memory; }

    void push(const Sample &sample);

    // The samples from begin() to end() - 1 are readable.
    uint32_t begin() const;
    uint32_t end() const { return end_.load(std::memory_order_acquire); }

    // False if the sample is not there, or was overwritten while it was read.
    bool read(uint32_t index, Sample &out) const;

private:
    std::span<Sample> memory_;
    std::atomic<uint32_t> end_{0};
};

}  // namespace brewlog
