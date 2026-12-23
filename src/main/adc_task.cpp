#include "adc_task.hpp"

#include <cmath>
#include <span>

#include "adc_sampler.hpp"
#include "board_nano_esp32.hpp"
#include "esp_check.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "seqlock.hpp"
#include "task_layout.hpp"

namespace adc_task {

namespace {

constexpr uint32_t kReadTimeoutMs = 100;

constinit Seqlock<Snapshot> s_snapshot;

class Mean {
public:
    void add(float x)
    {
        sum_ += x;
        n_++;
    }

    // `fallback` if there was no sample.
    float value_or(float fallback) const
    {
        return n_ > 0 ? sum_ / static_cast<float>(n_) : fallback;
    }

private:
    float sum_ = 0;
    int n_ = 0;
};

void process(std::span<const adc_sampler::Sample> samples, sigproc::PlateauSorter &sorter,
             Snapshot &snap)
{
    // First the reference, so that NTC1 is ratiometric within the same frame.
    Mean vref;
    for (const auto &s : samples) {
        if (s.channel == board::kAdcVrefHalf) {
            vref.add(s.volts * board::kVrefDivider);
        }
    }
    snap.v24_v = vref.value_or(snap.v24_v);

    Mean ef1, pressure, probe;
    bool probe_saturated = false;
    for (const auto &s : samples) {
        switch (s.channel) {
        case board::kAdcNtc1:
            // Without a reference the ratio is not finite and the sorter restarts.
            sorter.push(s.t_us, snap.v24_v > 0.0f ? s.volts / snap.v24_v : NAN);
            break;
        case board::kAdcEf1:
            ef1.add(s.volts);
            break;
        case board::kAdcPressure:
            pressure.add(s.volts);
            break;
        case board::kAdcProbe:
            probe.add(s.volts);
            probe_saturated |= s.saturated;
            break;
        default:
            break;
        }
    }
    snap.ef1_v = ef1.value_or(snap.ef1_v);
    snap.pressure_v = pressure.value_or(snap.pressure_v);
    snap.probe_v = probe.value_or(snap.probe_v);
    snap.probe_saturated = probe_saturated;
}

void task(void *)
{
    // Static to keep them off the task stack. Only this task enters the function.
    static constinit adc_sampler::Frame frame{};
    static constinit sigproc::PlateauSorter sorter;
    Snapshot snap;

    ESP_ERROR_CHECK(adc_sampler::init());
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));

    for (;;) {
        size_t count = 0;
        const esp_err_t err = adc_sampler::read(frame, count, kReadTimeoutMs);
        esp_task_wdt_reset();

        // If the ADC stalls, t_us stays old and readers see stale data.
        if (err == ESP_OK && count > 0) {
            process({frame.data(), count}, sorter, snap);
            snap.t_us = esp_timer_get_time();
        }
        if (sorter.lost(esp_timer_get_time())) {
            snap.ntc1.reset();
        } else {
            snap.ntc1 = sorter.reading();
        }
        s_snapshot.write(snap);
    }
}

}  // namespace

esp_err_t start()
{
    constexpr auto &t = layout::kAdc;
    const BaseType_t ok = xTaskCreatePinnedToCore(task, t.name, t.stack_bytes, nullptr, t.priority,
                                                  nullptr, t.core);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

Snapshot snapshot()
{
    return s_snapshot.read();
}

}  // namespace adc_task
