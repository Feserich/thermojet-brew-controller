#pragma once

#include <cstdint>
#include <optional>

#include "debounce.hpp"

namespace sigproc {

// SOL1 = brew active. The input is active low behind a divider, so without the 12 V of the machine
// (bench, only USB connected) it reads as active. It therefore only counts while the harness +3.3 V
// is there, which comes from the same power supply.
class BrewInput {
public:
    static constexpr float kMinReferenceV = 2.5f;
    static constexpr int64_t kDebounceUs = 20'000;

    // `reference_v`: harness +3.3 V, empty = no current reading, the last one still applies.
    bool update(bool sol1_active, std::optional<float> reference_v, int64_t now_us);

private:
    bool powered_ = false;
    Debouncer debounce_{kDebounceUs, false};
};

}  // namespace sigproc
