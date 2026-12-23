#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace sigproc {

// Calibration of the flow meter: count the pulses while water runs into a cup on a scale.
class FlowCalibration {
public:
    static constexpr size_t kMaxRuns = 8;
    static constexpr uint32_t kMinPulses = 20;  // fewer cannot be a real run

    struct Run {
        uint32_t pulses;
        float grams;
        float ppml() const { return static_cast<float>(pulses) / grams; }  // 1 g = 1 ml
    };

    // `total`: pulse counter of the flow meter. A second start() begins the run again.
    void start(uint32_t total) { start_ = total; }
    bool running() const { return start_.has_value(); }
    uint32_t pulses(uint32_t total) const { return start_ ? total - *start_ : 0; }

    // False, and the run goes on, if no run is active, the values are not plausible or there are
    // already kMaxRuns.
    bool stop(uint32_t total, float grams);

    void remove_last();

    std::span<const Run> runs() const { return std::span(runs_).first(count_); }

    // Mean of the runs. Empty without runs.
    std::optional<float> ppml() const;

private:
    std::optional<uint32_t> start_;
    std::array<Run, kMaxRuns> runs_{};
    size_t count_ = 0;
};

}  // namespace sigproc
