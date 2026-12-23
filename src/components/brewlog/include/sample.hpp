#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

#include "json.hpp"

namespace brewlog {

inline constexpr float kUnavailable = std::numeric_limits<float>::quiet_NaN();

// One log sample, 20 per second. This is the binary form in the log files and on the WebSocket.
// Values that are not available are NAN. To add one: a member here and a line in the table in
// sample.cpp. Old files stay readable, because each file contains its own field list.
struct Sample {
    uint32_t t_ms = 0;  // since boot, must stay the first field
    uint32_t flow_pulses = 0;

    float flow_hz = kUnavailable;
    float flow_ml_s = kUnavailable;
    float pump_power = kUnavailable;     // mean of the half-waves since the previous sample
    float pump_delay_ms = kUnavailable;  // newest half-wave
    float pump_low_ms = kUnavailable;    // newest half-wave
    float heater_duty_1s = kUnavailable;
    float mains_hz = kUnavailable;
    float ntc1_c = kUnavailable;
    float puck_c = kUnavailable;  // from NTC1 with the calibration map
    float ntc1_ohm = kUnavailable;
    float ntc1_ratio_sd = kUnavailable;
    float ntc1_ratio_b = kUnavailable;
    float ntc1_plateau_ms = kUnavailable;
    float ntc1_age_ms = kUnavailable;
    float probe_c = kUnavailable;
    float ef1_duty = kUnavailable;  // mean since the previous sample
    float ef1_hz = kUnavailable;
    float ef1_v = kUnavailable;
    float pressure_v = kUnavailable;
    float v24_v = kUnavailable;
    float zc_raw_hz = kUnavailable;    // 50/60 as captured, also while the decoder is not locked
    float zc_raw_duty = kUnavailable;
    float heater_delay_ms = kUnavailable;  // crossing to request, if it was switched on in the
                                           // newest half-wave

    uint8_t sol1 = 0;          // 1 = brewing
    uint8_t halfwaves = 0;     // since the previous sample, 0 = no mains
    uint8_t stm32_mask = 0;    // STM32 heater request in these half-waves, bit 0 = newest
    uint8_t ntc1_samples = 0;  // ADC samples in the NTC1 plateau
    uint8_t pump_mask = 0;     // pump triac gated in these half-waves, bit 0 = newest
    uint8_t zc_mode = 0;       // sigproc::ZcMode: 0 = not locked, 1 = square, 2 = pulse
    uint8_t zc_parity = 0;     // polarity of the newest half-wave
    uint8_t zc_timeouts = 0;   // 30 ms periods without a crossing since the previous sample
};
static_assert(sizeof(Sample) == 108);

enum class Type : uint8_t { U8, U32, F32 };

constexpr size_t size_of(Type type)
{
    return type == Type::U8 ? 1 : 4;
}

struct Field {
    std::string_view name;
    std::string_view unit;
    Type type;
    size_t offset;
    int decimals;  // in the CSV export
};

// All members of Sample in memory order, without gaps.
std::span<const Field> fields();

// [{"name", "unit", "type": "u8"|"u32"|"f32", "decimals"}, ...]. The values are little-endian and
// follow each other without gaps.
json::Ptr fields_json();

}  // namespace brewlog
