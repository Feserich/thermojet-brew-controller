#pragma once

#include "esp_err.h"

namespace storage {

// Initialise NVS. A partition that cannot be read is erased, all settings are lost then.
esp_err_t init_nvs();

// Mount the littlefs partition at /littlefs: web UI in the root, later brew logs in logs/.
esp_err_t mount_littlefs();

}  // namespace storage
