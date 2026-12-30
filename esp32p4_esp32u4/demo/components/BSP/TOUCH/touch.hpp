#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_touch_cst3530.h"
#include "hal/gpio_types.h"

class MyIic;

/**
 * @brief CST3530 触摸配置，板级引脚默认 NC
 */
struct TouchConfig {
    gpio_num_t rst_io = GPIO_NUM_NC;
    gpio_num_t int_io = GPIO_NUM_NC;
    uint16_t x_max = 262;
    uint16_t y_max = 928;
    uint8_t address = ESP_LCD_TOUCH_IO_I2C_CST3530_ADDRESS;
    bool swap_xy = false;
    bool mirror_x = false;
    bool mirror_y = false;
};

/**
 * @brief CST3530 触摸驱动，I2C 总线由构造函数注入
 */
class Touch {
public:
    Touch(MyIic &i2c, const TouchConfig &cfg = {});
    ~Touch();
    Touch(const Touch &) = delete;
    Touch &operator=(const Touch &) = delete;

    esp_err_t init();
    esp_lcd_touch_handle_t handle() const { return m_touch; }

private:
    MyIic &m_i2c;
    TouchConfig m_cfg;
    i2c_master_dev_handle_t m_dev = nullptr;
    esp_lcd_touch_handle_t m_touch = nullptr;
    static constexpr const char *TAG = "TOUCH";
};
