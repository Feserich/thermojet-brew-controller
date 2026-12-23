#include "pulse.hpp"

#include <algorithm>

namespace sigproc {

namespace {
constexpr int64_t kMaxGapUs = 10'000'000;  // well below the 53 s wrap of 32 bits at 80 MHz
}

bool PulseMeter::edge(uint32_t t, bool ref, int64_t now_us)
{
    if (!ref) {
        width_ = t - last_ref_;
        return false;
    }
    if (out_.count > 0 && now_us - out_.t_us < kMaxGapUs) {
        const uint32_t period = t - last_ref_;
        if (period < min_period_) {
            return false;
        }
        out_.period = period;
        out_.width = width_;
    } else {
        out_.period = 0;
        out_.width = 0;
    }
    last_ref_ = t;
    width_ = 0;
    out_.count++;
    out_.t_us = now_us;
    return true;
}

const PulseReading &PulseMeter::reading() const
{
    return out_;
}

std::optional<float> PulseReading::duty() const
{
    if (period == 0 || width > period) {
        return std::nullopt;
    }
    return static_cast<float>(width) / static_cast<float>(period);
}

float PulseReading::rate_hz(uint32_t ticks_hz, int64_t now_us) const
{
    if (period == 0) {
        return 0.0f;
    }
    const float rate = static_cast<float>(ticks_hz) / static_cast<float>(period);
    const int64_t age_us = now_us - t_us;
    if (age_us <= 0) {
        return rate;
    }
    return std::min(rate, 1e6f / static_cast<float>(age_us));
}

}  // namespace sigproc
