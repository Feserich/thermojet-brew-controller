#include "console_dump.hpp"

#include <cinttypes>
#include <cmath>
#include <cstdio>

#include "ctl.hpp"

namespace {

const char *name(sigproc::ZcMode mode)
{
    switch (mode) {
    case sigproc::ZcMode::Square:
        return "square";
    case sigproc::ZcMode::Pulse:
        return "pulse";
    case sigproc::ZcMode::Unlocked:
        break;
    }
    return "unlocked";
}

// Unavailable values print as "nan".
float num(const std::optional<float> &x)
{
    return x.value_or(NAN);
}

float percent(const std::optional<float> &x)
{
    return num(x) * 100.0f;
}

void print_mains(const ctl::Inputs &in)
{
    if (in.mains) {
        const auto &m = *in.mains;
        printf("mains  %s %.2f Hz (%s), latency %" PRIu32 " us (max %" PRIu32 ")",
               m.in_range ? "ok" : "OUT OF RANGE", m.hz, name(m.zc_mode), m.latency_us,
               m.latency_max_us);
    } else {
        printf("mains  LOST");
    }
    printf(", raw %.2f Hz high %.1f %%, half-waves %" PRIu32 ", timeouts %" PRIu32 "\n",
           in.zc_raw_hz, percent(in.zc_raw_duty), in.halfwaves, in.zc_timeouts);
}

void print_stm32(const ctl::Inputs &in)
{
    printf("stm32  SOL1 %s", in.brewing ? "ON" : "off");
    if (in.mains) {
        const auto &m = *in.mains;
        printf(", pump %.1f %% (delay %.2f ms, low %.2f ms), heater 1s %.1f %% 10s %.1f %% "
               "(on at %.2f ms, history %08" PRIx32 ")",
               m.pump_power * 100.0f, num(m.pump_delay_ms), m.pump_low_ms,
               percent(m.heater_duty_1s), percent(m.heater_duty_10s), num(m.heater_delay_ms),
               m.heater_history);
    } else {
        printf(", pump and heater unknown without mains");
    }
    printf("\n");
}

void print_analog(const ctl::Analog &a)
{
    if (a.ntc1) {
        const auto &n = *a.ntc1;
        printf("ntc1   ok %.2f C (puck %.2f C), %.0f ohm, A %.4f (sd %.4f, n %" PRIu32 "), B %.4f, "
               "plateau %.1f ms, age %.0f ms\n",
               num(n.temp_c), num(n.puck_c), num(n.r_ohm), n.ratio, n.ratio_sd, n.samples, n.ratio_b,
               n.plateau_ms, n.age_ms);
    } else {
        printf("ntc1   LOST\n");
    }
    printf("analog V24 %.3f V, EF1 average %.3f V, pressure %.3f V, probe %.3f V ", a.v24_v,
           a.ef1_v, a.pressure_v, a.probe_v);
    if (a.probe) {
        printf("%.2f C\n", num(a.probe->temp_c));
    } else {
        printf("(not connected)\n");
    }
}

}  // namespace

void console_dump_inputs()
{
    const ctl::Inputs in = ctl::inputs();

    printf("--- t=%.2f s\n", static_cast<double>(in.t_us) * 1e-6);
    print_mains(in);
    print_stm32(in);
    if (in.ef1) {
        printf("ef1    ok %.1f Hz, high %.2f %%\n", in.ef1->hz, percent(in.ef1->duty));
    } else {
        printf("ef1    LOST\n");
    }
    printf("flow   %" PRIu32 " pulses, %.2f pulses/s\n", in.flow_pulses, in.flow_hz);
    if (in.analog) {
        print_analog(*in.analog);
    } else {
        printf("analog STALE\n");
    }
}
