#include "halfwave.hpp"

#include <cmath>
#include <numbers>

namespace sigproc {

void HalfwaveSense::reset(uint32_t t, bool low)
{
    t_start_ = t;
    t_low_ = t;
    low_ = low;
    in_tail_ = low;
    rec_ = {};
}

void HalfwaveSense::edge(uint32_t t, bool low)
{
    if (low == low_) {
        return;
    }
    // An edge just before the crossing may be served after it: count it as at the crossing.
    if (static_cast<int32_t>(t - t_start_) < 0) {
        t = t_start_;
    }
    low_ = low;
    if (low) {
        t_low_ = t;
        if (rec_.delay == SenseRecord::kNoEdge) {
            rec_.delay = t - t_start_;
        }
        return;
    }
    rec_.low += t - t_low_;
    if (in_tail_) {
        rec_.tail = t - t_start_;
        in_tail_ = false;
    }
}

SenseRecord HalfwaveSense::close(uint32_t t)
{
    SenseRecord rec = rec_;
    rec.len = t - t_start_;
    if (low_) {
        rec.low += t - t_low_;
    }
    if (in_tail_) {
        rec.tail = rec.len;
    }
    reset(t, low_);
    return rec;
}

float pump_power(const SenseRecord &rec, uint32_t half_period)
{
    constexpr float kPi = std::numbers::pi_v<float>;

    if (half_period == 0) {
        return 0.0f;
    }
    // A short tail is the previous gate pulse running past the crossing. A longer one keeps the
    // triac gated from the start of the half-wave: full conduction.
    if (rec.tail > half_period / 8) {
        return 1.0f;
    }
    if (rec.delay >= half_period) {  // includes kNoEdge
        return 0.0f;
    }
    const float theta = kPi * static_cast<float>(rec.delay) / static_cast<float>(half_period);
    return 1.0f - theta / kPi + std::sin(2.0f * theta) / (2.0f * kPi);
}

}  // namespace sigproc
