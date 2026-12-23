#pragma once

#include <expected>
#include <string>

#include "esp_err.h"
#include "esp_http_server.h"
#include "esp_partition.h"

namespace net::ota {

struct Error {
    const char *status;  // HTTP status line
    std::string message;
};

// Write the request body to the inactive app partition, check it and select it for the next boot.
// `allowed` is asked before every flash write. Returns the partition.
std::expected<const esp_partition_t *, Error> receive(httpd_req_t *req, bool (*allowed)());

}  // namespace net::ota
