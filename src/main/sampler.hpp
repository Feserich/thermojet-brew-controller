#pragma once

#include <optional>

#include "sample.hpp"
#include "trigger.hpp"

#include "inputs.hpp"
#include "mean.hpp"

// Turns the inputs of every half-wave into log samples at 20 Hz. No ESP-IDF: also built by
// src/test/host.
class Sampler {
public:
    // Call it for every control step. Empty if no sample is due.
    std::optional<brewlog::Sample> step(const ctl::Inputs &in);

private:
    brewlog::SampleClock clock_;
    // At the last sample
    uint32_t halfwaves_ = 0;
    uint32_t zc_timeouts_ = 0;
    // Since the last sample
    sigproc::Mean pump_power_;
    sigproc::Mean ef1_duty_;
};
