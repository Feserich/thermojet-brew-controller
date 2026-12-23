#include "brew_input.hpp"

namespace sigproc {

bool BrewInput::update(bool sol1_active, std::optional<float> reference_v, int64_t now_us)
{
    if (reference_v) {
        powered_ = *reference_v >= kMinReferenceV;
    }
    return debounce_.update(sol1_active && powered_, now_us);
}

}  // namespace sigproc
