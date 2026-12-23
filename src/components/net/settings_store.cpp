#include "settings_store.hpp"

#include "bootloader_random.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_random.h"
#include "nvs_handle.hpp"
#include "sdkconfig.h"

namespace net {

namespace {

constexpr char TAG[] = "settings";
constexpr char kNamespace[] = "net";
constexpr char kDefaultHostname[] = "sage-ctl";

template <size_t N>
void load(nvs::NVSHandle &nvs, const char *key, Text<N> &text)
{
    char stored[Text<N>::kCapacity];
    if (nvs.get_string(key, stored, sizeof(stored)) == ESP_OK) {
        text.assign(stored);
    }
}

// 16 characters without look-alikes, 80 bits.
std::string random_secret()
{
    static constexpr char kAlphabet[] = "abcdefghijkmnpqrstuvwxyz23456789";
    static_assert(sizeof(kAlphabet) == 32 + 1);
    std::string s;
    for (int i = 0; i < 16; i++) {
        s += kAlphabet[esp_random() % 32];
    }
    return s;
}

}  // namespace

esp_err_t load_settings(Settings &out)
{
    Settings s;
    s.hostname.assign(kDefaultHostname);
    s.ssid.assign(CONFIG_SAGE_WIFI_SSID);
    s.password.assign(CONFIG_SAGE_WIFI_PASSWORD);
    s.ap_password.assign(CONFIG_SAGE_AP_PASSWORD);
    s.token.assign(CONFIG_SAGE_API_TOKEN);
    s.ntp_server.assign(CONFIG_SAGE_NTP_SERVER);

    esp_err_t err;
    const auto nvs = nvs::open_nvs_handle(kNamespace, NVS_READWRITE, &err);
    ESP_RETURN_ON_ERROR(err, TAG, "open");
    load(*nvs, "hostname", s.hostname);
    load(*nvs, "ssid", s.ssid);
    load(*nvs, "password", s.password);
    load(*nvs, "ap_password", s.ap_password);
    load(*nvs, "token", s.token);
    load(*nvs, "ntp_server", s.ntp_server);

    if (s.ap_password.empty() || s.token.empty()) {
        bootloader_random_enable();  // true random numbers while the radio is still off
        if (s.ap_password.empty()) {
            s.ap_password.assign(random_secret());
            ESP_RETURN_ON_ERROR(nvs->set_string("ap_password", s.ap_password.c_str()), TAG, "write");
        }
        if (s.token.empty()) {
            s.token.assign(random_secret());
            ESP_RETURN_ON_ERROR(nvs->set_string("token", s.token.c_str()), TAG, "write");
        }
        bootloader_random_disable();
        ESP_RETURN_ON_ERROR(nvs->commit(), TAG, "commit");
    }
    out = s;
    return ESP_OK;
}

esp_err_t save_settings(const Settings &s)
{
    esp_err_t err;
    const auto nvs = nvs::open_nvs_handle(kNamespace, NVS_READWRITE, &err);
    ESP_RETURN_ON_ERROR(err, TAG, "open");
    ESP_RETURN_ON_ERROR(nvs->set_string("hostname", s.hostname.c_str()), TAG, "write");
    ESP_RETURN_ON_ERROR(nvs->set_string("ssid", s.ssid.c_str()), TAG, "write");
    ESP_RETURN_ON_ERROR(nvs->set_string("password", s.password.c_str()), TAG, "write");
    ESP_RETURN_ON_ERROR(nvs->set_string("ap_password", s.ap_password.c_str()), TAG, "write");
    ESP_RETURN_ON_ERROR(nvs->set_string("token", s.token.c_str()), TAG, "write");
    ESP_RETURN_ON_ERROR(nvs->set_string("ntp_server", s.ntp_server.c_str()), TAG, "write");
    return nvs->commit();
}

}  // namespace net
