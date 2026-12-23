#pragma once

#include <optional>

namespace sigproc {

// Beta model of an NTC thermistor. Defaults: the spare NTC measured in ice and boiling water
// (docs/hardware_plan.md §2.4).
struct NtcParams {
    float beta_k = 3884.0f;    // beta in K
    float r25_ohm = 48600.0f;  // resistance at 25 degC
};

// Resistance to temperature in degC. Empty if r_ohm or a parameter is not positive and finite.
std::optional<float> ntc_temp_c(float r_ohm, const NtcParams &p);

// NTC between the reference and the ADC node, r_pd to ground (machine NTC1).
// ratio = V_node / V_ref. Empty if the ratio is not inside (0, 1).
std::optional<float> ntc_r_high_side(float ratio, float r_pd_ohm);

// NTC between the ADC node and ground, r_pu to the reference (portafilter probe).
// ratio = V_node / V_ref. Empty if the ratio is not inside (0, 1).
std::optional<float> ntc_r_low_side(float ratio, float r_pu_ohm);

}  // namespace sigproc
