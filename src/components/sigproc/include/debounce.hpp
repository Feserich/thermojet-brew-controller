#pragma once

#include <cstdint>

namespace sigproc {

class Debouncer {
public:
    // A new level must be stable for hold_us.
    constexpr Debouncer(int64_t hold_us, bool state) : hold_us_(hold_us), state_(state) {}

    // Returns the debounced state.
    bool update(bool raw, int64_t now_us);

private:
    int64_t hold_us_;
    int64_t since_us_ = 0;  // start of the pending change
    bool state_;
    bool pending_ = false;
};

}  // namespace sigproc
