#include "live.hpp"

#include <array>
#include <atomic>

#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace net::live {

namespace {

constexpr char TAG[] = "live";
constexpr BaseType_t kCore = 0;
constexpr UBaseType_t kPriority = 5;
constexpr uint32_t kStackBytes = 3072;
constexpr uint32_t kPeriodMs = 100;
constexpr size_t kMaxClients = CONFIG_LWIP_MAX_SOCKETS;
constexpr size_t kMaxMessageBytes = 125;  // from a client, their content does not matter

constinit httpd_handle_t s_server = nullptr;
constinit brewlog::Sample (*s_latest)() = nullptr;
constinit std::atomic<bool> s_queued{false};

// Runs in the server task, because only that may use the connections.
void send_latest(void *)
{
    s_queued = false;
    std::array<int, kMaxClients> sockets;
    size_t count = sockets.size();
    if (httpd_get_client_list(s_server, &count, sockets.data()) != ESP_OK) {
        return;
    }
    brewlog::Sample sample = s_latest();
    if (sample.t_ms == 0) {
        return;
    }
    httpd_ws_frame_t frame = {};
    frame.type = HTTPD_WS_TYPE_BINARY;
    frame.payload = reinterpret_cast<uint8_t *>(&sample);
    frame.len = sizeof(sample);
    for (size_t i = 0; i < count; i++) {
        if (httpd_ws_get_fd_info(s_server, sockets[i]) != HTTPD_WS_CLIENT_WEBSOCKET) {
            continue;
        }
        if (httpd_ws_send_frame_async(s_server, sockets[i], &frame) == ESP_OK) {
            // Otherwise it looks idle and is the first to be closed when connections run out.
            httpd_sess_update_lru_counter(s_server, sockets[i]);
        } else {
            httpd_sess_trigger_close(s_server, sockets[i]);
        }
    }
}

void task(void *)
{
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kPeriodMs));
        // During a long request the server falls behind: never queue more than one.
        if (!s_queued.exchange(true) && httpd_queue_work(s_server, send_latest, nullptr) != ESP_OK) {
            s_queued = false;
        }
    }
}

}  // namespace

esp_err_t start(httpd_handle_t server, brewlog::Sample (*latest)())
{
    s_server = server;
    s_latest = latest;
    const BaseType_t ok =
        xTaskCreatePinnedToCore(task, "ws_push", kStackBytes, nullptr, kPriority, nullptr, kCore);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}

esp_err_t handler(httpd_req_t *req)
{
    if (req->method == HTTP_GET) {  // new connection, or a request that is not a WebSocket
        return httpd_req_get_hdr_value_len(req, "Upgrade") > 0
                   ? ESP_OK
                   : httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "WebSocket only");
    }
    // Nothing is expected from the client, but it has to be read.
    std::array<uint8_t, kMaxMessageBytes> message;
    httpd_ws_frame_t frame = {};
    frame.payload = message.data();
    return httpd_ws_recv_frame(req, &frame, message.size());
}

}  // namespace net::live
