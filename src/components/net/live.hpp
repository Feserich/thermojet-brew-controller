#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

#include "sample.hpp"

// Live stream for the web UI: the latest sample in its binary form, 10 times per second, to every
// WebSocket client. GET /api/fields describes the content.
namespace net::live {

esp_err_t start(httpd_handle_t server, brewlog::Sample (*latest)());

// Handler of the WebSocket URI
esp_err_t handler(httpd_req_t *req);

}  // namespace net::live
