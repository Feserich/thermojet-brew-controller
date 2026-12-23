#include "trigger.hpp"

#include <algorithm>

namespace brewlog {

bool SampleClock::due(int64_t now_us)
{
    if (now_us < next_us_ - kToleranceUs) {
        return false;
    }
    next_us_ += kPeriodUs;
    if (next_us_ <= now_us) {  // first call, or late by a whole period: do not catch up
        next_us_ = now_us + kPeriodUs;
    }
    return true;
}

void BrewTrigger::start(uint32_t index, uint32_t t_ms)
{
    state_ = State::Brew;
    current_ = {};
    current_.first = index - std::min(index, kPreRollSamples);
    current_.start_ms = t_ms;
}

Recording BrewTrigger::finish(uint32_t end)
{
    current_.end = end;
    return current_;
}

BrewTrigger::Result BrewTrigger::push(uint32_t index, const Sample &s)
{
    const bool on = s.sol1 != 0;
    Result result;
    switch (state_) {
    case State::Idle:
        if (on) {
            start(index, s.t_ms);
            result.started = true;
        }
        break;
    case State::Brew:
        current_.stop_ms = s.t_ms;
        if (!on) {
            state_ = State::Tail;
        } else if (s.t_ms - current_.start_ms >= kMaxBrewMs) {
            state_ = State::TooLong;
            result.finished = finish(index + 1);
        }
        break;
    case State::Tail:
        if (on) {
            result.finished = finish(index);
            start(index, s.t_ms);
            result.started = true;
        } else if (s.t_ms - current_.stop_ms >= kTailMs) {
            state_ = State::Idle;
            result.finished = finish(index + 1);
        }
        break;
    case State::TooLong:
        if (!on) {
            state_ = State::Idle;
        }
        break;
    }
    return result;
}

}  // namespace brewlog
