#pragma once

#include "esp_err.h"
#include "esp_lcd_axs15231b.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "hal/gpio_types.h"

class MyIic;

/**
 * @brief AXS15231B 触摸配置，板级引脚默认 NC，由业务层传入
 * @note 原始坐标轴为 X=长边(640)、Y=短边(172)，通过 swap_xy 对齐竖屏 172x640 显示
 */
struct TouchConfig {
    gpio_num_t rst_io = GPIO_NUM_NC; /* 与 LCD_RST 共脚时保持 NC，由 LCD 复位保证 */
    gpio_num_t int_io = GPIO_NUM_NC; /* 触摸中断引脚 */
    uint16_t x_max = 640;            /* 触摸原始坐标系 X 最大值（交换前） */
    uint16_t y_max = 172;            /* 触摸原始坐标系 Y 最大值（交换前） */
    uint32_t i2c_clk_hz = 400 * 1000;
    bool swap_xy = true;
    bool mirror_x = true;
    bool mirror_y = false;
};

/**
 * @brief AXS15231B 触摸驱动（I2C），总线由构造函数注入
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
    esp_lcd_panel_io_handle_t m_io = nullptr;
    esp_lcd_touch_handle_t m_touch = nullptr;
    static constexpr const char *TAG = "TOUCH";
};
