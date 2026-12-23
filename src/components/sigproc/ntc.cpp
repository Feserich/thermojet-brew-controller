#include "ntc.hpp"

#include <cmath>

namespace sigproc {

namespace {

constexpr float kKelvinOffset = 273.15f;
constexpr float kT25K = 298.15f;

bool positive_finite(float x)
{
    return std::isfinite(x) && x > 0.0f;
}

bool in_open_unit_interval(float x)
{
    return x > 0.0f && x < 1.0f;  // false for NAN
}

}  // namespace

std::optional<float> ntc_temp_c(float r_ohm, const NtcParams &p)
{
    if (!positive_finite(r_ohm) || !positive_finite(p.beta_k) || !positive_finite(p.r25_ohm)) {
        return std::nullopt;
    }
    return 1.0f / (1.0f / kT25K + std::log(r_ohm / p.r25_ohm) / p.beta_k) - kKelvinOffset;
}

std::optional<float> ntc_r_high_side(float ratio, float r_pd_ohm)
{
    if (!in_open_unit_interval(ratio)) {
        return std::nullopt;
    }
    return r_pd_ohm * (1.0f - ratio) / ratio;
}

std::optional<float> ntc_r_low_side(float ratio, float r_pu_ohm)
{
    if (!in_open_unit_interval(ratio)) {
        return std::nullopt;
    }
    return r_pu_ohm * ratio / (1.0f - ratio);
}

}  // namespace sigproc
