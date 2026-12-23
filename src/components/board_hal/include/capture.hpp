#pragma once

#include <cstdint>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "halfwave.hpp"
#include "pulse.hpp"
#include "zc.hpp"

// Edge capture of 50/60, W_PUMP, P_HEATER (MCPWM group 0, one common timer) and EF1, FLOW
// (group 1). All tick values below are in units of 1 / kTicksHz.
namespace capture {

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
};

// Start all captures. Every zero crossing gives a notification to `ctl`.
// Call it on the core that shall serve the interrupts.
esp_err_t init(TaskHandle_t ctl);

Halfwave halfwave();

// Raw 50/60 waveform, also valid while the decoder is not locked. Width = high time.
sigproc::PulseReading zc_raw();

// EF1, width = high time.
sigproc::PulseReading ef1();

// FLOW, falling to falling edge. The total count comes from flow::total().
sigproc::PulseReading flow();

}  // namespace capture
