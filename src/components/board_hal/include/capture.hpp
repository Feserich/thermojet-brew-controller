#pragma once

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "capture_types.hpp"
#include "pulse.hpp"

// Edge capture of 50/60, W_PUMP, P_HEATER (MCPWM group 0, one common timer) and EF1, FLOW
// (group 1).
namespace capture {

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
