#include "adc_sampler.hpp"

#include "board_nano_esp32.hpp"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_continuous.h"
#include "esp_check.h"
#include "esp_timer.h"

namespace adc_sampler {

namespace {

constexpr char TAG[] = "adc";

constexpr uint32_t kSampleRateHz = kChannels * 1000;
constexpr int64_t kSampleUs = 1'000'000 / kSampleRateHz;
constexpr uint32_t kFrameBytes = kFrameSamples * SOC_ADC_DIGI_RESULT_BYTES;
constexpr uint32_t kPoolFrames = 8;
constexpr adc_atten_t kAtten = ADC_ATTEN_DB_12;
constexpr uint32_t kRawSaturated = 4090;
constexpr int64_t kResyncUs = 20000;  // larger clock error: samples were lost
constexpr int64_t kTrackDiv = 64;     // slow tracking: task jitter must not move the timestamps

constexpr std::array<adc_channel_t, kChannels> kPattern = {
    board::kAdcEf1, board::kAdcNtc1, board::kAdcVrefHalf, board::kAdcPressure, board::kAdcProbe,
};

constinit adc_continuous_handle_t s_adc = nullptr;
constinit adc_cali_handle_t s_cali = nullptr;
constinit int64_t s_t_next = 0;  // time of the next sample

}  // namespace

esp_err_t init()
{
    adc_cali_curve_fitting_config_t cali = {};
    cali.unit_id = ADC_UNIT_1;
    cali.atten = kAtten;
    cali.bitwidth = ADC_BITWIDTH_12;
    ESP_RETURN_ON_ERROR(adc_cali_create_scheme_curve_fitting(&cali, &s_cali), TAG, "calibration");

    adc_continuous_handle_cfg_t handle = {};
    handle.max_store_buf_size = kPoolFrames * kFrameBytes;
    handle.conv_frame_size = kFrameBytes;
    handle.flags.flush_pool = true;
    ESP_RETURN_ON_ERROR(adc_continuous_new_handle(&handle, &s_adc), TAG, "handle");

    std::array<adc_digi_pattern_config_t, kChannels> pattern = {};
    for (size_t i = 0; i < kChannels; i++) {
        pattern[i].atten = kAtten;
        pattern[i].channel = kPattern[i];
        pattern[i].unit = ADC_UNIT_1;
        pattern[i].bit_width = ADC_BITWIDTH_12;
    }
    adc_continuous_config_t cfg = {};
    cfg.pattern_num = pattern.size();
    cfg.adc_pattern = pattern.data();
    cfg.sample_freq_hz = kSampleRateHz;
    cfg.conv_mode = ADC_CONV_SINGLE_UNIT_1;
    cfg.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
    ESP_RETURN_ON_ERROR(adc_continuous_config(s_adc, &cfg), TAG, "config");
    return adc_continuous_start(s_adc);
}

esp_err_t read(Frame &out, size_t &count, uint32_t timeout_ms)
{
    static std::array<adc_digi_output_data_t, kFrameSamples> raw;
    static_assert(sizeof(raw) == kFrameBytes);
    uint32_t bytes = 0;

    count = 0;
    const esp_err_t err = adc_continuous_read(s_adc, reinterpret_cast<uint8_t *>(raw.data()),
                                              kFrameBytes, &bytes, timeout_ms);
    if (err != ESP_OK) {
        return err;
    }

    const size_t n = bytes / sizeof(raw[0]);
    const int64_t error = esp_timer_get_time() - (s_t_next + static_cast<int64_t>(n) * kSampleUs);
    if (error > kResyncUs || error < -kResyncUs) {
        s_t_next += error;
    } else {
        s_t_next += error / kTrackDiv;
    }

    for (size_t i = 0; i < n; i++, s_t_next += kSampleUs) {
        const auto &sample = raw[i].type2;
        int mv = 0;
        if (sample.unit != 0 ||
            adc_cali_raw_to_voltage(s_cali, static_cast<int>(sample.data), &mv) != ESP_OK) {
            continue;
        }
        out[count++] = {
            .t_us = s_t_next,
            .channel = static_cast<adc_channel_t>(sample.channel),
            .volts = static_cast<float>(mv) * 1e-3f,
            .saturated = sample.data >= kRawSaturated,
        };
    }
    return ESP_OK;
}

}  // namespace adc_sampler
