#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief LCD 显示测试入口（常驻任务调用，不返回）：
 *        装配总线/屏/触摸 → 自建整屏帧缓冲 → 画测试图 → 整屏刷新与动画循环
 */
void lcd_test(void);

#ifdef __cplusplus
}
#endif
