#include "zc.hpp"

namespace sigproc {

namespace {
constexpr uint8_t kBadLimit = 3;  // a single spike disturbs up to two periods and must not unlock
}

ZcMode ZcDecoder::classify(uint32_t period) const
{
    if (period >= square_min_ && period <= square_max_) {
        return ZcMode::Square;
    }
    if (period >= pulse_min_ && period <= pulse_max_) {
        return ZcMode::Pulse;
    }
    return ZcMode::Unlocked;
}

void ZcDecoder::on_period(uint32_t period)
{
    const ZcMode cls = classify(period);
    const int32_t diff = static_cast<int32_t>(period - period_);

    if (mode_ != ZcMode::Unlocked) {
        if (cls == mode_) {
            period_ += static_cast<uint32_t>(diff / 8);
            bad_ = 0;
        } else if (++bad_ >= kBadLimit) {
            mode_ = ZcMode::Unlocked;
            candidate_ = ZcMode::Unlocked;
        }
        return;
    }

    // Lock after two consecutive periods that agree within 1/16.
    const int32_t tol = static_cast<int32_t>(period_ / 16);
    if (cls != ZcMode::Unlocked && cls == candidate_ && diff <= tol && diff >= -tol) {
        mode_ = cls;
        bad_ = 0;
        have_cross_ = false;
    }
    candidate_ = cls;
    period_ = period;
}

uint32_t ZcDecoder::half_period() const
{
    if (mode_ == ZcMode::Square) {
        return period_ / 2;
    }
    return mode_ == ZcMode::Pulse ? period_ : 0;
}

ZcMode ZcDecoder::mode() const
{
    return mode_;
}

bool ZcDecoder::parity() const
{
    return parity_;
}

bool ZcDecoder::edge(uint32_t t, bool rising)
{
    if (have_edge_ && (rising == level_ || t - last_edge_ < edge_min_)) {
        return false;
    }
    have_edge_ = true;
    last_edge_ = t;
    level_ = rising;

    if (rising) {
        if (have_rise_) {
            on_period(t - last_rise_);
        }
        have_rise_ = true;
        last_rise_ = t;
    }

    if (mode_ == ZcMode::Unlocked || (mode_ == ZcMode::Pulse && !rising)) {
        return false;
    }
    // Reject spikes: a crossing cannot follow the last one within 5/8 of a half-wave. The margin
    // leaves room for the asymmetric duty of an opto threshold.
    const uint32_t half = half_period();
    if (have_cross_ && t - last_cross_ < half / 2 + half / 8) {
        return false;
    }
    have_cross_ = true;
    last_cross_ = t;
    parity_ = mode_ == ZcMode::Square ? rising : !parity_;
    return true;
}

}  // namespace sigproc
