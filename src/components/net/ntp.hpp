#pragma once

#include <string_view>

#include "esp_err.h"

// Sets the system clock (UTC) from an NTP server, for the time stamps of the logs.
namespace net::ntp {

// Use this server from now on, empty = none. esp_netif_init() must have been called. The server
// does not have to be reachable, it is asked again until it answers.
esp_err_t use(std::string_view server);

}  // namespace net::ntp
