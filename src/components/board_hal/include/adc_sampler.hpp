#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "hal/adc_types.h"

// ADC1 continuous sampling of the five analog inputs, 1 kHz each, DMA frames of 10 ms.
namespace adc_sampler {

inline constexpr size_t kChannels = 5;
inline constexpr size_t kFrameSamples = 50;  // all channels together

struct Sample {
    int64_t t_us;
    adc_channel_t channel;
    float volts;     // at the pin, eFuse calibrated
    bool saturated;  // at the end of the ADC range, volts is a lower bound
};

using Frame = std::array<Sample, kFrameSamples>;

// Call it on the core that shall serve the DMA interrupt.
esp_err_t init();

// Wait for the next frame, `count` samples of it are valid.
esp_err_t read(Frame &out, size_t &count, uint32_t timeout_ms);

}  // namespace adc_sampler
