#include "sample.hpp"

#include <array>

namespace brewlog {

namespace {

constexpr std::array kFields = {
    //    name             unit    type       offset                             decimals
    Field{"t_ms", "ms", Type::U32, offsetof(Sample, t_ms), 0},
    Field{"flow_pulses", "", Type::U32, offsetof(Sample, flow_pulses), 0},
    Field{"flow_hz", "1/s", Type::F32, offsetof(Sample, flow_hz), 3},
    Field{"flow_ml_s", "ml/s", Type::F32, offsetof(Sample, flow_ml_s), 3},
    Field{"pump_power", "", Type::F32, offsetof(Sample, pump_power), 4},
    Field{"pump_delay_ms", "ms", Type::F32, offsetof(Sample, pump_delay_ms), 3},
    Field{"pump_low_ms", "ms", Type::F32, offsetof(Sample, pump_low_ms), 3},
    Field{"heater_duty_1s", "", Type::F32, offsetof(Sample, heater_duty_1s), 3},
    Field{"mains_hz", "Hz", Type::F32, offsetof(Sample, mains_hz), 3},
    Field{"ntc1_c", "degC", Type::F32, offsetof(Sample, ntc1_c), 3},
    Field{"puck_c", "degC", Type::F32, offsetof(Sample, puck_c), 3},
    Field{"ntc1_ohm", "ohm", Type::F32, offsetof(Sample, ntc1_ohm), 1},
    Field{"ntc1_ratio_sd", "", Type::F32, offsetof(Sample, ntc1_ratio_sd), 6},
    Field{"ntc1_ratio_b", "", Type::F32, offsetof(Sample, ntc1_ratio_b), 5},
    Field{"ntc1_plateau_ms", "ms", Type::F32, offsetof(Sample, ntc1_plateau_ms), 2},
    Field{"ntc1_age_ms", "ms", Type::F32, offsetof(Sample, ntc1_age_ms), 1},
    Field{"probe_c", "degC", Type::F32, offsetof(Sample, probe_c), 3},
    Field{"ef1_duty", "", Type::F32, offsetof(Sample, ef1_duty), 5},
    Field{"ef1_hz", "Hz", Type::F32, offsetof(Sample, ef1_hz), 2},
    Field{"ef1_v", "V", Type::F32, offsetof(Sample, ef1_v), 4},
    Field{"pressure_v", "V", Type::F32, offsetof(Sample, pressure_v), 4},
    Field{"v24_v", "V", Type::F32, offsetof(Sample, v24_v), 4},
    Field{"zc_raw_hz", "Hz", Type::F32, offsetof(Sample, zc_raw_hz), 2},
    Field{"zc_raw_duty", "", Type::F32, offsetof(Sample, zc_raw_duty), 4},
    Field{"heater_delay_ms", "ms", Type::F32, offsetof(Sample, heater_delay_ms), 3},
    Field{"sol1", "", Type::U8, offsetof(Sample, sol1), 0},
    Field{"halfwaves", "", Type::U8, offsetof(Sample, halfwaves), 0},
    Field{"stm32_mask", "", Type::U8, offsetof(Sample, stm32_mask), 0},
    Field{"ntc1_samples", "", Type::U8, offsetof(Sample, ntc1_samples), 0},
    Field{"pump_mask", "", Type::U8, offsetof(Sample, pump_mask), 0},
    Field{"zc_mode", "", Type::U8, offsetof(Sample, zc_mode), 0},
    Field{"zc_parity", "", Type::U8, offsetof(Sample, zc_parity), 0},
    Field{"zc_timeouts", "", Type::U8, offsetof(Sample, zc_timeouts), 0},
};

constexpr bool complete()
{
    size_t offset = 0;
    for (const Field &f : kFields) {
        if (f.offset != offset) {
            return false;
        }
        offset += size_of(f.type);
    }
    return offset == sizeof(Sample);
}
static_assert(complete(), "the table does not match the struct");

const char *name(Type type)
{
    switch (type) {
    case Type::U8:
        return "u8";
    case Type::U32:
        return "u32";
    case Type::F32:
        break;
    }
    return "f32";
}

}  // namespace

std::span<const Field> fields()
{
    return kFields;
}

json::Ptr fields_json()
{
    json::Ptr root{cJSON_CreateArray()};
    for (const Field &f : kFields) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddItemToArray(root.get(), o);
        // The names come from string literals, so data() is terminated.
        cJSON_AddStringToObject(o, "name", f.name.data());
        cJSON_AddStringToObject(o, "unit", f.unit.data());
        cJSON_AddStringToObject(o, "type", name(f.type));
        cJSON_AddNumberToObject(o, "decimals", f.decimals);
    }
    return root;
}

}  // namespace brewlog
