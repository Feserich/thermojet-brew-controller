#pragma once

#include "esp_err.h"

#include "net.hpp"
#include "settings.hpp"

namespace net::http {

// `settings` must stay valid. After this only the server task may use it.
esp_err_t start(const Hooks &hooks, Settings &settings);

}  // namespace net::http
