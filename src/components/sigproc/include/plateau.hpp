#pragma once

#include <cstdint>
#include <optional>

namespace sigproc {

// One NTC1 reading: a complete state A plateau.
struct PlateauReading {
    uint32_t count = 0;     // accepted state A plateaus so far
    int64_t t_us = 0;       // centre of the plateau
    float ratio = 0;        // mean r in state A
    float ratio_sd = 0;     // standard deviation of r within the plateau
    uint32_t samples = 0;
    int32_t length_us = 0;  // plateau length edge to edge: the STM32's sampling rhythm
    float ratio_b = 0;      // last state B mean, cold-start plausibility only
};

// NTC1 plateau sorter (docs/firmware_plan.md §6.1). The STM32 alternates two pull-down states at
// about 8 Hz. The sorter averages each plateau on its own and identifies state A, the lower one,
// where R138 is driven low. Input: ratio r = V20 / V24 at about 1 kHz.
class PlateauSorter {
public:
    // Feed one sample. Returns true if reading() holds a new state A plateau.
    bool push(int64_t t_us, float r);

    // Latest state A plateau, even if it is old. Empty before the first one.
    std::optional<PlateauReading> reading() const;

    // True if the plateaus have not alternated properly for more than 500 ms (NTC1_SORT_LOST).
    bool lost(int64_t now_us) const;

private:
    enum class State : uint8_t { Unknown, A, B };

    struct Sample {
        int64_t t_us = 0;
        float r = 0;
    };

    void restart();
    void accumulate(float r);
    bool finish(int64_t t_end);

    PlateauReading out_;

    // Last two samples, held back until they are known not to belong to an edge.
    Sample newest_;
    Sample older_;
    uint8_t held_ = 0;

    // Current plateau
    std::optional<int64_t> t_edge_;  // its start, if that was seen
    bool settling_ = false;
    uint32_t n_ = 0;
    float mean_ = 0;
    float m2_ = 0;

    // Previous plateau
    std::optional<float> prev_mean_;
    State prev_state_ = State::Unknown;

    std::optional<int64_t> t_good_;  // last proper alternation
};

}  // namespace sigproc
