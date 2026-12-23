#pragma once

#include <optional>

#include "sample.hpp"
#include "trigger.hpp"

#include "ctl.hpp"

// Turns the inputs of every half-wave into log samples at 20 Hz.
class Sampler {
public:
    // Call it for every control step. Empty if no sample is due.
    std::optional<brewlog::Sample> step(const ctl::Inputs &in);

private:
    brewlog::SampleClock clock_;
    uint32_t halfwaves_ = 0;  // at the last sample
};
