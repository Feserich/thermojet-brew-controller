#pragma once

#include <cstdint>

#include "halfwave.hpp"
#include "zc.hpp"

// The part of capture.hpp without ESP-IDF, also used by src/test/host.
namespace capture {

// Unit of all tick values: 1 / kTicksHz.
inline constexpr uint32_t kTicksHz = 80'000'000;

// The half-wave that ended at the last zero crossing.
struct Halfwave {
    uint32_t count = 0;           // half-waves since boot
    int64_t t_us = 0;             // esp_timer time of the ISR that served the crossing
    sigproc::ZcMode mode = sigproc::ZcMode::Unlocked;
    bool parity = false;
    uint32_t half_period = 0;     // smoothed
    sigproc::SenseRecord pump;
    sigproc::SenseRecord heater;
    uint32_t heater_history = 0;  // STM32 heater request at mid-half-wave, bit 0 = newest
    uint32_t pump_history = 0;    // pump triac gated, bit 0 = newest
};

}  // namespace capture
