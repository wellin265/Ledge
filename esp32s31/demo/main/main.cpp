/**
 * @brief 工程入口：只做 NVS 初始化 + 调用业务入口，其余逻辑全部下沉到 APP 模块
 */
#include "esp_err.h"
#include "driver/gpio.h"
#include "nvs_flash.h"

#include "board_pins.hpp"
#include "freertos_demo.hpp"

extern "C" void app_main(void)
{
    /* 0. 冷上电第一时间拉住 LCD 硬复位（低有效）并关闭背光（高有效），
       避免从 MCU 启动到 LCD 初始化之间的窗口期电源未稳/总线毛刺导致面板状态错乱 */
    gpio_config_t lcd_hold_cfg = {};
    lcd_hold_cfg.pin_bit_mask = (1ULL << board_pins::kLcdReset) | (1ULL << board_pins::kLcdBacklight);
    lcd_hold_cfg.mode = GPIO_MODE_OUTPUT;
    lcd_hold_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    lcd_hold_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    lcd_hold_cfg.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&lcd_hold_cfg);
    gpio_set_level(board_pins::kLcdReset, 0);
    gpio_set_level(board_pins::kLcdBacklight, 0);

    /* 1. 初始化 NVS，空间不足或版本变化时擦除后重试 */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* 2. 调用业务入口：由 freertos_demo 创建全部工作任务 */
    freertos_demo();
}
