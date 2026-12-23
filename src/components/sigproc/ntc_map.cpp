#include "ntc_map.hpp"

#include <algorithm>

namespace sigproc {

std::optional<float> NtcMap::puck_c(float ntc_c) const
{
    if (!calibrated()) {
        return std::nullopt;
    }
    const float x = std::clamp(ntc_c, kMinC, kMaxC) - kRefC;
    return ntc_c + offset_k + (slope + curve * x) * x;
}

std::optional<NtcMap> fit_ntc_map(std::span<const NtcPoint> points)
{
    if (points.empty()) {
        return std::nullopt;
    }
    const float n = static_cast<float>(points.size());
    float mean_x = 0;
    float mean_y = 0;  // of the correction
    for (const NtcPoint &p : points) {
        mean_x += (p.ntc_c - NtcMap::kRefC) / n;
        mean_y += (p.probe_c - p.ntc_c) / n;
    }
    const auto [low, high] = std::ranges::minmax(points, {}, &NtcPoint::ntc_c);
    if (high.ntc_c - low.ntc_c < kMinSpanK) {
        return NtcMap{.offset_k = mean_y};
    }
    float sxx = 0;
    float sxy = 0;
    for (const NtcPoint &p : points) {
        const float dx = p.ntc_c - NtcMap::kRefC - mean_x;
        sxx += dx * dx;
        sxy += dx * (p.probe_c - p.ntc_c - mean_y);
    }
    const float slope = sxy / sxx;
    return NtcMap{.offset_k = mean_y - slope * mean_x, .slope = slope};
}

}  // namespace sigproc
