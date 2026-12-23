#pragma once

#include <cstdint>
#include <optional>

#include "sample.hpp"

namespace brewlog {

// Picks the half-waves in which a sample is taken: 20 Hz on average, at 50 and at 60 Hz mains.
class SampleClock {
public:
    static constexpr int64_t kPeriodUs = 50'000;

    bool due(int64_t now_us);

private:
    static constexpr int64_t kToleranceUs = 5'000;  // about half a half-wave

    int64_t next_us_ = 0;
};

// The samples of one brew, as numbers of a SampleRing.
struct Recording {
    uint32_t first = 0;
    uint32_t end = 0;       // number after the last sample
    uint32_t start_ms = 0;  // SOL1 on
    uint32_t stop_ms = 0;   // SOL1 off
};

// Cuts the brews out of the stream of samples: 10 s before SOL1 opens until 30 s after it closes.
// The next brew ends this tail early.
class BrewTrigger {
public:
    static constexpr uint32_t kPreRollSamples = 200;
    static constexpr uint32_t kTailMs = 30'000;
    static constexpr uint32_t kMaxBrewMs = 300'000;  // the rest of a longer one is not recorded

    struct Result {
        bool started = false;
        std::optional<Recording> finished;
    };

    // `index`: number of this sample
    Result push(uint32_t index, const Sample &sample);

    // A brew or its tail is being recorded.
    bool recording() const { return state_ == State::Brew || state_ == State::Tail; }

private:
    enum class State : uint8_t { Idle, Brew, Tail, TooLong };

    void start(uint32_t index, uint32_t t_ms);
    Recording finish(uint32_t end);

    State state_ = State::Idle;
    Recording current_;
};

}  // namespace brewlog
