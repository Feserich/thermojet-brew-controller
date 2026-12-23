#pragma once

#include "esp_err.h"

#include "inputs.hpp"

namespace ctl {

esp_err_t start();
Inputs inputs();

}  // namespace ctl
