/*
 * 业务层：按硬件依赖依次初始化 QSPI、I2C、LCD、触摸、LVGL，随后交给 UI_APP 框架
 * 板级引脚集中在本文件，BSP 驱动 Config 中的引脚默认 NC
 */
#include "lcd_lvgl.hpp"

#include "esp_err.h"
#include "esp_log.h"

#include "board_pins.hpp"
#include "display_lvgl.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.hpp"
#include "my_iic.hpp"
#include "my_spi.hpp"
#include "touch.hpp"
#include "ui_app.hpp"
#include "ui_board.hpp"

namespace {

constexpr const char *TAG = "LCD_LVGL";

/* 板型唯一来源：驱动 Config、LVGL port、UI 板型都从这里取，换屏只改这一处 */
UiBoardProfile makeBoardProfile()
{
    UiBoardProfile profile;
    profile.name = "S31-172x640";
    profile.hres = board_pins::kLcdWidth;
    profile.vres = board_pins::kLcdHeight;
    profile.radiusDu = 0; /* 直角面板，关闭圆角避让 */
    profile.orientation = 0;
    return profile;
}

SpiBusConfig makeSpiConfig()
{
    SpiBusConfig cfg;
    cfg.host = SPI2_HOST;
    cfg.sclk_io = board_pins::kLcdSclk;
    cfg.data0_io = board_pins::kLcdData0;
    cfg.data1_io = board_pins::kLcdData1;
    cfg.data2_io = board_pins::kLcdData2;
    cfg.data3_io = board_pins::kLcdData3;
    cfg.max_transfer_bytes = static_cast<size_t>(board_pins::kLcdWidth) * board_pins::kLcdHeight * 2U;
    return cfg;
}

LcdConfig makeLcdConfig()
{
    LcdConfig cfg;
    cfg.cs_io = board_pins::kLcdCs;
    cfg.reset_io = board_pins::kLcdReset;
    cfg.backlight_io = board_pins::kLcdBacklight;
    cfg.backlight_pwm = true;
    cfg.backlight_pwm_hz = 20 * 1000;
    cfg.width = board_pins::kLcdWidth;
    cfg.height = board_pins::kLcdHeight;
    cfg.bits_per_pixel = 16;
    cfg.rgb_order = LCD_RGB_ELEMENT_ORDER_RGB;
    cfg.pclk_hz = board_pins::kLcdPclkHz;
    return cfg;
}

I2cBusConfig makeI2cConfig()
{
    I2cBusConfig cfg;
    cfg.scl_io = board_pins::kI2cScl;
    cfg.sda_io = board_pins::kI2cSda;
    cfg.clk_hz = 400 * 1000;
    cfg.port = I2C_NUM_0;
    return cfg;
}

TouchConfig makeTouchConfig()
{
    TouchConfig cfg;
    cfg.int_io = board_pins::kTouchInt;
    cfg.rst_io = GPIO_NUM_NC; /* 与 LCD_RST 共脚 */
    cfg.x_max = board_pins::kLcdHeight;
    cfg.y_max = board_pins::kLcdWidth;
    cfg.swap_xy = true;
    cfg.mirror_x = true;
    cfg.mirror_y = false;
    return cfg;
}

Lcd *g_lcd = nullptr;

}  // namespace

void lcd_lvgl(void)
{
    static MySpi g_spi(makeSpiConfig());
    static MyIic g_i2c(makeI2cConfig());
    static Lcd g_lcd_obj(g_spi, makeLcdConfig());
    static Touch g_touch(g_i2c, makeTouchConfig());
    g_lcd = &g_lcd_obj;

    /* 1. 初始化总线与设备：QSPI / I2C 无依赖，随后 LCD 与触摸 */
    ESP_ERROR_CHECK(g_spi.init());
    ESP_ERROR_CHECK(g_i2c.init());
    ESP_ERROR_CHECK(g_lcd_obj.init());
    ESP_ERROR_CHECK(g_touch.init());

    /* 2. 初始化 LVGL 端口（172x640 PSRAM 整屏缓冲：FULL 全屏渲染 + RGB565_SWAPPED，flush 由 esp_lvgl_port 默认回调处理） */
    static DisplayLvgl g_display;
    const esp_err_t disp_ret = g_display.init(g_lcd_obj, g_touch);
    if (disp_ret != ESP_OK) {
        ESP_LOGE(TAG, "显示端口初始化失败: %s", esp_err_to_name(disp_ret));
        return;
    }

    /* 3. 点亮背光到 50%（屏幕底色已在 DisplayLvgl::init 设为纯黑，首帧不会白闪） */
    ESP_ERROR_CHECK(g_lcd_obj.setBrightness(50));

    /* 4. 交给 UI 框架装配骨架与页面 */
    const UiBoardProfile board = makeBoardProfile();
    const int ret = ui_app_init(&board);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "UI 框架启动失败: %d", ret);
        return;
    }

    ESP_LOGI(TAG, "S31 LVGL 业务启动完成");
}

extern "C" int s31_set_brightness(unsigned char percent)
{
    if (g_lcd == nullptr) {
        return static_cast<int>(ESP_ERR_INVALID_STATE);
    }
    return static_cast<int>(g_lcd->setBrightness(static_cast<uint8_t>(percent)));
}
