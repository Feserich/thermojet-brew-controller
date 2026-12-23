#include "wifi.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <utility>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"

#include "link_policy.hpp"
#include "seqlock.hpp"

namespace net::wifi {

namespace {

constexpr char TAG[] = "wifi";

// Set by the event handler, read by poll().
constinit std::atomic<bool> s_busy{false};
constinit std::atomic<bool> s_online{false};
constinit std::atomic<int> s_ap_clients{0};

constinit std::atomic<bool> s_ap_open{false};

// Handover from apply() to poll().
constinit Seqlock<Settings> s_next;
constinit std::atomic<bool> s_changed{false};

// Only used by start() and poll().
constinit Settings s_settings;
constinit LinkPolicy s_policy;
constinit esp_netif_t *s_station = nullptr;

void on_event(void *, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT) {
        if (id == IP_EVENT_STA_GOT_IP) {
            const auto *event = static_cast<const ip_event_got_ip_t *>(data);
            ESP_LOGI(TAG, "connected, " IPSTR, IP2STR(&event->ip_info.ip));
            s_online = true;
        } else if (id == IP_EVENT_STA_LOST_IP) {
            s_online = false;
        }
        return;
    }
    switch (id) {
    case WIFI_EVENT_STA_DISCONNECTED:
        ESP_LOGW(TAG, "disconnected, reason %d",
                 static_cast<const wifi_event_sta_disconnected_t *>(data)->reason);
        s_online = false;
        s_busy = false;
        break;
    case WIFI_EVENT_AP_STACONNECTED:
        s_ap_clients++;
        break;
    case WIFI_EVENT_AP_STADISCONNECTED:
        s_ap_clients--;
        break;
    case WIFI_EVENT_AP_STOP:
        s_ap_clients = 0;
        break;
    default:
        break;
    }
}

// The driver refuses a new configuration while it is connecting, so it is set for every attempt.
esp_err_t connect(const Settings &s)
{
    wifi_config_t cfg = {};
    // Both fields may be completely filled, without a terminator.
    std::ranges::copy(s.ssid.view(), cfg.sta.ssid);
    std::ranges::copy(s.password.view(), cfg.sta.password);
    cfg.sta.threshold.authmode = s.password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;  // strongest access point, not the first one
    cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &cfg), TAG, "station");
    return esp_wifi_connect();
}

esp_err_t configure_ap(const Settings &s)
{
    uint8_t mac[6];
    ESP_RETURN_ON_ERROR(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP), TAG, "MAC");
    wifi_config_t cfg = {};
    char ssid[sizeof(cfg.ap.ssid)];
    const int length = std::snprintf(ssid, sizeof(ssid), "sage-ctl-%02X%02X", mac[4], mac[5]);
    std::copy_n(ssid, length, cfg.ap.ssid);
    cfg.ap.ssid_len = static_cast<uint8_t>(length);
    std::ranges::copy(s.ap_password.view(), cfg.ap.password);
    cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    cfg.ap.max_connection = 2;
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &cfg), TAG, "access point");
    ESP_LOGI(TAG, "access point %s, setup page http://192.168.4.1/setup", ssid);
    return ESP_OK;
}

esp_err_t set_access_point(bool open)
{
    if (!open) {
        s_ap_open = false;
        return esp_wifi_set_mode(WIFI_MODE_STA);
    }
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "mode");
    const esp_err_t err = configure_ap(s_settings);
    if (err != ESP_OK) {
        esp_wifi_set_mode(WIFI_MODE_STA);  // never leave one open without our password
        return err;
    }
    s_ap_open = true;
    return ESP_OK;
}

void take_over(const Settings &s)
{
    const Settings old = std::exchange(s_settings, s);
    if (s.hostname != old.hostname) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(mdns_hostname_set(s.hostname.c_str()));
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_set_hostname(s_station, s.hostname.c_str()));
    }
    if (s_ap_open && s.ap_password != old.ap_password) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(configure_ap(s));
    }
    if (s.ssid != old.ssid || s.password != old.password) {
        if (s_online) {
            esp_wifi_disconnect();
        }
        s_policy.restart();
    }
}

}  // namespace

esp_err_t start(const Settings &s)
{
    s_settings = s;
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    s_station = esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    ESP_RETURN_ON_ERROR(esp_netif_set_hostname(s_station, s.hostname.c_str()), TAG, "hostname");

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage");
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr),
                        TAG, "events");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    ESP_RETURN_ON_ERROR(esp_wifi_set_ps(WIFI_PS_NONE), TAG, "power save");  // lower latency

    ESP_RETURN_ON_ERROR(mdns_init(), TAG, "mDNS");
    ESP_RETURN_ON_ERROR(mdns_hostname_set(s.hostname.c_str()), TAG, "mDNS name");
    return mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
}

void apply(const Settings &s)
{
    s_next.write(s);
    s_changed = true;
}

void poll()
{
    if (s_changed.exchange(false)) {
        take_over(s_next.read());
    }

    const auto out = s_policy.step({
        .now_ms = esp_timer_get_time() / 1000,
        .has_ssid = !s_settings.ssid.empty(),
        .busy = s_busy,
        .online = s_online,
        .ap_in_use = s_ap_clients > 0,
    });
    if (out.access_point != s_ap_open) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(set_access_point(out.access_point));
    }
    switch (out.station) {
    case LinkPolicy::Station::Connect:
        s_busy = true;  // before the call: the event may come at once
        if (connect(s_settings) != ESP_OK) {
            s_busy = false;
        }
        break;
    case LinkPolicy::Station::Disconnect:
        esp_wifi_disconnect();
        s_busy = false;  // the next step connects again, even if there is no event
        break;
    case LinkPolicy::Station::Keep:
        break;
    }
}

bool online()
{
    return s_online;
}

bool provisioning()
{
    return s_ap_open && !s_online;
}

int rssi()
{
    wifi_ap_record_t ap;
    return s_online && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

}  // namespace net::wifi
