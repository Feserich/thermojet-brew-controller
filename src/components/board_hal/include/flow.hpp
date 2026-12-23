#pragma once

#include <cstdint>

#include "esp_err.h"

// Total flow meter pulses in hardware (PCNT).
namespace flow {

// Call this before capture::init: PCNT turns on a pull-up on the shared pin, which is removed
// again here and by the capture channel.
esp_err_t init();

// Pulses since boot.
uint32_t total();

}  // namespace flow
