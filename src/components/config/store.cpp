#include "store.hpp"

#include <vector>

#include "esp_check.h"
#include "esp_log.h"
#include "nvs_handle.hpp"

#include "seqlock.hpp"

namespace config {

namespace {

constexpr char TAG[] = "config";
constexpr char kNamespace[] = "config";
constexpr char kKey[] = "params";

constinit Seqlock<Params> s_params;

esp_err_t load(Params &out)
{
    esp_err_t err;
    const auto nvs = nvs::open_nvs_handle(kNamespace, NVS_READONLY, &err);
    if (err != ESP_OK) {
        return err;
    }
    size_t size = 0;
    ESP_RETURN_ON_ERROR(nvs->get_item_size(nvs::ItemType::BLOB, kKey, size), TAG, "size");
    std::vector<std::byte> blob(size);
    ESP_RETURN_ON_ERROR(nvs->get_blob(kKey, blob.data(), blob.size()), TAG, "read");
    const auto p = decode(blob);
    if (!p) {
        return ESP_ERR_INVALID_CRC;
    }
    out = *p;
    return ESP_OK;
}

}  // namespace

void init()
{
    Params p;
    const esp_err_t err = load(p);
    s_params.write(p);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "no stored parameters, using the defaults");
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "stored parameters unusable (%s), using the defaults", esp_err_to_name(err));
    }
}

Params params()
{
    return s_params.read();
}

esp_err_t set_params(const Params &p)
{
    ESP_RETURN_ON_FALSE(valid(p), ESP_ERR_INVALID_ARG, TAG, "out of range");
    std::vector<std::byte> blob(blob_size());
    encode(p, blob);

    esp_err_t err;
    const auto nvs = nvs::open_nvs_handle(kNamespace, NVS_READWRITE, &err);
    ESP_RETURN_ON_ERROR(err, TAG, "open");
    ESP_RETURN_ON_ERROR(nvs->set_blob(kKey, blob.data(), blob.size()), TAG, "write");
    ESP_RETURN_ON_ERROR(nvs->commit(), TAG, "commit");
    s_params.write(p);
    return ESP_OK;
}

}  // namespace config
