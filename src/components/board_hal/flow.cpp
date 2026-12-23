#include "flow.hpp"

#include "board_nano_esp32.hpp"
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_check.h"

namespace flow {

namespace {
constexpr char TAG[] = "flow";
constexpr int kCountLimit = 30000;
constexpr uint32_t kGlitchNs = 10000;  // hardware maximum is 12.7 us

constinit pcnt_unit_handle_t s_unit = nullptr;
}  // namespace

esp_err_t init()
{
    pcnt_unit_config_t unit = {};
    unit.low_limit = -kCountLimit;
    unit.high_limit = kCountLimit;
    unit.flags.accum_count = true;
    const pcnt_glitch_filter_config_t filter = {.max_glitch_ns = kGlitchNs};
    pcnt_chan_config_t chan = {};
    chan.edge_gpio_num = board::kPinFlow;
    chan.level_gpio_num = -1;
    pcnt_channel_handle_t ch = nullptr;

    ESP_RETURN_ON_ERROR(pcnt_new_unit(&unit, &s_unit), TAG, "unit");
    ESP_RETURN_ON_ERROR(pcnt_unit_set_glitch_filter(s_unit, &filter), TAG, "filter");
    ESP_RETURN_ON_ERROR(pcnt_new_channel(s_unit, &chan, &ch), TAG, "channel");
    ESP_RETURN_ON_ERROR(gpio_pullup_dis(board::kPinFlow), TAG, "pull-up");
    ESP_RETURN_ON_ERROR(pcnt_channel_set_edge_action(ch, PCNT_CHANNEL_EDGE_ACTION_HOLD,
                                                     PCNT_CHANNEL_EDGE_ACTION_INCREASE),
                        TAG, "edge action");
    // The driver accumulates overflows only if the limit is a watch point.
    ESP_RETURN_ON_ERROR(pcnt_unit_add_watch_point(s_unit, kCountLimit), TAG, "watch point");
    ESP_RETURN_ON_ERROR(pcnt_unit_enable(s_unit), TAG, "enable");
    ESP_RETURN_ON_ERROR(pcnt_unit_clear_count(s_unit), TAG, "clear");
    return pcnt_unit_start(s_unit);
}

uint32_t total()
{
    int count = 0;
    pcnt_unit_get_count(s_unit, &count);
    return static_cast<uint32_t>(count);
}

}  // namespace flow
