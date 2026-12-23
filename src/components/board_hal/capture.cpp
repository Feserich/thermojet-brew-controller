#include "capture.hpp"

#include "board_nano_esp32.hpp"
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "driver/mcpwm_cap.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_timer.h"

#include "raw_capture.hpp"
#include "seqlock.hpp"

namespace capture {

namespace {

constexpr char TAG[] = "capture";

// One priority for all of these ISRs: they cannot nest, so they share state without locks.
constexpr int kIsrPriority = 1;
constexpr uint32_t kMidTimerHz = 1'000'000;
constexpr uint32_t kTicksPerUs = kTicksHz / 1'000'000;
constexpr uint32_t kFlowMinPeriod = kTicksHz / 1000;  // > 1 kHz is not a flow meter pulse

struct PulseChannel {
    sigproc::PulseMeter meter;
    bool ref_is_rising;
    raw::Signal signal;
    Seqlock<sigproc::PulseReading> snapshot;

    constexpr PulseChannel(raw::Signal s, uint32_t min_period, bool rising)
        : meter(min_period), ref_is_rising(rising), signal(s)
    {
    }
};

// constinit: ready before any code runs, and no initialisation guard in the ISRs.
constinit TaskHandle_t s_ctl = nullptr;
constinit gptimer_handle_t s_mid_timer = nullptr;

// ISR state
constinit sigproc::ZcDecoder s_zc{kTicksHz};
constinit sigproc::HalfwaveSense s_pump;
constinit sigproc::HalfwaveSense s_heater;
constinit bool s_heater_mid = false;
constinit Halfwave s_halfwave;

// Snapshots
constinit Seqlock<Halfwave> s_halfwave_snapshot;
constinit PulseChannel s_zc_raw{raw::Signal::Zc, 0, true};
constinit PulseChannel s_ef1{raw::Signal::Ef1, 0, true};
constinit PulseChannel s_flow{raw::Signal::Flow, kFlowMinPeriod, false};

void IRAM_ATTR pulse_channel_edge(PulseChannel &c, uint32_t t, bool rising)
{
    raw::edge(c.signal, rising);
    if (c.meter.edge(t, rising == c.ref_is_rising, esp_timer_get_time())) {
        c.snapshot.write(c.meter.reading());
    }
}

bool IRAM_ATTR on_pulse(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t *e, void *arg)
{
    pulse_channel_edge(*static_cast<PulseChannel *>(arg), e->cap_value,
                       e->cap_edge == MCPWM_CAP_EDGE_POS);
    return false;
}

bool IRAM_ATTR on_sense(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t *e, void *arg)
{
    const bool low = e->cap_edge == MCPWM_CAP_EDGE_NEG;
    raw::edge(arg == &s_pump ? raw::Signal::Pump : raw::Signal::Heater, !low);
    static_cast<sigproc::HalfwaveSense *>(arg)->edge(e->cap_value, low);
    return false;
}

void IRAM_ATTR schedule_mid_sample(uint32_t half_period)
{
    uint64_t now = 0;
    if (gptimer_get_raw_count(s_mid_timer, &now) != ESP_OK) {
        return;
    }
    gptimer_alarm_config_t alarm = {};
    alarm.alarm_count = now + half_period / 2 / kTicksPerUs;
    gptimer_set_alarm_action(s_mid_timer, &alarm);
}

bool IRAM_ATTR on_mid_halfwave(gptimer_handle_t, const gptimer_alarm_event_data_t *, void *)
{
    s_heater_mid = gpio_get_level(board::kPinPHeaterReq) == 0;
    return false;
}

bool IRAM_ATTR on_zc(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t *e, void *)
{
    const bool rising = e->cap_edge == MCPWM_CAP_EDGE_POS;
    pulse_channel_edge(s_zc_raw, e->cap_value, rising);
    if (!s_zc.edge(e->cap_value, rising)) {
        return false;
    }

    s_halfwave.count++;
    s_halfwave.t_us = esp_timer_get_time();
    s_halfwave.mode = s_zc.mode();
    s_halfwave.parity = s_zc.parity();
    s_halfwave.half_period = s_zc.half_period();
    s_halfwave.pump = s_pump.close(e->cap_value);
    s_halfwave.heater = s_heater.close(e->cap_value);
    s_halfwave.heater_history = (s_halfwave.heater_history << 1) | (s_heater_mid ? 1u : 0u);
    s_heater_mid = false;
    const bool fired = sigproc::fired(s_halfwave.pump, s_halfwave.half_period);
    s_halfwave.pump_history = (s_halfwave.pump_history << 1) | (fired ? 1u : 0u);
    s_halfwave_snapshot.write(s_halfwave);

    schedule_mid_sample(s_halfwave.half_period);

    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(s_ctl, &woken);
    return woken == pdTRUE;
}

esp_err_t new_timer(int group, mcpwm_cap_timer_handle_t *timer)
{
    mcpwm_capture_timer_config_t cfg = {};
    cfg.group_id = group;
    cfg.clk_src = MCPWM_CAPTURE_CLK_SRC_DEFAULT;
    ESP_RETURN_ON_ERROR(mcpwm_new_capture_timer(&cfg, timer), TAG, "timer %d", group);
    uint32_t hz = 0;
    ESP_RETURN_ON_ERROR(mcpwm_capture_timer_get_resolution(*timer, &hz), TAG, "resolution");
    ESP_RETURN_ON_FALSE(hz == kTicksHz, ESP_ERR_INVALID_STATE, TAG, "timer runs at %lu Hz",
                        static_cast<unsigned long>(hz));
    return ESP_OK;
}

// No internal pulls: they would shift the levels of the 47k/15k dividers.
esp_err_t new_channel(mcpwm_cap_timer_handle_t timer, gpio_num_t pin, mcpwm_capture_event_cb_t cb,
                      void *arg)
{
    mcpwm_capture_channel_config_t cfg = {};
    cfg.gpio_num = pin;
    cfg.intr_priority = kIsrPriority;
    cfg.prescale = 1;
    cfg.flags.pos_edge = true;
    cfg.flags.neg_edge = true;
    const mcpwm_capture_event_callbacks_t cbs = {.on_cap = cb};
    mcpwm_cap_channel_handle_t ch = nullptr;
    ESP_RETURN_ON_ERROR(mcpwm_new_capture_channel(timer, &cfg, &ch), TAG, "channel %d", pin);
    ESP_RETURN_ON_ERROR(mcpwm_capture_channel_register_event_callbacks(ch, &cbs, arg), TAG,
                        "callback %d", pin);
    return mcpwm_capture_channel_enable(ch);
}

esp_err_t start_mid_timer()
{
    gptimer_config_t cfg = {};
    cfg.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    cfg.direction = GPTIMER_COUNT_UP;
    cfg.resolution_hz = kMidTimerHz;
    cfg.intr_priority = kIsrPriority;
    const gptimer_event_callbacks_t cbs = {.on_alarm = on_mid_halfwave};
    ESP_RETURN_ON_ERROR(gptimer_new_timer(&cfg, &s_mid_timer), TAG, "gptimer");
    ESP_RETURN_ON_ERROR(gptimer_register_event_callbacks(s_mid_timer, &cbs, nullptr), TAG,
                        "gptimer callback");
    ESP_RETURN_ON_ERROR(gptimer_enable(s_mid_timer), TAG, "gptimer enable");
    return gptimer_start(s_mid_timer);
}

}  // namespace

esp_err_t init(TaskHandle_t ctl)
{
    s_ctl = ctl;

    // Input buffers on, so that the idle levels below are real.
    ESP_RETURN_ON_ERROR(gpio_input_enable(board::kPinWPump), TAG, "pump pin");
    ESP_RETURN_ON_ERROR(gpio_input_enable(board::kPinPHeaterReq), TAG, "heater pin");
    s_pump.reset(0, gpio_get_level(board::kPinWPump) == 0);
    s_heater.reset(0, gpio_get_level(board::kPinPHeaterReq) == 0);

    ESP_RETURN_ON_ERROR(start_mid_timer(), TAG, "mid-half-wave timer");

    mcpwm_cap_timer_handle_t mains = nullptr;
    mcpwm_cap_timer_handle_t sensors = nullptr;
    ESP_RETURN_ON_ERROR(new_timer(0, &mains), TAG, "mains group");
    ESP_RETURN_ON_ERROR(new_timer(1, &sensors), TAG, "sensor group");
    ESP_RETURN_ON_ERROR(mcpwm_capture_timer_enable(mains), TAG, "enable");
    ESP_RETURN_ON_ERROR(mcpwm_capture_timer_enable(sensors), TAG, "enable");
    ESP_RETURN_ON_ERROR(mcpwm_capture_timer_start(mains), TAG, "start");
    ESP_RETURN_ON_ERROR(mcpwm_capture_timer_start(sensors), TAG, "start");

    ESP_RETURN_ON_ERROR(new_channel(mains, board::kPinWPump, on_sense, &s_pump), TAG, "W_PUMP");
    ESP_RETURN_ON_ERROR(new_channel(mains, board::kPinPHeaterReq, on_sense, &s_heater), TAG,
                        "P_HEATER");
    ESP_RETURN_ON_ERROR(new_channel(sensors, board::kPinEf1Dig, on_pulse, &s_ef1), TAG, "EF1");
    ESP_RETURN_ON_ERROR(new_channel(sensors, board::kPinFlow, on_pulse, &s_flow), TAG, "FLOW");
    // Last: from here on, crossings use everything above.
    return new_channel(mains, board::kPinZc, on_zc, nullptr);
}

Halfwave halfwave()
{
    return s_halfwave_snapshot.read();
}

sigproc::PulseReading zc_raw()
{
    return s_zc_raw.snapshot.read();
}

sigproc::PulseReading ef1()
{
    return s_ef1.snapshot.read();
}

sigproc::PulseReading flow()
{
    return s_flow.snapshot.read();
}

}  // namespace capture
