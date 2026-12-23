#include "params.hpp"

#include <algorithm>
#include <array>

namespace config {

namespace {

constexpr std::array kFields = {
    //    group  name             unit      member                   min       max
    Field{"cal", "ntc1_beta_k", "K", &Params::ntc1_beta_k, 2000.0f, 6000.0f},
    Field{"cal", "ntc1_r25_ohm", "ohm", &Params::ntc1_r25_ohm, 1000.0f, 500000.0f},
    Field{"cal", "ntc1_map_offset", "K", &Params::ntc1_map_offset, -30.0f, 30.0f},
    Field{"cal", "ntc1_map_slope", "K/K", &Params::ntc1_map_slope, -0.5f, 0.5f},
    Field{"cal", "ntc1_map_curve", "1/K", &Params::ntc1_map_curve, -0.01f, 0.01f},
    Field{"cal", "probe_beta_k", "K", &Params::probe_beta_k, 2000.0f, 6000.0f},
    Field{"cal", "probe_r25_ohm", "ohm", &Params::probe_r25_ohm, 1000.0f, 500000.0f},
    Field{"cal", "probe_vref_v", "V", &Params::probe_vref_v, 3.0f, 3.6f},
    Field{"cal", "flow_ppml", "1/ml", &Params::flow_ppml, 0.0f, 100.0f},
};

static_assert(std::ranges::all_of(kFields,
                                  [](const Field &f) { return f.accepts(f.default_value()); }),
              "default out of range");

}  // namespace

std::span<const Field> fields()
{
    return kFields;
}

const Field *find_field(std::string_view group, std::string_view name)
{
    const auto it = std::ranges::find_if(
        kFields, [&](const Field &f) { return f.group == group && f.name == name; });
    return it != kFields.end() ? &*it : nullptr;
}

bool valid(const Params &p)
{
    return std::ranges::all_of(kFields, [&](const Field &f) { return f.accepts(p.*f.member); });
}

}  // namespace config
