#pragma once

#include "esp_err.h"

#include "settings.hpp"

namespace net::wifi {

esp_err_t start(const Settings &s);

// Take over changed settings at the next poll(). Call it from one task only.
void apply(const Settings &s);

void poll();

// Connected to the configured network, with an address.
bool online();

// Reachable only over the setup access point, whose password has already been checked.
bool provisioning();

// Signal strength in dBm, 0 if not connected.
int rssi();

}  // namespace net::wifi
