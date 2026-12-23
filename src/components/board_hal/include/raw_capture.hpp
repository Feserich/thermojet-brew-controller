#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "adc_sampler.hpp"

// Records every edge of the digital inputs and every ADC sample for a short time. To look at
// waveforms in the machine, where neither a console nor a scope is connected.
namespace raw {

enum class Signal : uint8_t { Zc, Pump, Heater, Ef1, Flow };
inline constexpr size_t kSignals = 5;
inline constexpr const char *kSignalNames[kSignals] = {"zc", "pump", "heater", "ef1", "flow"};

// Per signal, so that a fast one cannot displace the others. Its recording just ends earlier.
inline constexpr size_t kMaxEdges = 1024;

inline constexpr uint32_t kDurationMs = 2000;

// Plain arrays: std::array methods are not guaranteed to be in IRAM.
struct Recording {
    struct Edges {
        bool first_level;          // at the start of the recording
        uint32_t count;
        uint32_t edges[kMaxEdges];  // time since the start in us << 1 | level at the pin
    };
    struct Analog {
        uint32_t t_us;  // since the start
        adc_channel_t channel;
        float volts;    // at the pin
    };

    int64_t t0_us;
    Edges signals[kSignals];
    size_t analog_count;
    Analog *analog;
};

struct Deleter {
    void operator()(Recording *r) const;
};
using Ptr = std::unique_ptr<Recording, Deleter>;

// Blocks for kDurationMs. Null if there is not enough memory. Only from one task at a time.
Ptr record();

// For the capture ISRs and the `adc` task. They do nothing while no recording is running.
void edge(Signal signal, bool level);
void analog(std::span<const adc_sampler::Sample> samples);

}  // namespace raw
