#pragma once

#include "esp_err.h"

#include "json.hpp"
#include "sample.hpp"
#include "sample_ring.hpp"

// WiFi, mDNS and the REST API. Everything here runs on core 0.
namespace net {

// What the API needs from the application.
struct Hooks {
    bool (*flash_write_allowed)();  // checked before every flash write
    bool (*logs_stored)();          // false while a restart would lose the log of a brew
    json::Ptr (*status)();          // body of GET /api/status
    brewlog::Sample (*latest)();    // for the live stream and the calibration, t_ms = 0 if there is none yet
    const brewlog::SampleRing &(*idle)();  // for GET /api/idle.csv and the calibration
};

// Load the network settings, or create them at the first boot. Call this before the ADC is used:
// the random generator needs it for a moment.
esp_err_t init();

// Start WiFi and the HTTP server.
esp_err_t start(const Hooks &hooks);

// Connection management. Call it once per second from one task.
void poll();

// Connected to the configured WiFi and the HTTP server is running.
bool online();

}  // namespace net
