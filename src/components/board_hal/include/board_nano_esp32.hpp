// Pin map of the Arduino Nano ESP32 (ABX00083) logger/interposer board.
// Source: docs/hardware_plan.md §3.1. A custom PCB only needs another header like this one.
#pragma once

#include "hal/adc_types.h"
#include "soc/gpio_num.h"

namespace board {

// Digital inputs. The 47k/10k divider signals (12 V side) are active low.
inline constexpr gpio_num_t kPinZc = GPIO_NUM_8;           // D5, 50/60 zero-cross
inline constexpr gpio_num_t kPinWPump = GPIO_NUM_17;       // D8, 47k/10k divider
inline constexpr gpio_num_t kPinPHeaterReq = GPIO_NUM_10;  // D7, 47k/10k divider
inline constexpr gpio_num_t kPinEf1Dig = GPIO_NUM_6;       // D3
inline constexpr gpio_num_t kPinFlow = GPIO_NUM_7;         // D4, 47k/10k divider
inline constexpr gpio_num_t kPinSol1 = GPIO_NUM_38;        // D11, 47k/10k divider, low = brewing

// Analog inputs, all on ADC1 (ADC2 does not work while WiFi is on)
inline constexpr adc_channel_t kAdcEf1 = ADC_CHANNEL_0;       // A0, GPIO1
inline constexpr adc_channel_t kAdcNtc1 = ADC_CHANNEL_1;      // A1, GPIO2
inline constexpr adc_channel_t kAdcVrefHalf = ADC_CHANNEL_3;  // A3, GPIO4, +3.3 V reference / 2
inline constexpr adc_channel_t kAdcPressure = ADC_CHANNEL_4;  // D2, GPIO5, optional
inline constexpr adc_channel_t kAdcProbe = ADC_CHANNEL_8;     // D6, GPIO9, optional probe

// Outputs, connected in phase 2
inline constexpr gpio_num_t kPinHeaterDrv = GPIO_NUM_18;  // D9, high = heater opto on
inline constexpr gpio_num_t kPinRelayKick = GPIO_NUM_21;  // D10, static = relay off

// On-board LEDs
inline constexpr gpio_num_t kPinLedStatus = GPIO_NUM_48;  // D13, active high
inline constexpr gpio_num_t kPinLedRed = GPIO_NUM_46;     // active low
inline constexpr gpio_num_t kPinLedGreen = GPIO_NUM_0;    // active low, also BOOT (B1)
inline constexpr gpio_num_t kPinLedBlue = GPIO_NUM_45;    // active low

// Analog front end (docs/hardware_plan.md §2.4 and Fig. 2)
inline constexpr float kNtc1RPulldownOhm = 2200.0f;  // R138 on CTL-BD, state A
inline constexpr float kVrefDivider = 2.0f;          // 10k/10k in front of A3
inline constexpr float kProbeRPullupOhm = 10000.0f;  // 0.1 %, from Nano 3V3
inline constexpr float kProbeVrefV = 3.30f;          // Nano 3V3, nominal
inline constexpr float kProbeOpenV = 3.2f;           // above: nothing plugged in

}  // namespace board
