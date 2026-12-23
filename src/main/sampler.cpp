#include "sampler.hpp"

#include <algorithm>

namespace {

constexpr uint32_t kMaskBits = 8;

float value(const std::optional<float> &x)
{
    return x.value_or(brewlog::kUnavailable);
}

void add_mains(brewlog::Sample &s, const ctl::Mains &m, uint32_t halfwaves)
{
    const uint32_t n = std::min(halfwaves, kMaskBits);
    s.halfwaves = static_cast<uint8_t>(n);
    const uint32_t mask = (1u << n) - 1;
    s.stm32_mask = static_cast<uint8_t>(m.heater_history & mask);
    s.pump_mask = static_cast<uint8_t>(m.pump_history & mask);
    s.zc_mode = static_cast<uint8_t>(m.zc_mode);
    s.zc_parity = m.parity;
    s.mains_hz = m.hz;
    s.pump_delay_ms = value(m.pump_delay_ms);
    s.pump_low_ms = m.pump_low_ms;
    s.heater_delay_ms = value(m.heater_delay_ms);
    s.heater_duty_1s = value(m.heater_duty_1s);
}

void add_ntc1(brewlog::Sample &s, const ctl::Ntc1 &n)
{
    s.ntc1_c = value(n.temp_c);
    s.puck_c = value(n.puck_c);
    s.ntc1_ohm = value(n.r_ohm);
    s.ntc1_ratio_sd = n.ratio_sd;
    s.ntc1_ratio_b = n.ratio_b;
    s.ntc1_plateau_ms = n.plateau_ms;
    s.ntc1_age_ms = n.age_ms;
    s.ntc1_samples = static_cast<uint8_t>(std::min<uint32_t>(n.samples, UINT8_MAX));
}

}  // namespace

std::optional<brewlog::Sample> Sampler::step(const ctl::Inputs &in)
{
    if (in.mains) {
        pump_power_.add(in.mains->pump_power);
    }
    if (in.ef1 && in.ef1->duty) {
        ef1_duty_.add(*in.ef1->duty);
    }
    if (!clock_.due(in.t_us)) {
        return std::nullopt;
    }
    brewlog::Sample s;
    s.t_ms = static_cast<uint32_t>(in.t_us / 1000);
    s.sol1 = in.brewing;
    s.flow_pulses = in.flow_pulses;
    s.flow_hz = in.flow_hz;
    s.flow_ml_s = value(in.flow_ml_s);
    if (in.mains) {
        add_mains(s, *in.mains, in.halfwaves - halfwaves_);
        s.pump_power = pump_power_.value_or(brewlog::kUnavailable);
    }
    s.zc_raw_hz = in.zc_raw_hz;
    s.zc_raw_duty = value(in.zc_raw_duty);
    s.zc_timeouts = static_cast<uint8_t>(std::min<uint32_t>(in.zc_timeouts - zc_timeouts_, UINT8_MAX));
    if (in.ef1) {
        s.ef1_hz = in.ef1->hz;
        s.ef1_duty = ef1_duty_.value_or(brewlog::kUnavailable);
    }
    if (in.analog) {
        s.ef1_v = in.analog->ef1_v;
        s.pressure_v = in.analog->pressure_v;
        s.v24_v = in.analog->v24_v;
        if (in.analog->ntc1) {
            add_ntc1(s, *in.analog->ntc1);
        }
        if (in.analog->probe) {
            s.probe_c = value(in.analog->probe->temp_c);
        }
    }

    halfwaves_ = in.halfwaves;
    zc_timeouts_ = in.zc_timeouts;
    pump_power_ = {};
    ef1_duty_ = {};
    return s;
}
