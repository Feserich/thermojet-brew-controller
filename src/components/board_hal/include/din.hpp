#pragma once

#include "esp_err.h"

namespace din {

esp_err_t init();

// Raw level of SOL1, not debounced. True = coffee solenoid on = brewing.
bool sol1_active();

}  // namespace din
