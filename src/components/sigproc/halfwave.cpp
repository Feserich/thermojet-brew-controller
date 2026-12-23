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
    const uint32_t lead = low_ ? t - t_low_ : 0;
    reset(t, low_);
    rec_.lead = lead;
    return rec;
}

// Full conduction: the line is held low, or a gate pulse around the crossing. A pulse that started
// in the middle of the previous half-wave belongs to that one, even if it runs past the crossing:
// the captured crossing can be earlier than the one of the mains.
static bool gated_from_start(const SenseRecord &rec, uint32_t half_period)
{
    const uint32_t margin = half_period / 8;
    if (rec.tail > half_period / 2) {
        return true;  // too long for a gate pulse
    }
    const bool from_previous = rec.lead > margin && rec.lead < half_period - margin;
    return rec.tail > margin && !from_previous;
}

bool fired(const SenseRecord &rec, uint32_t half_period)
{
    return gated_from_start(rec, half_period) || rec.delay < half_period;  // kNoEdge is larger
}

float pump_power(const SenseRecord &rec, uint32_t half_period)
{
    constexpr float kPi = std::numbers::pi_v<float>;

    if (half_period == 0 || !fired(rec, half_period)) {
        return 0.0f;
    }
    if (gated_from_start(rec, half_period)) {
        return 1.0f;
    }
    const float theta = kPi * static_cast<float>(rec.delay) / static_cast<float>(half_period);
    return 1.0f - theta / kPi + std::sin(2.0f * theta) / (2.0f * kPi);
}

}  // namespace sigproc
