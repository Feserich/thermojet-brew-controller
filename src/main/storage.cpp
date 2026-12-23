#include "storage.hpp"

#include "esp_check.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "nvs_flash.h"

namespace storage {

namespace {
constexpr char TAG[] = "storage";
}

esp_err_t init_nvs()
{
    const esp_err_t err = nvs_flash_init();
    if (err != ESP_ERR_NVS_NO_FREE_PAGES && err != ESP_ERR_NVS_NEW_VERSION_FOUND) {
        return err;
    }
    ESP_LOGE(TAG, "NVS unusable (%s), erasing it", esp_err_to_name(err));
    ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "erase");
    return nvs_flash_init();
}

esp_err_t mount_littlefs()
{
    esp_vfs_littlefs_conf_t cfg = {};
    cfg.base_path = "/littlefs";
    cfg.partition_label = "littlefs";
    cfg.format_if_mount_failed = true;
    return esp_vfs_littlefs_register(&cfg);
}

}  // namespace storage
