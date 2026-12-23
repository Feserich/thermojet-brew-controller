#pragma once

#include <cstdint>
#include <optional>

#include "esp_err.h"

#include "plateau.hpp"

namespace adc_task {

// Analog snapshot, updated with every 10 ms ADC frame. Voltages are frame means at the pin.
struct Snapshot {
    int64_t t_us = 0;       // 0 = no data yet
    float ef1_v = 0;        // RC average of EF1
    float v24_v = 0;        // harness +3.3 V, reference of NTC1
    float pressure_v = 0;
    float probe_v = 0;
    bool probe_saturated = false;
    std::optional<sigproc::PlateauReading> ntc1;  // empty = NTC1_SORT_LOST
};

esp_err_t start();
Snapshot snapshot();

}  // namespace adc_task
