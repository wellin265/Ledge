#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief S31 板级入口：QSPI LCD + 触摸 + LVGL 端口装配，随后启动 UI_APP 页面层
 */
void lcd_lvgl(void);

/**
 * @brief 背光亮度控制（0..100%），供巡检页亮度样本使用
 */
int s31_set_brightness(unsigned char percent);

#ifdef __cplusplus
}
#endif
