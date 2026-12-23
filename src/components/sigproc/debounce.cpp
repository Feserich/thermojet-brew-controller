#include "debounce.hpp"

namespace sigproc {

bool Debouncer::update(bool raw, int64_t now_us)
{
    if (raw == state_) {
        pending_ = false;
    } else if (!pending_) {
        pending_ = true;
        since_us_ = now_us;
    } else if (now_us - since_us_ >= hold_us_) {
        state_ = raw;
        pending_ = false;
    }
    return state_;
}

}  // namespace sigproc
