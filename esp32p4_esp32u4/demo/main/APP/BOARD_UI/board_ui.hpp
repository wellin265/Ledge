#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 板载信息仪表盘 + 屏检页任务（由 freertos_demo 统一注册，替代彩条 lcd_touch_task）
 * @param pvParameters lcd_touch_demo() 返回的行带缓冲（UI 自带 PSRAM 帧缓冲，入口处释放该缓冲）
 */
void board_ui_task(void *pvParameters);

/** 当前是否处于音乐播放器页（供物理按键决定“播放/暂停”还是原测试提示音） */
bool board_ui_is_player_page(void);

/** 双击物理按键：在仪表盘与播放器页之间切换 */
void board_ui_toggle_player_page(void);

#ifdef __cplusplus
}
#endif
