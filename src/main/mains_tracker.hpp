#pragma once

#include <cstdint>

#include "capture_types.hpp"
#include "duty.hpp"
#include "inputs.hpp"

namespace ctl {

// Maximum over the last one to two windows.
class LatencyMax {
public:
    uint32_t update(uint32_t us);

private:
    uint32_t n_ = 0;
    uint32_t max_ = 0;
    uint32_t previous_ = 0;
};

// What `ctl` carries from one half-wave to the next. No ESP-IDF: also built by src/test/host.
class MainsTracker {
public:
    // Without a crossing nothing is known about the current half-wave.
    void timeout(uint32_t halfwaves);

    // `now`: esp_timer time in us
    Mains crossing(const capture::Halfwave &hw, int64_t now);

private:
    uint32_t halfwaves_ = 0;  // last seen count
    sigproc::DutyWindow heater_duty_;
    LatencyMax latency_;
};

}  // namespace ctl
