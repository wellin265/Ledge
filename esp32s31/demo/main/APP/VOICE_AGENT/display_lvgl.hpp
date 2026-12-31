#pragma once

#include <cstdint>

#include "esp_err.h"
#include "esp_lvgl_port.h"
#include "lvgl.h"

class Lcd;
class Touch;

/**
 * @brief 172x640 QSPI AXS15231B 的 LVGL 9.4 显示/触摸端口
 *
 * QSPI 只支持整屏顺序刷新：使用 LVGL FULL 模式（full_refresh）+ PSRAM 整屏缓冲，
 * LVGL 以 RGB565_SWAPPED 直接渲染大端像素，flush 由 esp_lvgl_port 默认回调整屏发送。
 */
class DisplayLvgl {
public:
    DisplayLvgl() = default;
    DisplayLvgl(const DisplayLvgl &) = delete;
    DisplayLvgl &operator=(const DisplayLvgl &) = delete;

    esp_err_t init(Lcd &lcd, Touch &touch);
    lv_display_t *display() const { return m_display; }
    bool lock(uint32_t timeout_ms = 1000) { return lvgl_port_lock(timeout_ms); }
    void unlock() { lvgl_port_unlock(); }

private:
    lv_display_t *m_display = nullptr;
    static constexpr const char *TAG = "DISPLAY_LVGL";
};
