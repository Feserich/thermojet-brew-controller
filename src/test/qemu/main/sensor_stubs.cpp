// Replaces ctl.cpp, adc_task.cpp and console_dump.cpp, whose peripherals QEMU does not emulate.
#include <atomic>

#include "esp_timer.h"

#include "adc_task.hpp"
#include "console_dump.hpp"
#include "ctl.hpp"
#include "store.hpp"

namespace {

// Setting flow_ppml to this value simulates a brew, see run.py. It starts 1 s after the change
// and ends by itself, because parameters cannot be changed during a brew.
constexpr float kBrewPpml = 99.0f;
constexpr int64_t kBrewStartUs = 1'000'000;
constexpr int64_t kBrewEndUs = 7'000'000;

constinit std::atomic<int64_t> s_trigger_us{0};

bool brewing(int64_t now)
{
    if (config::params().flow_ppml != kBrewPpml) {
        s_trigger_us = 0;
        return false;
    }
    int64_t trigger = 0;
    if (s_trigger_us.compare_exchange_strong(trigger, now)) {
        trigger = now;
    }
    return now - trigger >= kBrewStartUs && now - trigger < kBrewEndUs;
}

}  // namespace

esp_err_t adc_task::start()
{
    return ESP_OK;
}

esp_err_t ctl::start()
{
    return ESP_OK;
}

ctl::Inputs ctl::inputs()
{
    Inputs in;
    in.t_us = esp_timer_get_time();
    in.brewing = brewing(in.t_us);
    in.analog = Analog{};
    in.analog->probe = Probe{.temp_c = 93.25f};
    return in;
}

void console_dump_inputs() {}
