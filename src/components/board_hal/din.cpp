#include "din.hpp"

#include "board_nano_esp32.hpp"
#include "driver/gpio.h"

namespace din {

esp_err_t init()
{
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = BIT64(board::kPinSol1);
    cfg.mode = GPIO_MODE_INPUT;
    return gpio_config(&cfg);
}

bool sol1_active()
{
    return gpio_get_level(board::kPinSol1) == 0;
}

}  // namespace din
