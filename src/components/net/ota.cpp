#include "ota.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"

namespace net::ota {

namespace {

constexpr char TAG[] = "ota";
constexpr size_t kChunkBytes = 4096;
constexpr int kMaxTimeouts = 3;  // in a row, 5 s each

std::unexpected<Error> fail(const char *status, std::string message)
{
    return std::unexpected(Error{status, std::move(message)});
}

std::expected<void, Error> write_body(httpd_req_t *req, esp_ota_handle_t handle, bool (*allowed)())
{
    std::vector<char> chunk(kChunkBytes);
    size_t remaining = req->content_len;
    int timeouts = 0;
    while (remaining > 0) {
        const int n = httpd_req_recv(req, chunk.data(), std::min(remaining, chunk.size()));
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < kMaxTimeouts) {
            continue;
        }
        if (n <= 0) {
            return fail("408 Request Timeout", "upload interrupted");
        }
        timeouts = 0;
        if (!allowed()) {
            return fail("409 Conflict", "aborted, a brew has started");
        }
        const esp_err_t err = esp_ota_write(handle, chunk.data(), n);
        if (err == ESP_ERR_OTA_VALIDATE_FAILED) {
            return fail("400 Bad Request", "not a firmware image");
        }
        if (err != ESP_OK) {
            return fail("500 Internal Server Error", esp_err_to_name(err));
        }
        remaining -= n;
    }
    return {};
}

bool same_project(const esp_partition_t *partition)
{
    esp_app_desc_t desc;
    return esp_ota_get_partition_description(partition, &desc) == ESP_OK &&
           std::strncmp(desc.project_name, esp_app_get_description()->project_name,
                        sizeof(desc.project_name)) == 0;
}

}  // namespace

std::expected<const esp_partition_t *, Error> receive(httpd_req_t *req, bool (*allowed)())
{
    const esp_partition_t *partition = esp_ota_get_next_update_partition(nullptr);
    if (!partition) {
        return fail("500 Internal Server Error", "no partition for the update");
    }
    if (req->content_len == 0 || req->content_len > partition->size) {
        return fail("400 Bad Request", "image is empty or too large");
    }

    // Sequential writes erase sector by sector, not the whole partition at once.
    esp_ota_handle_t handle;
    esp_err_t err = esp_ota_begin(partition, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (err == ESP_ERR_OTA_ROLLBACK_INVALID_STATE) {
        return fail("409 Conflict", "the running image is not confirmed yet, try again in a minute");
    }
    if (err != ESP_OK) {
        return fail("500 Internal Server Error", esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "receiving %u bytes for %s", static_cast<unsigned>(req->content_len),
             partition->label);

    if (auto written = write_body(req, handle, allowed); !written) {
        esp_ota_abort(handle);
        return std::unexpected(std::move(written.error()));
    }
    if (esp_ota_end(handle) != ESP_OK) {  // checks the SHA-256 of the image
        return fail("400 Bad Request", "image is damaged");
    }
    if (!same_project(partition)) {
        return fail("400 Bad Request", "image of another project");
    }
    if (!allowed()) {
        return fail("409 Conflict", "aborted, a brew has started");
    }
    err = esp_ota_set_boot_partition(partition);
    if (err != ESP_OK) {
        return fail("500 Internal Server Error", esp_err_to_name(err));
    }
    return partition;
}

}  // namespace net::ota
