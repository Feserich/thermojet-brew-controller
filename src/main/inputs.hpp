#pragma once

#include <cstdint>
#include <optional>

#include "zc.hpp"

// No ESP-IDF: also used by src/test/host.
namespace ctl {

// Decoded 50/60 signal and the STM32 commands that are timed by it.
struct Mains {
    sigproc::ZcMode zc_mode = sigproc::ZcMode::Unlocked;
    bool in_range = false;               // 45-65 Hz
    bool parity = false;
    float hz = 0;
    uint32_t latency_us = 0;             // crossing ISR -> ctl running
    uint32_t latency_max_us = 0;         // maximum of the last 100 to 200 half-waves

    float pump_power = 0;                // 0..1
    uint32_t pump_history = 0;           // triac gated, one bit per half-wave, bit 0 = newest
    std::optional<float> pump_delay_ms;  // crossing -> gate pulse
    float pump_low_ms = 0;

    uint32_t heater_history = 0;           // one bit per half-wave, bit 0 = newest
    std::optional<float> heater_delay_ms;  // crossing -> request switched on in this half-wave
    std::optional<float> heater_duty_1s;
    std::optional<float> heater_duty_10s;
};

struct Ef1 {
    float hz = 0;
    std::optional<float> duty;  // high fraction
};

struct Ntc1 {
    std::optional<float> r_ohm;
    std::optional<float> temp_c;
    std::optional<float> puck_c;  // empty = not calibrated
    float ratio = 0;       // state A
    float ratio_sd = 0;
    float ratio_b = 0;     // state B
    uint32_t samples = 0;
    float plateau_ms = 0;
    float age_ms = 0;
};

struct Probe {
    std::optional<float> temp_c;
};

struct Analog {
    float v24_v = 0;
    float ef1_v = 0;             // average of EF1, cross-check of the capture
    float pressure_v = 0;
    float probe_v = 0;
    std::optional<Ntc1> ntc1;    // empty = plateau sorter not locked
    std::optional<Probe> probe;  // empty = not plugged in
};

// All inputs in physical units, assembled once per half-wave. Empty = not available.
struct Inputs {
    int64_t t_us = 0;
    std::optional<Mains> mains;  // empty = no crossing for 30 ms
    uint32_t halfwaves = 0;      // since boot
    uint32_t zc_timeouts = 0;    // 30 ms periods without a crossing since boot
    float zc_raw_hz = 0;         // waveform as captured, independent of the decoder
    std::optional<float> zc_raw_duty;
    bool brewing = false;        // SOL1, see sigproc::BrewInput
    std::optional<Ef1> ef1;      // empty = no edges for 200 ms
    uint32_t flow_pulses = 0;    // since boot
    float flow_hz = 0;           // pulses/s
    std::optional<float> flow_ml_s;  // empty = flow meter not calibrated
    std::optional<Analog> analog;  // empty = ADC data is stale
};

}  // namespace ctl
