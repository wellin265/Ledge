#pragma once

#include <cstdint>

#include "driver/gpio.h"

namespace board_pins {

constexpr gpio_num_t kI2cSda = GPIO_NUM_0;
constexpr gpio_num_t kI2cScl = GPIO_NUM_1;

constexpr gpio_num_t kI2sWs = GPIO_NUM_5;
constexpr gpio_num_t kI2sDin = GPIO_NUM_6;
constexpr gpio_num_t kI2sBclk = GPIO_NUM_7;
constexpr uint32_t kI2sSampleRate = 16000;

constexpr gpio_num_t kLcdSclk = GPIO_NUM_12;
constexpr gpio_num_t kLcdCs = GPIO_NUM_10;
constexpr gpio_num_t kLcdData0 = GPIO_NUM_11;
constexpr gpio_num_t kLcdData1 = GPIO_NUM_13;
constexpr gpio_num_t kLcdData2 = GPIO_NUM_14;
constexpr gpio_num_t kLcdData3 = GPIO_NUM_9;
constexpr gpio_num_t kLcdReset = GPIO_NUM_17;
constexpr gpio_num_t kLcdBacklight = GPIO_NUM_16;
constexpr gpio_num_t kTouchInt = GPIO_NUM_15;

constexpr uint16_t kLcdWidth = 172;
constexpr uint16_t kLcdHeight = 640;
constexpr uint32_t kLcdPclkHz = 50 * 1000 * 1000; /* QSPI 时钟保持原工程 50MHz */

} // namespace board_pins
