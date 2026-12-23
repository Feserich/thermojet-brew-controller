#pragma once

#include "esp_err.h"

#include "params.hpp"

namespace config {

// Load the parameters from NVS, or the defaults. nvs_flash_init() must have been called.
void init();

// Consistent copy without locks, for any task on either core.
Params params();

// Validate, store in NVS and publish. Writes flash: core 0 only, and only from one task.
esp_err_t set_params(const Params &p);

}  // namespace config
