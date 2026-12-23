#include "plateau.hpp"

#include <cmath>

namespace sigproc {

namespace {
constexpr float kEdgeDelta = 0.05f;     // change of r over two samples
constexpr int64_t kSettleUs = 5000;     // input RC: tau = 1 ms
constexpr int64_t kLengthMinUs = 25000;
constexpr int64_t kLengthMaxUs = 90000;
constexpr int64_t kLostUs = 500000;
constexpr int64_t kSampleGapUs = 5000;  // samples were dropped, start over
}  // namespace

void PlateauSorter::restart()
{
    held_ = 0;
    t_edge_.reset();
    settling_ = false;
    n_ = 0;
    prev_mean_.reset();
    prev_state_ = State::Unknown;
}

void PlateauSorter::accumulate(float r)
{
    if (n_++ == 0) {
        mean_ = r;
        m2_ = 0.0f;
        return;
    }
    const float d = r - mean_;
    mean_ += d / static_cast<float>(n_);
    m2_ += d * (r - mean_);
}

// The current plateau ends at t_end. Returns true for a new state A reading.
bool PlateauSorter::finish(int64_t t_end)
{
    const int64_t length = t_edge_ ? t_end - *t_edge_ : 0;
    if (n_ < 2 || length < kLengthMinUs || length > kLengthMaxUs) {
        prev_mean_.reset();
        prev_state_ = State::Unknown;
        return false;
    }

    State state = State::Unknown;
    if (prev_mean_) {
        state = mean_ < *prev_mean_ ? State::A : State::B;
        if (state == prev_state_) {
            state = State::Unknown;  // not alternating: three different levels
        }
    }
    prev_mean_ = mean_;
    prev_state_ = state;
    if (state == State::Unknown) {
        return false;
    }

    t_good_ = t_end;
    if (state == State::B) {
        out_.ratio_b = mean_;
        return false;
    }
    out_.count++;
    out_.t_us = *t_edge_ + length / 2;
    out_.ratio = mean_;
    out_.ratio_sd = std::sqrt(m2_ / static_cast<float>(n_ - 1));
    out_.samples = n_;
    out_.length_us = static_cast<int32_t>(length);
    return true;
}

bool PlateauSorter::push(int64_t t_us, float r)
{
    if (!std::isfinite(r)) {
        restart();
        return false;
    }
    if (held_ > 0 && (t_us <= newest_.t_us || t_us - newest_.t_us > kSampleGapUs)) {
        restart();
    }

    bool updated = false;
    if (held_ == 2) {
        const bool edge = std::fabs(r - older_.r) > kEdgeDelta;
        if (settling_) {
            if (!edge && t_us - *t_edge_ >= kSettleUs) {
                settling_ = false;
            }
        } else if (edge) {
            // The previous sample may already be on the slope: drop it with this one.
            updated = finish(newest_.t_us);
            settling_ = true;
            t_edge_ = newest_.t_us;
            n_ = 0;
        } else if (!t_edge_ || older_.t_us - *t_edge_ >= kSettleUs) {
            accumulate(older_.r);
        }
    }

    older_ = newest_;
    newest_ = {t_us, r};
    if (held_ < 2) {
        held_++;
    }
    return updated;
}

std::optional<PlateauReading> PlateauSorter::reading() const
{
    if (out_.count == 0) {
        return std::nullopt;
    }
    return out_;
}

bool PlateauSorter::lost(int64_t now_us) const
{
    return !t_good_ || now_us - *t_good_ > kLostUs;
}

}  // namespace sigproc
