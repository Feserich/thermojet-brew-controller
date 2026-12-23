#include "raw_capture.hpp"

#include <atomic>

#include "board_nano_esp32.hpp"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace raw {

namespace {

constexpr size_t kMaxAnalog = kDurationMs * adc_sampler::kChannels + 2 * adc_sampler::kFrameSamples;
constexpr uint32_t kSettleMs = 20;  // longer than one call of edge() or analog() on the other core

constexpr gpio_num_t kPins[kSignals] = {
    board::kPinZc, board::kPinWPump, board::kPinPHeaterReq, board::kPinEf1Dig, board::kPinFlow,
};

constinit std::atomic<Recording *> s_active{nullptr};

}  // namespace

void Deleter::operator()(Recording *r) const
{
    heap_caps_free(r->analog);
    heap_caps_free(r);
}

Ptr record()
{
    // Internal RAM, because the ISRs write to it.
    Ptr r{static_cast<Recording *>(
        heap_caps_calloc(1, sizeof(Recording), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))};
    if (!r) {
        return nullptr;
    }
    r->analog = static_cast<Recording::Analog *>(heap_caps_calloc(
        kMaxAnalog, sizeof(Recording::Analog), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!r->analog) {
        return nullptr;
    }
    for (size_t i = 0; i < kSignals; i++) {
        r->signals[i].first_level = gpio_get_level(kPins[i]) != 0;
    }
    r->t0_us = esp_timer_get_time();

    s_active.store(r.get(), std::memory_order_release);
    vTaskDelay(pdMS_TO_TICKS(kDurationMs));
    s_active.store(nullptr, std::memory_order_release);
    vTaskDelay(pdMS_TO_TICKS(kSettleMs));
    return r;
}

void IRAM_ATTR edge(Signal signal, bool level)
{
    Recording *r = s_active.load(std::memory_order_acquire);
    if (!r) {
        return;
    }
    Recording::Edges &e = r->signals[static_cast<size_t>(signal)];
    if (e.count < kMaxEdges) {
        const uint32_t t = static_cast<uint32_t>(esp_timer_get_time() - r->t0_us);
        e.edges[e.count] = t << 1 | (level ? 1u : 0u);
        e.count = e.count + 1;
    }
}

void analog(std::span<const adc_sampler::Sample> samples)
{
    Recording *r = s_active.load(std::memory_order_acquire);
    if (!r) {
        return;
    }
    for (const auto &s : samples) {
        if (s.t_us >= r->t0_us && r->analog_count < kMaxAnalog) {
            r->analog[r->analog_count++] = {static_cast<uint32_t>(s.t_us - r->t0_us), s.channel, s.volts};
        }
    }
}

}  // namespace raw
