#include "ntp.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"

#include "settings.hpp"

namespace net::ntp {

namespace {

constexpr char TAG[] = "ntp";

constinit decltype(Settings::ntp_server) s_server;  // the driver keeps only a pointer to it
constinit bool s_running = false;

void on_sync(timeval *)
{
    ESP_LOGI(TAG, "clock set");
}

}  // namespace

esp_err_t use(std::string_view server)
{
    if (s_running && server == s_server.view()) {
        return ESP_OK;
    }
    if (s_running) {
        esp_netif_sntp_deinit();
        s_running = false;
    }
    ESP_RETURN_ON_FALSE(s_server.assign(server), ESP_ERR_INVALID_ARG, TAG, "name too long");
    if (server.empty()) {
        return ESP_OK;
    }
    esp_sntp_config_t cfg = {};
    cfg.start = true;
    cfg.sync_cb = on_sync;
    cfg.num_of_servers = 1;
    cfg.servers[0] = s_server.c_str();
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&cfg), TAG, "start");
    s_running = true;
    return ESP_OK;
}

}  // namespace net::ntp
