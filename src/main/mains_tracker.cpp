#include "mains_tracker.hpp"

#include <algorithm>

namespace ctl {

namespace {

constexpr float kMainsHzMin = 45.0f;
constexpr float kMainsHzMax = 65.0f;
constexpr uint32_t kLatencyWindow = 100;
constexpr uint32_t kHistoryBits = 32;

float ticks_to_ms(uint32_t ticks)
{
    return static_cast<float>(ticks) * (1e3f / static_cast<float>(capture::kTicksHz));
}

std::optional<float> delay_ms(const sigproc::SenseRecord &rec)
{
    if (rec.delay == sigproc::SenseRecord::kNoEdge) {
        return std::nullopt;
    }
    return ticks_to_ms(rec.delay);
}

}  // namespace

uint32_t LatencyMax::update(uint32_t us)
{
    max_ = std::max(max_, us);
    const uint32_t result = std::max(max_, previous_);
    if (++n_ >= kLatencyWindow) {
        previous_ = max_;
        max_ = 0;
        n_ = 0;
    }
    return result;
}

void MainsTracker::timeout(uint32_t halfwaves)
{
    halfwaves_ = halfwaves;
    heater_duty_.reset();
}

Mains MainsTracker::crossing(const capture::Halfwave &hw, int64_t now)
{
    // The history also covers half-waves that this task was too late for.
    uint32_t fresh = std::min(hw.count - halfwaves_, kHistoryBits);
    halfwaves_ = hw.count;
    while (fresh-- > 0) {
        heater_duty_.push((hw.heater_history >> fresh) & 1u);
    }

    Mains m;
    m.zc_mode = hw.mode;
    m.parity = hw.parity;
    m.hz = static_cast<float>(capture::kTicksHz) / (2.0f * static_cast<float>(hw.half_period));
    m.in_range = m.hz >= kMainsHzMin && m.hz <= kMainsHzMax;
    m.latency_us = static_cast<uint32_t>(now - hw.t_us);
    m.latency_max_us = latency_.update(m.latency_us);
    m.pump_power = sigproc::pump_power(hw.pump, hw.half_period);
    m.pump_history = hw.pump_history;
    m.pump_delay_ms = delay_ms(hw.pump);
    m.pump_low_ms = ticks_to_ms(hw.pump.low);
    m.heater_history = hw.heater_history;
    m.heater_delay_ms = delay_ms(hw.heater);
    m.heater_duty_1s = heater_duty_.short_duty();
    m.heater_duty_10s = heater_duty_.long_duty();
    return m;
}

}  // namespace ctl
