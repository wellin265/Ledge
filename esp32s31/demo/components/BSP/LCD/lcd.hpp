#pragma once

#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_types.h"
#include "hal/gpio_types.h"

class MySpi;

/**
 * @brief AXS15231B 3.48 寸 172x640 QSPI 屏配置，板级引脚默认 NC，由业务层传入
 */
struct LcdConfig {
    gpio_num_t cs_io = GPIO_NUM_NC;                       /* 片选引脚，业务层必填 */
    gpio_num_t reset_io = GPIO_NUM_NC;                    /* 复位引脚，NC 时由驱动软复位 */
    gpio_num_t backlight_io = GPIO_NUM_NC;                /* 背光控制引脚，NC 时不控制 */
    uint16_t width = 172;                                 /* 水平分辨率 */
    uint16_t height = 640;                                /* 垂直分辨率 */
    uint8_t bits_per_pixel = 16;                          /* 官方驱动支持 16=RGB565 / 18=RGB666；本屏实测仅 16 可用 */
    lcd_rgb_element_order_t rgb_order = LCD_RGB_ELEMENT_ORDER_RGB;
    uint32_t pclk_hz = 30 * 1000 * 1000;                  /* QSPI 像素时钟 */
    int spi_mode = 0;                                     /* SPI 模式，厂家示例为 0 */
    uint8_t trans_queue_depth = 10;                       /* 面板 IO 事务队列深度 */
    uint8_t backlight_on_level = 1;                       /* 背光点亮电平 */
    bool backlight_pwm = false;                           /* true=LEDC PWM 调光；false=GPIO 开关 */
    uint32_t backlight_pwm_hz = 20 * 1000;                /* PWM 频率（默认 20kHz，避开可听频段） */
    ledc_timer_t backlight_ledc_timer = LEDC_TIMER_0;     /* 调光占用 LEDC 定时器 */
    ledc_channel_t backlight_ledc_channel = LEDC_CHANNEL_0; /* 调光占用 LEDC 通道 */
    ledc_timer_bit_t backlight_ledc_bits = LEDC_TIMER_10_BIT; /* 10bit：1024 级占空比 */
};

/**
 * @brief AXS15231B QSPI LCD 设备驱动，总线由构造函数注入
 */
class Lcd {
public:
    Lcd(MySpi &spi, const LcdConfig &cfg = {});
    ~Lcd();
    Lcd(const Lcd &) = delete;
    Lcd &operator=(const Lcd &) = delete;

    /* 创建 panel IO + panel，硬复位+SWRESET 后于睡眠态下发厂家序列、预刷黑帧再开显示，幂等 */
    esp_err_t init();
    /* 背光开关（等价 setBrightness(on ? 100 : 0)），须在 init() 之后调用 */
    esp_err_t setBacklight(bool on);
    /* 背光亮度 0..100%：PWM 模式按占空比调光，GPIO 模式 0 灭、其余亮 */
    esp_err_t setBrightness(uint8_t percent);
    esp_lcd_panel_io_handle_t io() const { return m_io; }
    esp_lcd_panel_handle_t panel() const { return m_panel; }

private:
    esp_err_t initBacklightPwm();
    MySpi &m_spi;
    LcdConfig m_cfg;
    esp_lcd_panel_io_handle_t m_io = nullptr;
    esp_lcd_panel_handle_t m_panel = nullptr;
    uint32_t m_dutyMax = 0;
    static constexpr const char *TAG = "LCD";
};
