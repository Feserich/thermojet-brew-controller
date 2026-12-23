#include "outputs.hpp"

#include "board_nano_esp32.hpp"
#include "driver/gpio.h"
#include "esp_check.h"

namespace outputs {

namespace {
constexpr char TAG[] = "outputs";
}

esp_err_t init_safe()
{
    // Set the levels before enabling the drivers, so the pins never pulse high.
    ESP_RETURN_ON_ERROR(gpio_set_level(board::kPinHeaterDrv, 0), TAG, "heater level");
    ESP_RETURN_ON_ERROR(gpio_set_level(board::kPinRelayKick, 0), TAG, "kick level");

    gpio_config_t cfg = {};
    cfg.pin_bit_mask = BIT64(board::kPinHeaterDrv) | BIT64(board::kPinRelayKick);
    cfg.mode = GPIO_MODE_OUTPUT;
    return gpio_config(&cfg);
}

}  // namespace outputs
