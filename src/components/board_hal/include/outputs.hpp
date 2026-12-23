#pragma once

#include "esp_err.h"

namespace outputs {

// Drive HEATER_DRV and RELAY_KICK low: heater off, relay dropped (STM32 heats).
// Call this first in app_main.
esp_err_t init_safe();

}  // namespace outputs
