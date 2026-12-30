#pragma once

#include <stdint.h>
#include "esp_lcd_types.h"
#include "esp_lcd_touch.h"

#ifdef __cplusplus
class MyIic;
extern "C" {
#endif

/**
 * @brief LCD + 触摸硬件初始化入口
 * @note 按硬件依赖依次上电并初始化 DSI/I2C 总线、CO6300 屏、CST3530 触摸，
 *       刷出首屏彩条并返回供验证任务使用的行带缓冲（失败返回 nullptr）
 */
void *lcd_touch_demo(void);

/**
 * @brief LCD + 触摸验证任务函数（由 freertos_demo 统一注册）
 * @param pvParameters 行带缓冲指针
 */
void lcd_touch_task(void *pvParameters);

/**
 * @brief 运行时设置屏幕亮度（0~100%）
 * @return 0 成功；非 0 为驱动错误码
 */
int lcd_touch_set_brightness(uint8_t percent);

/**
 * @brief 获取 LCD/触摸/PMIC 共享的 I2C 总线对象（SCL=28, SDA=29）
 * @note 必须在 lcd_touch_demo() 完成初始化后使用（AXP2101 挂在此总线上）
 */
MyIic *lcd_touch_shared_i2c(void);

/** @brief 获取已初始化的 LCD 面板句柄与触摸句柄（供 BOARD_UI 绘制/触摸读取） */
esp_lcd_panel_handle_t lcd_touch_panel(void);
esp_lcd_touch_handle_t lcd_touch_handle(void);

#ifdef __cplusplus
}
#endif
