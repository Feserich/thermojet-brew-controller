#pragma once

#include "esp_err.h"

namespace led {

// Configure the on-board LEDs, all off.
esp_err_t init();

// Switch the status LED (D13).
void set_status(bool on);

}  // namespace led
