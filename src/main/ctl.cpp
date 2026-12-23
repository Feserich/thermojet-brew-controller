#include "ctl.hpp"

#include "adc_task.hpp"
#include "board_nano_esp32.hpp"
#include "brew_input.hpp"
#include "capture.hpp"
#include "din.hpp"
#include "esp_check.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "flow.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "log_task.hpp"
#include "mains_tracker.hpp"
#include "ntc.hpp"
#include "ntc_map.hpp"
#include "sampler.hpp"
#include "seqlock.hpp"
#include "store.hpp"
#include "task_layout.hpp"

namespace ctl {

namespace {

constexpr uint32_t kZcTimeoutMs = 30;
constexpr int64_t kEf1TimeoutUs = 200000;
constexpr int64_t kAnalogTimeoutUs = 100000;

constinit Seqlock<Inputs> s_inputs;

std::optional<Ef1> read_ef1(int64_t now)
{
    const auto r = capture::ef1();
    if (r.count == 0 || now - r.t_us >= kEf1TimeoutUs) {
        return std::nullopt;
    }
    return Ef1{.hz = r.rate_hz(capture::kTicksHz, now), .duty = r.duty()};
}

Ntc1 convert_ntc1(const sigproc::PlateauReading &r, const config::Params &p, int64_t now)
{
    Ntc1 ntc;
    ntc.r_ohm = sigproc::ntc_r_high_side(r.ratio, board::kNtc1RPulldownOhm);
    if (ntc.r_ohm) {
        ntc.temp_c = sigproc::ntc_temp_c(*ntc.r_ohm, {p.ntc1_beta_k, p.ntc1_r25_ohm});
    }
    if (ntc.temp_c) {
        const sigproc::NtcMap map{p.ntc1_map_offset, p.ntc1_map_slope, p.ntc1_map_curve};
        ntc.puck_c = map.puck_c(*ntc.temp_c);
    }
    ntc.ratio = r.ratio;
    ntc.ratio_sd = r.ratio_sd;
    ntc.ratio_b = r.ratio_b;
    ntc.samples = r.samples;
    ntc.plateau_ms = static_cast<float>(r.length_us) * 1e-3f;
    ntc.age_ms = static_cast<float>(now - r.t_us) * 1e-3f;
    return ntc;
}

Probe convert_probe(float volts, const config::Params &p)
{
    Probe probe;
    const auto r = sigproc::ntc_r_low_side(volts / p.probe_vref_v, board::kProbeRPullupOhm);
    if (r) {
        probe.temp_c = sigproc::ntc_temp_c(*r, {p.probe_beta_k, p.probe_r25_ohm});
    }
    return probe;
}

std::optional<Analog> read_analog(const config::Params &p, int64_t now)
{
    const auto snap = adc_task::snapshot();
    if (snap.t_us == 0 || now - snap.t_us >= kAnalogTimeoutUs) {
        return std::nullopt;
    }
    Analog a;
    a.v24_v = snap.v24_v;
    a.ef1_v = snap.ef1_v;
    a.pressure_v = snap.pressure_v;
    a.probe_v = snap.probe_v;
    if (snap.ntc1) {
        a.ntc1 = convert_ntc1(*snap.ntc1, p, now);
    }
    if (!snap.probe_saturated && snap.probe_v < board::kProbeOpenV) {
        a.probe = convert_probe(snap.probe_v, p);
    }
    return a;
}

void task(void *)
{
    // Initialised here so that the capture interrupts run on this core.
    ESP_ERROR_CHECK(din::init());
    ESP_ERROR_CHECK(flow::init());
    ESP_ERROR_CHECK(capture::init(xTaskGetCurrentTaskHandle()));
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));

    MainsTracker mains;
    sigproc::BrewInput brew;
    uint32_t zc_timeouts = 0;
    Sampler sampler;

    for (;;) {
        const bool crossing = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kZcTimeoutMs)) > 0;
        const int64_t now = esp_timer_get_time();
        esp_task_wdt_reset();

        // One consistent parameter set for the whole step.
        const config::Params params = config::params();

        Inputs in;
        in.t_us = now;

        const auto hw = capture::halfwave();
        if (crossing) {
            in.mains = mains.crossing(hw, now);
        } else {
            mains.timeout(hw.count);
            zc_timeouts++;
        }
        in.halfwaves = hw.count;
        in.zc_timeouts = zc_timeouts;

        const auto raw = capture::zc_raw();
        in.zc_raw_hz = raw.rate_hz(capture::kTicksHz, now);
        in.zc_raw_duty = raw.duty();

        in.ef1 = read_ef1(now);
        in.flow_pulses = flow::total();
        in.flow_hz = capture::flow().rate_hz(capture::kTicksHz, now);
        if (params.flow_ppml > 0.0f) {
            in.flow_ml_s = in.flow_hz / params.flow_ppml;
        }
        in.analog = read_analog(params, now);
        in.brewing = brew.update(
            din::sol1_active(), in.analog ? std::optional(in.analog->v24_v) : std::nullopt, now);
        s_inputs.write(in);
        if (const auto sample = sampler.step(in)) {
            log_task::push(*sample);
        }
    }
}

}  // namespace

esp_err_t start()
{
    constexpr auto &t = layout::kCtl;
    const BaseType_t ok = xTaskCreatePinnedToCore(task, t.name, t.stack_bytes, nullptr, t.priority,
                                                  nullptr, t.core);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

Inputs inputs()
{
    return s_inputs.read();
}

}  // namespace ctl
