#pragma once

#include <cstdint>

namespace brewlog {

// The system clock starts in 1970 and is set over the network later, or never.
constexpr bool clock_is_set(int64_t unix_s)
{
    return unix_s >= 1'735'689'600;  // 2025-01-01
}

// Unix time of the moment t_ms (since boot), if it is now_unix_s at now_ms. 0 = unknown.
constexpr int64_t unix_time_of(uint32_t t_ms, int64_t now_unix_s, uint32_t now_ms)
{
    // The difference is right even if the counter has wrapped in between.
    return clock_is_set(now_unix_s) ? now_unix_s - (now_ms - t_ms) / 1000 : 0;
}

}  // namespace brewlog
