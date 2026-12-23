#pragma once

#include <cstdint>

namespace sigproc {

enum class ZcMode : uint8_t {
    Unlocked,
    Square,  // one cycle per mains period, both edges are crossings
    Pulse,   // one pulse per half-wave, the rising edge is the crossing
};

// Mains zero-cross decoder for the 50/60 signal. Its waveform is not known yet [P1], so both
// plausible forms (ZcMode) are detected from the rising-edge period.
// A square wave whose edges are too unevenly spaced to be both crossings does not lock: it would
// otherwise give one crossing per mains period, with the right frequency but half of the half-waves.
// The fixed offset between edge and true crossing is not corrected here.
// Integer only: runs in the capture ISR. Times are free-running 32-bit ticks.
class ZcDecoder {
public:
    constexpr explicit ZcDecoder(uint32_t ticks_hz)
        : square_min_(ticks_hz / kMainsHzMax),
          square_max_(ticks_hz / kMainsHzMin),
          pulse_min_(ticks_hz / (2 * kMainsHzMax)),
          pulse_max_(ticks_hz / (2 * kMainsHzMin)),
          edge_min_(ticks_hz / kEdgeMinHz)
    {
    }

    // Feed one edge. Returns true if it is a zero crossing (never while unlocked).
    bool edge(uint32_t t, bool rising);

    // Half-wave length in ticks, 0 while unlocked.
    uint32_t half_period() const;

    ZcMode mode() const;

    // Half-wave polarity. In ZcMode::Pulse only its alternation is meaningful.
    bool parity() const;

private:
    // Lock range is wider than the 45-65 Hz fault limit, so an off-range mains is still measured.
    static constexpr uint32_t kMainsHzMin = 40;
    static constexpr uint32_t kMainsHzMax = 70;
    static constexpr uint32_t kEdgeMinHz = 10000;  // edges closer than 100 us are bounce

    // `high`: high time within the period
    ZcMode classify(uint32_t period, uint32_t high) const;
    void on_period(uint32_t period, uint32_t high);

    uint32_t square_min_, square_max_, pulse_min_, pulse_max_, edge_min_;

    ZcMode mode_ = ZcMode::Unlocked;
    ZcMode candidate_ = ZcMode::Unlocked;
    uint32_t last_edge_ = 0;
    uint32_t last_rise_ = 0;
    uint32_t last_cross_ = 0;
    uint32_t period_ = 0;  // smoothed rising-edge period
    uint8_t bad_ = 0;      // consecutive implausible periods while locked
    bool level_ = false;
    bool have_edge_ = false;
    bool have_rise_ = false;
    bool have_cross_ = false;
    bool parity_ = false;
};

}  // namespace sigproc
