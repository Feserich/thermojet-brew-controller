#include "led.hpp"

#include "board_nano_esp32.hpp"
#include "driver/gpio.h"
#include "esp_check.h"

namespace led {

namespace {
constexpr char TAG[] = "led";
}

esp_err_t init()
{
    gpio_set_level(board::kPinLedStatus, 0);
    gpio_set_level(board::kPinLedRed, 1);
    gpio_set_level(board::kPinLedGreen, 1);
    gpio_set_level(board::kPinLedBlue, 1);

    gpio_config_t status = {};
    status.pin_bit_mask = BIT64(board::kPinLedStatus);
    status.mode = GPIO_MODE_OUTPUT;
    ESP_RETURN_ON_ERROR(gpio_config(&status), TAG, "status LED");

    // Open drain: GPIO0 (green) may still be bridged to GND from the first flash, and a
    // push-pull high level would short it.
    gpio_config_t rgb = {};
    rgb.pin_bit_mask =
        BIT64(board::kPinLedRed) | BIT64(board::kPinLedGreen) | BIT64(board::kPinLedBlue);
    rgb.mode = GPIO_MODE_OUTPUT_OD;
    return gpio_config(&rgb);
}

void set_status(bool on)
{
    gpio_set_level(board::kPinLedStatus, on);
}

}  // namespace led
