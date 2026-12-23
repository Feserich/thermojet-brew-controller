// Replaces wifi.cpp: the emulated Ethernet card of QEMU, always the configured network.
#include "wifi.hpp"

#include <atomic>

#include "esp_check.h"
#include "esp_eth.h"
#include "esp_eth_mac_openeth.h"
#include "esp_event.h"
#include "esp_netif.h"

namespace net::wifi {

namespace {

constexpr char TAG[] = "wifi_stub";

constinit std::atomic<bool> s_online{false};

void on_got_ip(void *, esp_event_base_t, int32_t, void *)
{
    s_online = true;
}

}  // namespace

esp_err_t start(const Settings &)
{
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_got_ip, nullptr), TAG, "event");

    const esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *netif = esp_netif_new(&netif_cfg);

    const eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.autonego_timeout_ms = 100;
    const esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_cfg),
                                                        esp_eth_phy_new_dp83848(&phy_cfg));
    esp_eth_handle_t eth = nullptr;
    ESP_RETURN_ON_ERROR(esp_eth_driver_install(&eth_cfg, &eth), TAG, "driver");
    ESP_RETURN_ON_ERROR(esp_netif_attach(netif, esp_eth_new_netif_glue(eth)), TAG, "attach");
    return esp_eth_start(eth);
}

void apply(const Settings &) {}
void poll() {}

bool online()
{
    return s_online;
}

bool provisioning()
{
    return false;
}

int rssi()
{
    return 0;
}

}  // namespace net::wifi
