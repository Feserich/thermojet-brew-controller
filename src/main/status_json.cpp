#include "status_json.hpp"

namespace {

// A member of a section that may be missing as a whole.
template <typename Section, typename T>
std::optional<float> get(const std::optional<Section> &section, T Section::*member)
{
    if (!section) {
        return std::nullopt;
    }
    return (*section).*member;
}

}  // namespace

json::Ptr status_json(const ctl::Inputs &in)
{
    json::Ptr root{cJSON_CreateObject()};
    cJSON *o = root.get();
    cJSON_AddStringToObject(o, "mode", "BYPASS");  // the only one in phase 1
    cJSON_AddNumberToObject(o, "uptime_s", static_cast<double>(in.t_us / 1000) * 1e-3);
    cJSON_AddBoolToObject(o, "brewing", in.brewing);

    json::add(o, "mains_hz", get(in.mains, &ctl::Mains::hz));
    json::add(o, "pump_power", get(in.mains, &ctl::Mains::pump_power));
    json::add(o, "heater_duty_1s", get(in.mains, &ctl::Mains::heater_duty_1s));
    json::add(o, "heater_duty_10s", get(in.mains, &ctl::Mains::heater_duty_10s));
    cJSON_AddNumberToObject(o, "zc_timeouts", in.zc_timeouts);

    cJSON_AddNumberToObject(o, "flow_pulses", in.flow_pulses);
    json::add(o, "flow_hz", in.flow_hz);
    json::add(o, "flow_ml_s", in.flow_ml_s);

    json::add(o, "ef1_hz", get(in.ef1, &ctl::Ef1::hz));
    json::add(o, "ef1_duty", get(in.ef1, &ctl::Ef1::duty));

    const auto ntc1 = in.analog ? in.analog->ntc1 : std::nullopt;
    const auto probe = in.analog ? in.analog->probe : std::nullopt;
    json::add(o, "ntc1_c", get(ntc1, &ctl::Ntc1::temp_c));
    json::add(o, "puck_c", get(ntc1, &ctl::Ntc1::puck_c));
    json::add(o, "ntc1_ohm", get(ntc1, &ctl::Ntc1::r_ohm));
    json::add(o, "probe_c", get(probe, &ctl::Probe::temp_c));
    json::add(o, "v24_v", get(in.analog, &ctl::Analog::v24_v));
    json::add(o, "ef1_v", get(in.analog, &ctl::Analog::ef1_v));
    json::add(o, "pressure_v", get(in.analog, &ctl::Analog::pressure_v));
    return root;
}
