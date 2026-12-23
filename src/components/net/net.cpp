#include "net.hpp"

#include "esp_check.h"
#include "esp_log.h"

#include "http.hpp"
#include "ntp.hpp"
#include "settings.hpp"
#include "settings_store.hpp"
#include "wifi.hpp"

namespace net {

namespace {

constexpr char TAG[] = "net";

constinit Settings s_settings;  // used by the HTTP server task after start()
constinit bool s_started = false;

}  // namespace

esp_err_t init()
{
    ESP_RETURN_ON_ERROR(load_settings(s_settings), TAG, "settings");
    // The console is only reachable over USB. This is the way back in if they are lost.
    ESP_LOGI(TAG, "access point password %s, API token %s", s_settings.ap_password.c_str(),
             s_settings.token.c_str());
    return ESP_OK;
}

esp_err_t start(const Hooks &hooks)
{
    ESP_RETURN_ON_ERROR(wifi::start(s_settings), TAG, "WiFi");
    ESP_ERROR_CHECK_WITHOUT_ABORT(ntp::use(s_settings.ntp_server.view()));
    ESP_RETURN_ON_ERROR(http::start(hooks, s_settings), TAG, "HTTP server");
    s_started = true;
    return ESP_OK;
}

void poll()
{
    if (s_started) {
        wifi::poll();
    }
}

bool online()
{
    return s_started && wifi::online();
}

}  // namespace net
