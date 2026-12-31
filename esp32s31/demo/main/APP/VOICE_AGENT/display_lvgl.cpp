/*
 * LVGL 9.4 显示与触摸端口：AXS15231B 172x640 QSPI 整屏刷新适配。
 */
#include "display_lvgl.hpp"

#include <cstdint>

#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_lcd_touch.h"
#include "esp_lvgl_port.h"
#include "lcd.hpp"
#include "touch.hpp"

namespace {

constexpr uint16_t kLcdHRes = 172;
constexpr uint16_t kLcdVRes = 640;

constexpr uint8_t kTouchReleaseConfirmPolls = 2;

esp_lcd_panel_handle_t s_panel = nullptr;
esp_lcd_touch_handle_t s_touch = nullptr;
uint16_t s_last_touch_x = 0;
uint16_t s_last_touch_y = 0;
uint8_t s_touch_release_polls = 0;
bool s_touch_down = false;


/* 触摸读取加释放确认：单帧空数据/瞬时 I2C 错误不立即判为松手，避免长按被抖动中断。 */
void debouncedTouchRead(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    if (s_touch == nullptr) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    esp_lcd_touch_point_data_t points[CONFIG_ESP_LCD_TOUCH_MAX_POINTS] = {};
    uint8_t count = 0;
    const esp_err_t read_ret = esp_lcd_touch_read_data(s_touch);
    const esp_err_t get_ret = read_ret == ESP_OK
                                  ? esp_lcd_touch_get_data(s_touch, points, &count, CONFIG_ESP_LCD_TOUCH_MAX_POINTS)
                                  : read_ret;

    if (get_ret == ESP_OK && count > 0) {
        s_touch_release_polls = 0;
        s_touch_down = true;
        s_last_touch_x = points[0].x;
        s_last_touch_y = points[0].y;
    } else if (get_ret != ESP_OK) {
        /* 瞬时 I2C 错误：保持当前状态，不把错误当作松手 */
    } else if (s_touch_down) {
        if (++s_touch_release_polls >= kTouchReleaseConfirmPolls) {
            s_touch_down = false;
            s_touch_release_polls = 0;
        }
    }

    data->point.x = s_last_touch_x;
    data->point.y = s_last_touch_y;
    data->state = s_touch_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

} // namespace

esp_err_t DisplayLvgl::init(Lcd &lcd, Touch &touch)
{
    if (lcd.panel() == nullptr || lcd.io() == nullptr || touch.handle() == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 4;
    port_cfg.task_stack = 6 * 1024;
    port_cfg.task_affinity = -1;
    port_cfg.task_max_sleep_ms = 500;
    port_cfg.timer_period_ms = 5;
    const esp_err_t port_ret = lvgl_port_init(&port_cfg);
    if (port_ret != ESP_OK) {
        ESP_LOGE(TAG, "lvgl_port_init 失败: %s", esp_err_to_name(port_ret));
        return port_ret;
    }

    lvgl_port_display_cfg_t disp_cfg = {};
    disp_cfg.io_handle = lcd.io();
    disp_cfg.panel_handle = lcd.panel();
    disp_cfg.buffer_size = static_cast<uint32_t>(kLcdHRes) * kLcdVRes;
    disp_cfg.double_buffer = false;
    disp_cfg.hres = kLcdHRes;
    disp_cfg.vres = kLcdVRes;
    disp_cfg.monochrome = false;
    disp_cfg.color_format = LV_COLOR_FORMAT_RGB565_SWAPPED;
    /* QSPI panel IO 开启 psram_dma_direct，可直接从 PSRAM 整屏 DMA，避免占用 220KB 内部 SRAM */
    disp_cfg.flags.buff_dma = false;
    disp_cfg.flags.buff_spiram = true;
    disp_cfg.flags.sw_rotate = false;
    disp_cfg.flags.swap_bytes = false;
    /* 与厂家参考例程一致使用 full_refresh（FULL 模式每次完整渲染整屏再发送），
       不使用 DIRECT 非全刷，避免 PSRAM 缓冲中未重绘区域残留随机数据上屏。
       flush 直接使用 lvgl_port_add_disp 默认回调，DMA 完成由端口注册的回调统一收尾。 */
    disp_cfg.flags.full_refresh = true;
    disp_cfg.flags.direct_mode = false;
    s_panel = lcd.panel();
    m_display = lvgl_port_add_disp(&disp_cfg);
    if (m_display == nullptr) {
        ESP_LOGE(TAG, "添加 LVGL 显示失败");
        return ESP_ERR_NO_MEM;
    }

    lvgl_port_touch_cfg_t touch_cfg = {};
    touch_cfg.disp = m_display;
    touch_cfg.handle = touch.handle();
    lv_indev_t *indev = lvgl_port_add_touch(&touch_cfg);
    if (indev == nullptr) {
        ESP_LOGE(TAG, "添加 LVGL 触摸失败");
        return ESP_FAIL;
    }

    /* 使用定时轮询 + 释放确认，避免单帧触摸丢失导致长按中断 */
    s_touch = touch.handle();
    lv_indev_set_mode(indev, LV_INDEV_MODE_TIMER);
    lv_indev_set_read_cb(indev, debouncedTouchRead);

    if (!lock(1000)) {
        return ESP_ERR_TIMEOUT;
    }
    lv_display_set_rotation(m_display, LV_DISPLAY_ROTATION_0);
    /* 默认浅色主题屏幕先设为纯黑底，避免首帧亮屏白闪 */
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_COVER, 0);
    unlock();

    ESP_LOGI(TAG, "LVGL %d.%d.%d 显示端口就绪 (%ux%u, RGB565_SWAPPED, FULL)",
             LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH, kLcdHRes, kLcdVRes);
    return ESP_OK;
}
