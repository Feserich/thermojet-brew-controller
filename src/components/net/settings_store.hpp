#pragma once

#include "esp_err.h"

#include "settings.hpp"

namespace net {

// From NVS. Values that are not stored come from Kconfig; the secrets are generated if they are
// empty there as well.
esp_err_t load_settings(Settings &out);

esp_err_t save_settings(const Settings &s);

}  // namespace net
