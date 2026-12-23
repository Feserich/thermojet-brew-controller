// Task layout: docs/firmware_plan.md §4.1. Core 1 is reserved for control.
#pragma once

#include <cstdint>

#include "freertos/FreeRTOS.h"

namespace layout {

inline constexpr BaseType_t kCoreService = 0;
inline constexpr BaseType_t kCoreControl = 1;

struct Task {
    const char *name;
    BaseType_t core;
    UBaseType_t priority;
    uint32_t stack_bytes;
};

inline constexpr Task kCtl{"ctl", kCoreControl, 20, 4096};
inline constexpr Task kAdc{"adc", kCoreControl, 18, 4096};
inline constexpr Task kLog{"log", kCoreService, 10, 6144};
inline constexpr Task kHealth{"health", kCoreService, 2, 6144};  // printf with floats

}  // namespace layout
