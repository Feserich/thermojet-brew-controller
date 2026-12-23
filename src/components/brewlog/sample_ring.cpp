#include "sample_ring.hpp"

#include <algorithm>
#include <cstring>

namespace brewlog {

void SampleRing::push(const Sample &sample)
{
    if (memory_.empty()) {
        return;
    }
    const uint32_t end = end_.load(std::memory_order_relaxed);
    // Readers that see the new data must also see the `end` that made the slot invalid.
    std::atomic_thread_fence(std::memory_order_release);
    std::memcpy(&memory_[end % memory_.size()], &sample, sizeof(sample));
    end_.store(end + 1, std::memory_order_release);
}

uint32_t SampleRing::begin() const
{
    // One slot less than there is: the oldest one may be just being overwritten.
    const uint32_t readable = memory_.empty() ? 0 : static_cast<uint32_t>(memory_.size()) - 1;
    const uint32_t e = end();
    return e - std::min(e, readable);
}

bool SampleRing::read(uint32_t index, Sample &out) const
{
    if (index < begin() || index >= end()) {
        return false;
    }
    std::memcpy(&out, &memory_[index % memory_.size()], sizeof(out));
    std::atomic_thread_fence(std::memory_order_acquire);
    return index >= begin();
}

}  // namespace brewlog
