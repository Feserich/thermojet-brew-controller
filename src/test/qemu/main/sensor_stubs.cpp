// Replaces ctl.cpp, adc_task.cpp and console_dump.cpp, whose peripherals QEMU does not emulate.
#include <atomic>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "adc_task.hpp"
#include "console_dump.hpp"
#include "ctl.hpp"
#include "log_task.hpp"
#include "sampler.hpp"
#include "store.hpp"
#include "task_layout.hpp"

namespace {

// Setting flow_ppml to this value simulates a brew, see run.py. It starts 1 s after the change
// and ends by itself, because parameters cannot be changed during a brew.
constexpr float kBrewPpml = 99.0f;
constexpr int64_t kBrewStartUs = 1'000'000;
constexpr int64_t kBrewEndUs = 7'000'000;
constexpr int64_t kHalfwaveUs = 10'000;
constexpr int64_t kFlowPulseUs = 20'000;  // 50 pulses/s all the time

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

// Feeds the log like the real one, once per half-wave.
void ctl_task(void *)
{
    Sampler sampler;
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kHalfwaveUs / 1000));
        if (const auto sample = sampler.step(ctl::inputs())) {
            log_task::push(*sample);
        }
    }
}

}  // namespace

esp_err_t adc_task::start()
{
    return ESP_OK;
}

esp_err_t ctl::start()
{
    constexpr auto &t = layout::kCtl;
    const BaseType_t ok = xTaskCreatePinnedToCore(ctl_task, t.name, t.stack_bytes, nullptr,
                                                  t.priority, nullptr, t.core);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

ctl::Inputs ctl::inputs()
{
    Inputs in;
    in.t_us = esp_timer_get_time();
    in.brewing = brewing(in.t_us);
    in.flow_pulses = static_cast<uint32_t>(in.t_us / kFlowPulseUs);
    in.halfwaves = static_cast<uint32_t>(in.t_us / kHalfwaveUs);
    // The STM32 heats in every other half-wave.
    in.mains = Mains{.zc_mode = sigproc::ZcMode::Square,
                     .hz = 50.0f,
                     .pump_power = 0.5f,
                     .pump_history = UINT32_MAX,
                     .heater_history = in.halfwaves % 2 ? 0x55555555u : 0xAAAAAAAAu};
    in.zc_raw_hz = 50.0f;
    in.analog = Analog{};
    in.analog->ntc1 = Ntc1{.r_ohm = 4000.0f, .temp_c = 90.0f};
    in.analog->probe = Probe{.temp_c = 93.25f};
    return in;
}

void console_dump_inputs() {}
