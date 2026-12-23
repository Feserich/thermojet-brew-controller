#include "flow_cal.hpp"

#include <cmath>

namespace sigproc {

bool FlowCalibration::stop(uint32_t total, float grams)
{
    if (!start_ || count_ == kMaxRuns || pulses(total) < kMinPulses || !std::isfinite(grams) ||
        grams <= 0.0f) {
        return false;
    }
    runs_[count_++] = {pulses(total), grams};
    start_.reset();
    return true;
}

void FlowCalibration::remove_last()
{
    if (count_ > 0) {
        count_--;
    }
}

std::optional<float> FlowCalibration::ppml() const
{
    if (count_ == 0) {
        return std::nullopt;
    }
    float sum = 0;
    for (const Run &r : runs()) {
        sum += r.ppml();
    }
    return sum / static_cast<float>(count_);
}

}  // namespace sigproc
