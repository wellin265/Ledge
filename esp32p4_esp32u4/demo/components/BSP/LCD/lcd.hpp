#pragma once

#include "esp_err.h"
#include "esp_lcd_types.h"
#include "hal/gpio_types.h"

class MyDsi;

/**
 * @brief CO6300 MIPI 屏配置，板级引脚默认 NC
 */
struct LcdConfig {
    gpio_num_t vci_en_io = GPIO_NUM_NC;
    gpio_num_t reset_io = GPIO_NUM_NC;
    uint16_t width = 262;
    uint16_t height = 928;
    uint8_t bits_per_pixel = 24;
    lcd_color_format_t color_format = LCD_COLOR_FMT_RGB888;
    lcd_rgb_element_order_t rgb_order = LCD_RGB_ELEMENT_ORDER_RGB;
    float dpi_clock_mhz = 16;
    uint16_t hsync_pulse = 4;
    uint16_t hsync_back_porch = 32;
    uint16_t hsync_front_porch = 32;
    uint16_t vsync_pulse = 4;
    uint16_t vsync_back_porch = 8;
    uint16_t vsync_front_porch = 8;
    uint8_t num_fbs = 1;
    uint8_t virtual_channel = 0;
};

/**
 * @brief CO6300 LCD 设备驱动，总线由构造函数注入
 */
class Lcd {
public:
    Lcd(MyDsi &dsi, const LcdConfig &cfg = {});
    ~Lcd();
    Lcd(const Lcd &) = delete;
    Lcd &operator=(const Lcd &) = delete;

    /* 先给屏模块上电（VCI_EN 时序），必须在 DSI 总线初始化之前调用 */
    esp_err_t powerOn();
    esp_err_t init();
    esp_lcd_panel_handle_t panel() const { return m_panel; }

    /* 运行时亮度（0~100%）：走 0x51 寄存器。
       初始化序列已按 50% 写入，这个接口只用于运行时调整。 */
    esp_err_t setBrightness(uint8_t percent);

    /* esp_lcd_panel_init 的真实结果：init() 对它只降级不返回错误（部分 MIPI 配置下读 ID 会超时），
       上层需要判断屏是否真的可用时查这里。 */
    esp_err_t panelInitError() const { return m_initErr; }

private:
    MyDsi &m_dsi;
    LcdConfig m_cfg;
    esp_lcd_panel_handle_t m_panel = nullptr;
    esp_err_t m_initErr = ESP_OK;
    static constexpr const char *TAG = "LCD";
};
