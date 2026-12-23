#pragma once

#include <cstdint>
#include <optional>

namespace sigproc {

struct PulseReading {
    uint32_t count = 0;   // accepted reference edges
    uint32_t period = 0;  // last full cycle in ticks, 0 = unknown
    uint32_t width = 0;   // reference edge -> opposite edge within that cycle, in ticks
    int64_t t_us = 0;     // time of the last reference edge

    // Width / period.
    std::optional<float> duty() const;

    // Rate from the last period, bounded by 1/age so that it decays to zero when the pulses stop.
    // 0 if no period is known.
    float rate_hz(uint32_t ticks_hz, int64_t now_us) const;
};

// Period and pulse width of a repetitive signal (EF1, FLOW, raw 50/60).
// Integer only: runs in the capture ISRs.
class PulseMeter {
public:
    // Cycles shorter than min_period ticks are ignored as glitches.
    constexpr explicit PulseMeter(uint32_t min_period = 0) : min_period_(min_period) {}

    // Feed one edge, `ref` marks the reference polarity. Returns true if reading() was updated.
    // now_us detects gaps that are too long for the 32-bit tick counter.
    bool edge(uint32_t t, bool ref, int64_t now_us);

    const PulseReading &reading() const;

private:
    uint32_t min_period_;
    uint32_t last_ref_ = 0;
    uint32_t width_ = 0;
    PulseReading out_;
};

}  // namespace sigproc
