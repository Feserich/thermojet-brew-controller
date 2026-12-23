#pragma once

#include <cstdint>

namespace sigproc {

// Activity of one active-low sense line (W_PUMP, P_HEATER) within one mains half-wave.
struct SenseRecord {
    // A sentinel instead of std::optional: this is filled in an ISR, and the std::optional
    // methods are not guaranteed to be in IRAM.
    static constexpr uint32_t kNoEdge = UINT32_MAX;

    uint32_t len = 0;          // half-wave length
    uint32_t low = 0;          // total time low (= active)
    uint32_t delay = kNoEdge;  // crossing -> first falling edge
    uint32_t tail = 0;         // time still low from the previous half-wave
    uint32_t lead = 0;         // time already low before the crossing, at most one half-wave
};

// Integer only: runs in the capture ISRs.
class HalfwaveSense {
public:
    // Start over at time t with the given line level.
    void reset(uint32_t t, bool low);

    void edge(uint32_t t, bool low);

    // End the half-wave at crossing t, return its record and start the next one.
    SenseRecord close(uint32_t t);

private:
    uint32_t t_start_ = 0;
    uint32_t t_low_ = 0;
    bool low_ = false;
    bool in_tail_ = false;
    SenseRecord rec_;
};

// True if a triac was gated in this half-wave. Integer only: runs in the capture ISR.
bool fired(const SenseRecord &rec, uint32_t half_period);

// Relative pump power (0..1) of a phase-angle controlled half-wave.
float pump_power(const SenseRecord &rec, uint32_t half_period);

}  // namespace sigproc
