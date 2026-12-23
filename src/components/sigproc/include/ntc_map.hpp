#pragma once

#include <optional>
#include <span>

namespace sigproc {

// Calibration of the machine's NTC1 against the portafilter probe (docs/firmware_plan.md §6.2):
// T_puck = T + offset + slope * x + curve * x^2, with x = T - kRefC.
struct NtcMap {
    static constexpr float kRefC = 93.0f;
    // A fit says nothing outside the calibrated range: there, the correction of the nearest end
    // applies. tools/cal_ntc.py has the same constants.
    static constexpr float kMinC = 80.0f;
    static constexpr float kMaxC = 105.0f;

    float offset_k = 0;
    float slope = 0;
    float curve = 0;

    bool calibrated() const { return offset_k != 0.0f || slope != 0.0f || curve != 0.0f; }

    // Empty if not calibrated.
    std::optional<float> puck_c(float ntc_c) const;
};

struct NtcPoint {
    float ntc_c;
    float probe_c;
};

// Least squares: a line if the points span at least kMinSpanK, otherwise only the offset. Empty
// without points.
inline constexpr float kMinSpanK = 3.0f;
std::optional<NtcMap> fit_ntc_map(std::span<const NtcPoint> points);

}  // namespace sigproc
