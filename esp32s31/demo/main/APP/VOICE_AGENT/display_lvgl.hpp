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
 * QSPI 只支持从 (0,0) 整屏顺序刷新，因此使用整屏 DIRECT 缓冲 + 自定义整帧 flush：
 * 脏区按 LVGL 原生小端渲染，最后一块脏区完成后整屏转大端发送并等待 DMA 完成。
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
