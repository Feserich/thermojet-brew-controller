#include "duty.hpp"

#include <algorithm>

namespace sigproc {

bool DutyWindow::get(size_t back) const
{
    const size_t i = (pos_ + kLong - back) % kLong;
    return (bits_[i / 8] >> (i % 8)) & 1u;
}

void DutyWindow::reset()
{
    *this = {};
}

void DutyWindow::push(bool on)
{
    // Slots that were never filled are zero, so they can be subtracted as well.
    on_short_ -= get(kShort);
    on_long_ -= get(kLong);
    on_short_ += on;
    on_long_ += on;

    const uint8_t mask = static_cast<uint8_t>(1u << (pos_ % 8));
    if (on) {
        bits_[pos_ / 8] |= mask;
    } else {
        bits_[pos_ / 8] &= static_cast<uint8_t>(~mask);
    }
    pos_ = (pos_ + 1) % kLong;
    count_ = std::min(count_ + 1, kLong);
}

std::optional<float> DutyWindow::short_duty() const
{
    if (count_ == 0) {
        return std::nullopt;
    }
    return static_cast<float>(on_short_) / static_cast<float>(std::min(count_, kShort));
}

std::optional<float> DutyWindow::long_duty() const
{
    if (count_ == 0) {
        return std::nullopt;
    }
    return static_cast<float>(on_long_) / static_cast<float>(count_);
}

}  // namespace sigproc
