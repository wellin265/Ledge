/*
 * CO6300 262x928 中文仪表盘 UI + 屏检页（不依赖 LVGL）
 *  - 帧缓冲在 PSRAM（262*928*3 ≈ 729KB），绘制完成后一次 push，无半帧闪烁；
 *  - 1bpp 点阵字库（ui_font_data.cpp）含 GB2312 一二级汉字，中文标签和中文 SSID 都能直接画；
 *  - 仪表盘实时展示 PMIC 电池/电源轨、U4 ESSL 扫描到的 AP、CS43131 音量/耳机、SD 卡与按键计数、MIC 实时电平；
 *  - 触摸采用「按下高亮、松开确认」：音量加减/静音、试听 1kHz、亮度切换、屏检模式（纯色/8色彩条/灰阶）。
 */
#include "board_ui.hpp"

#include <cstdio>
#include <cstring>
#include <cmath>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lcd_panel_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lcd_touch_demo.hpp"
#include "periph_demo.hpp"
#include "u4_essl_demo.hpp"
#include "ui_font_data.h"
#include "audio_player.hpp"
#include "usb_sd_service.hpp"

static const char *TAG = "BOARD_UI";

static constexpr int LCD_W = 262;
static constexpr int LCD_H = 928;
static constexpr int BPP = 3;
static constexpr size_t FB_BYTES = static_cast<size_t>(LCD_W) * LCD_H * BPP;

/* 调色板（RGB888） */
static constexpr uint32_t C_BG = 0x0B121B;
static constexpr uint32_t C_CARD = 0x141F2D;
static constexpr uint32_t C_CARD_ALT = 0x1B2A3D;
static constexpr uint32_t C_BORDER = 0x2A3B52;
static constexpr uint32_t C_TEXT = 0xF0F5FA;
static constexpr uint32_t C_MUTED = 0x8FA2B8;
static constexpr uint32_t C_CYAN = 0x2EC5FF;
static constexpr uint32_t C_GREEN = 0x2EE59D;
static constexpr uint32_t C_AMBER = 0xFFB020;
static constexpr uint32_t C_RED = 0xFF5668;
static constexpr uint32_t C_BTN_OFF = 0x223349;

/* 按钮 ID */
enum UiButtonId {
    BTN_NONE = 0,
    BTN_VOL_MINUS = 1,
    BTN_VOL_PLUS = 2,
    BTN_MUTE = 3,
    BTN_TRY_TONE = 4,
    BTN_BRIGHT = 5,
    BTN_TEST_PAGE = 6,
    BTN_NEXT_PATTERN = 7,
    BTN_BACK_DASH = 8,
    BTN_PLAYER_PAGE = 9,
    BTN_P_PREV = 20,
    BTN_P_PLAY = 21,
    BTN_P_NEXT = 22,
    BTN_P_USB = 23,
    BTN_P_RESCAN = 24,
    BTN_P_PAGE_PREV = 25,
    BTN_P_PAGE_NEXT = 26,
    BTN_P_ROW0 = 40,            /* 40..46：播放列表当前页 7 行 */
};

struct UiRect {
    int x, y, w, h;
};

static const UiRect RECT_VOL_MINUS = {20, 520, 54, 48};
static const UiRect RECT_VOL_PLUS = {188, 520, 54, 48};
static const UiRect RECT_MUTE = {20, 578, 104, 40};
static const UiRect RECT_TRY_TONE = {138, 578, 104, 40};
static const UiRect RECT_BRIGHT = {10, 862, 74, 54};
static const UiRect RECT_TEST_PAGE = {92, 862, 74, 54};
static const UiRect RECT_PLAYER_PAGE = {174, 862, 78, 54};
static const UiRect RECT_NEXT_PATTERN = {12, 862, 118, 54};
static const UiRect RECT_BACK_DASH = {132, 862, 118, 54};

static uint8_t *s_fb = nullptr;
static esp_lcd_panel_handle_t s_panel = nullptr;
static esp_lcd_touch_handle_t s_touch = nullptr;

/* 页面：0=仪表盘，1=屏检，2=音乐播放器 */
static volatile int s_page = 0;
static int s_list_page = 0;     /* 播放器列表分页索引（每页 7 首） */

static constexpr int P_ROWS_PER_PAGE = 7;
static const UiRect P_RECT_BACK = {10, 10, 62, 46};
static const UiRect P_RECT_VOL_MINUS = {12, 218, 52, 44};
static const UiRect P_RECT_VOL_PLUS = {198, 218, 52, 44};
static const UiRect P_RECT_MUTE = {70, 218, 122, 44};
static const UiRect P_RECT_PREV = {12, 274, 74, 48};
static const UiRect P_RECT_PLAY = {94, 274, 74, 48};
static const UiRect P_RECT_NEXT = {176, 274, 74, 48};
static const UiRect P_RECT_PAGE_PREV = {12, 762, 74, 44};
static const UiRect P_RECT_PAGE_NEXT = {94, 762, 74, 44};
static const UiRect P_RECT_RESCAN = {176, 762, 74, 44};
static const UiRect P_RECT_USB = {12, 816, 238, 48};
static int s_pattern_idx = 0;   /* 0..6 共 7 种屏检图案 */
static uint32_t s_pattern_switch_ms = 0;
static uint8_t s_brightness = 50; /* 与驱动初始亮度一致，按按钮循环切换 */

/* MIC 电平条区域（部分刷新用） */
static constexpr int MIC_METER_X = 22;
static constexpr int MIC_METER_Y = 656;
static constexpr int MIC_METER_W = 218;
static constexpr int MIC_METER_H = 22;
static constexpr int MIC_REFRESH_TOP = 630;
static constexpr int MIC_REFRESH_BOTTOM = 686;

static uint32_t nowMs()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
}

static void putPixel(int x, int y, uint32_t rgb)
{
    if (x < 0 || x >= LCD_W || y < 0 || y >= LCD_H) {
        return;
    }
    uint8_t *p = s_fb + (static_cast<size_t>(y) * LCD_W + x) * BPP;
    p[0] = static_cast<uint8_t>((rgb >> 16) & 0xFF);
    p[1] = static_cast<uint8_t>((rgb >> 8) & 0xFF);
    p[2] = static_cast<uint8_t>(rgb & 0xFF);
}

static void fillRect(int x, int y, int w, int h, uint32_t rgb)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LCD_W) w = LCD_W - x;
    if (y + h > LCD_H) h = LCD_H - y;
    if (w <= 0 || h <= 0) {
        return;
    }
    const uint8_t r = static_cast<uint8_t>((rgb >> 16) & 0xFF);
    const uint8_t g = static_cast<uint8_t>((rgb >> 8) & 0xFF);
    const uint8_t b = static_cast<uint8_t>(rgb & 0xFF);
    for (int row = 0; row < h; ++row) {
        uint8_t *p = s_fb + (static_cast<size_t>(y + row) * LCD_W + x) * BPP;
        for (int col = 0; col < w; ++col) {
            p[col * 3] = r;
            p[col * 3 + 1] = g;
            p[col * 3 + 2] = b;
        }
    }
}

static void drawFrame(int x, int y, int w, int h, uint32_t rgb)
{
    fillRect(x, y, w, 1, rgb);
    fillRect(x, y + h - 1, w, 1, rgb);
    fillRect(x, y, 1, h, rgb);
    fillRect(x + w - 1, y, 1, h, rgb);
}

static void fillRoundRect(int x, int y, int w, int h, int r, uint32_t rgb)
{
    if (r <= 0) {
        fillRect(x, y, w, h, rgb);
        return;
    }
    for (int yy = 0; yy < h; ++yy) {
        int dx = 0;
        if (yy < r) {
            const float dy = static_cast<float>(r - 1 - yy);
            dx = r - static_cast<int>(sqrtf(static_cast<float>(r * r) - dy * dy));
        } else if (yy >= h - r) {
            const float dy = static_cast<float>(yy - (h - r));
            dx = r - static_cast<int>(sqrtf(static_cast<float>(r * r) - dy * dy));
        }
        if (dx < 0) dx = 0;
        fillRect(x + dx, y + yy, w - 2 * dx, 1, rgb);
    }
}

/* ---------------- 文本绘制 ---------------- */
static int findZhIndex(const UiFont &f, uint32_t cp)
{
    int lo = 0;
    int hi = static_cast<int>(f.zh_count) - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (f.zh_codes[mid] == cp) {
            return mid;
        }
        if (f.zh_codes[mid] < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

static uint32_t utf8Next(const char **p)
{
    const uint8_t *s = reinterpret_cast<const uint8_t *>(*p);
    uint32_t cp = 0xFFFD;
    int n = 1;
    if (s[0] < 0x80) {
        cp = s[0]; n = 1;
    } else if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F); n = 2;
    } else if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        cp = ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F); n = 3;
    }
    *p += n;
    return cp;
}

static int advanceFor(const UiFont &f, uint32_t cp)
{
    return (cp < 128) ? f.ascii_w : f.zh_w;
}

static int textWidth(const UiFont &f, const char *s)
{
    int w = 0;
    while (*s != '\0') {
        const uint32_t cp = utf8Next(&s);
        w += advanceFor(f, cp);
    }
    return w;
}

static int drawGlyph(const UiFont &f, uint32_t cp, int x, int y, uint32_t rgb)
{
    if (cp >= 32 && cp < 127) {
        const int idx = static_cast<int>(cp) - 32;
        const int bpr = (f.ascii_w + 7) / 8;
        const uint8_t *bits = f.ascii_bits + static_cast<size_t>(idx) * bpr * f.height;
        for (int row = 0; row < f.height; ++row) {
            for (int col = 0; col < f.ascii_w; ++col) {
                if (bits[row * bpr + col / 8] & (1U << (7 - (col % 8)))) {
                    putPixel(x + col, y + row, rgb);
                }
            }
        }
        return f.ascii_w;
    }
    const int zi = findZhIndex(f, cp);
    if (zi < 0) {
        /* 字库外的生僻字符画空心框占位，不崩溃 */
        const int box = f.zh_w - 4;
        drawFrame(x + 2, y + 2, box, box, C_MUTED);
        return f.zh_w;
    }
    const int bpr = f.bytes_per_row_zh;
    const uint8_t *bits = f.zh_bits + static_cast<size_t>(zi) * bpr * f.height;
    for (int row = 0; row < f.height; ++row) {
        for (int col = 0; col < f.zh_w; ++col) {
            if (bits[row * bpr + col / 8] & (1U << (7 - (col % 8)))) {
                putPixel(x + col, y + row, rgb);
            }
        }
    }
    return f.zh_w;
}

/* 绘制文本，超出 max_w 的部分自动截断；返回实际占用的像素宽 */
static int drawText(const UiFont &f, const char *s, int x, int y, uint32_t rgb, int max_w = 2000)
{
    int cx = 0;
    while (*s != '\0') {
        const char *before = s;
        const uint32_t cp = utf8Next(&s);
        const int adv = advanceFor(f, cp);
        if (cx + adv > max_w) {
            s = before;
            break;
        }
        drawGlyph(f, cp, x + cx, y, rgb);
        cx += adv;
    }
    return cx;
}

static void centerText(const UiFont &f, const char *s, const UiRect &r, uint32_t rgb)
{
    const int tw = textWidth(f, s);
    const int x = r.x + (r.w - tw) / 2;
    const int y = r.y + (r.h - static_cast<int>(f.height)) / 2;
    drawText(f, s, x, y, rgb, r.w - 4);
}

/* 大号 ASCII 数字/百分比：把 8x16 字形整数倍放大（2x 后为 16x32） */
static int drawBigAscii(const char *s, int x, int y, int scale, uint32_t rgb)
{
    int cx = 0;
    while (*s != '\0') {
        const char ch = *s++;
        if (ch < 32 || ch >= 127) continue;
        const int idx = ch - 32;
        const uint8_t *bits = g_font_16.ascii_bits + static_cast<size_t>(idx) * 16;
        for (int row = 0; row < 16; ++row) {
            for (int col = 0; col < 8; ++col) {
                if (bits[row] & (1U << (7 - col))) {
                    fillRect(x + cx + col * scale, y + row * scale, scale, scale, rgb);
                }
            }
        }
        cx += 8 * scale;
    }
    return cx;
}

static void drawBigAsciiCentered(const char *s, int cx_center, int y, int scale, uint32_t rgb)
{
    int chars = 0;
    while (s[chars] != '\0') ++chars;
    const int w = chars * 8 * scale;
    drawBigAscii(s, cx_center - w / 2, y, scale, rgb);
}

/* ---------------- 图形小部件 ---------------- */
static void drawProgressBar(int x, int y, int w, int h, int pct, uint32_t color)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    fillRoundRect(x, y, w, h, h / 2, C_CARD_ALT);
    const int fw = (w - 4) * pct / 100;
    if (fw > 0) {
        fillRoundRect(x + 2, y + 2, fw, h - 4, (h - 4) / 2, color);
    }
}

static void drawBatteryIcon(int x, int y, int w, int h, int pct, bool charging)
{
    fillRect(x, y, w, h, C_BG);
    drawFrame(x, y, w, h, C_TEXT);
    fillRect(x + w, y + h / 4, 3, h / 2, C_TEXT);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    uint32_t fc = C_GREEN;
    if (pct <= 20) fc = C_RED;
    else if (pct <= 40) fc = C_AMBER;
    if (charging) fc = C_CYAN;
    const int fw = (w - 4) * pct / 100;
    if (fw > 0) {
        fillRect(x + 2, y + 2, fw, h - 4, fc);
    }
}

static void drawSignalBars(int x, int y, int rssi)
{
    int level = 1;
    if (rssi >= -50) level = 4;
    else if (rssi >= -62) level = 3;
    else if (rssi >= -74) level = 2;
    const int base_y = y + 18;
    for (int i = 0; i < 4; ++i) {
        const int h = 5 + i * 4;
        const uint32_t c = (i < level) ? C_CYAN : C_BORDER;
        fillRect(x + i * 6, base_y - h, 4, h, c);
    }
}

static void drawPill(int x, int y, int w, int h, const char *text, uint32_t color)
{
    fillRoundRect(x, y, w, h, h / 2, C_CARD_ALT);
    drawFrame(x, y, w, h, color);
    centerText(g_font_16, text, {x, y, w, h}, color);
}

static void drawButton(const UiRect &r, const char *label, uint32_t accent, bool active_press, bool highlighted = false)
{
    const uint32_t bg = active_press ? C_CARD_ALT : (highlighted ? C_CARD_ALT : C_CARD);
    fillRoundRect(r.x, r.y, r.w, r.h, 10, bg);
    drawFrame(r.x, r.y, r.w, r.h, accent);
    centerText(g_font_16, label, r, active_press ? C_CYAN : C_TEXT);
}

static void pushRegion(int y0, int y1)
{
    if (s_panel == nullptr) return;
    if (y0 < 0) y0 = 0;
    if (y1 > LCD_H) y1 = LCD_H;
    if (y1 <= y0) return;
    (void)esp_lcd_panel_draw_bitmap(s_panel, 0, y0, LCD_W, y1,
                                    s_fb + static_cast<size_t>(y0) * LCD_W * BPP);
}

/* ---------------- 仪表盘绘制 ---------------- */
static void renderDashboard(const PeriphUiInfo &info, const U4ApBrief *aps, unsigned ap_shown,
                            int total_aps, bool efuse_ok, int pressed_btn)
{
    fillRect(0, 0, LCD_W, LCD_H, C_BG);

    /* 顶栏 */
    fillRect(0, 0, LCD_W, 78, C_CARD);
    fillRect(0, 77, LCD_W, 2, C_CYAN);
    drawText(g_font_24, "Ledge 面板", 12, 10, C_TEXT);
    char time_str[40] = {};
    const uint32_t up_s = nowMs() / 1000U;
    snprintf(time_str, sizeof(time_str), "运行 %02u:%02u:%02u",
             static_cast<unsigned>((up_s / 3600U) % 100U),
             static_cast<unsigned>((up_s / 60U) % 60U),
             static_cast<unsigned>(up_s % 60U));
    drawText(g_font_16, time_str, 14, 50, C_MUTED);

    int batt_pct = info.battery_pct_valid ? static_cast<int>(info.battery_pct) : 0;
    char pct_top[16] = {};
    snprintf(pct_top, sizeof(pct_top), "%d%%", info.battery_pct_valid ? batt_pct : 0);
    drawBatteryIcon(196, 12, 40, 20, info.battery_pct_valid ? batt_pct : 0, info.charging != 0);
    drawText(g_font_16, pct_top, 200, 40, C_GREEN, 60);

    /* 卡片 1：电源 AXP2101 */
    fillRoundRect(10, 88, 242, 166, 12, C_CARD);
    drawFrame(10, 88, 242, 166, C_BORDER);
    drawText(g_font_16, "电源 · AXP2101", 22, 98, C_CYAN);
    drawPill(198, 96, 44, 24, info.pmic_ok ? "正常" : "异常", info.pmic_ok ? C_GREEN : C_RED);

    snprintf(pct_top, sizeof(pct_top), "%d%%", info.battery_pct_valid ? batt_pct : 0);
    drawBigAscii(pct_top, 22, 128, 2, C_TEXT);
    drawProgressBar(22, 168, 218, 12, info.battery_pct_valid ? batt_pct : 0, C_GREEN);

    char line[64] = {};
    snprintf(line, sizeof(line), "USB:%s 电池:%s %s",
             info.vbus_present ? "在线" : "断开",
             info.bat_present ? "在位" : "无",
             info.charging ? "充电中" : "");
    drawText(g_font_16, line, 22, 190, C_TEXT, 220);

    const unsigned a1_int = info.aldo1_mv / 1000, a1_dec = (info.aldo1_mv % 1000) / 10;
    const unsigned a3_int = info.aldo3_mv / 1000, a3_dec = (info.aldo3_mv % 1000) / 10;
    snprintf(line, sizeof(line), "ALDO1 %u.%02uV  ALDO3 %u.%02uV", a1_int, a1_dec, a3_int, a3_dec);
    drawText(g_font_16, line, 22, 218, C_MUTED);

    /* 卡片 2：网络 U4 ESSL */
    fillRoundRect(10, 264, 242, 204, 12, C_CARD);
    drawFrame(10, 264, 242, 204, C_BORDER);
    drawText(g_font_16, "网络 · U4 ESSL", 22, 274, C_CYAN);
    drawPill(196, 272, 48, 24, (total_aps >= 0) ? "就绪" : "扫描", (total_aps >= 0) ? C_GREEN : C_AMBER);

    snprintf(line, sizeof(line), "AP数:%d  eFuse:%s", total_aps, efuse_ok ? "3.3V" : "未确认");
    drawText(g_font_16, line, 22, 306, C_TEXT);
    fillRect(22, 330, 218, 1, C_BORDER);

    for (int i = 0; i < 4; ++i) {
        const int row_y = 340 + i * 31;
        if (static_cast<unsigned>(i) < ap_shown) {
            char rssi_str[16] = {};
            snprintf(rssi_str, sizeof(rssi_str), "%d", aps[i].rssi);
            drawText(g_font_16, aps[i].ssid, 24, row_y + 3, C_TEXT, 150);
            drawText(g_font_16, rssi_str, 178, row_y + 3, C_MUTED, 34);
            drawSignalBars(214, row_y, aps[i].rssi);
        } else if (i == 0) {
            drawText(g_font_16, "正在等待 U4 扫描结果...", 24, row_y + 3, C_MUTED, 210);
        } else {
            fillRect(24, row_y + 10, 60, 1, C_CARD_ALT);
        }
    }

    /* 卡片 3：音频 CS43131 + MIC 电平 */
    fillRoundRect(10, 478, 242, 224, 12, C_CARD);
    drawFrame(10, 478, 242, 224, C_BORDER);
    drawText(g_font_16, "音频 · CS43131", 22, 488, C_CYAN);
    drawText(g_font_16, info.hp_present ? "耳机:已插入" : "耳机:未插入", 160, 488,
             info.hp_present ? C_GREEN : C_MUTED, 92);

    drawButton(RECT_VOL_MINUS, "-", C_CYAN, pressed_btn == BTN_VOL_MINUS);
    char vol_str[16] = {};
    snprintf(vol_str, sizeof(vol_str), "%u%%", info.dac_volume);
    drawBigAsciiCentered(vol_str, 131, 528, 2, info.dac_muted ? C_MUTED : C_TEXT);
    drawButton(RECT_VOL_PLUS, "+", C_CYAN, pressed_btn == BTN_VOL_PLUS);

    drawButton(RECT_MUTE, info.dac_muted ? "已静音" : "静音", info.dac_muted ? C_AMBER : C_MUTED,
               pressed_btn == BTN_MUTE);
    drawButton(RECT_TRY_TONE, "试听 1kHz", C_CYAN, pressed_btn == BTN_TRY_TONE);

    /* MIC 标签（电平条本身可局部刷新） */
    fillRect(MIC_METER_X, MIC_REFRESH_TOP, MIC_METER_W, 22, C_CARD);
    drawText(g_font_16, "MIC 电平", MIC_METER_X, MIC_REFRESH_TOP + 1, C_MUTED);
    char mic_num[16] = {};
    snprintf(mic_num, sizeof(mic_num), "%d", info.mic_peak);
    drawText(g_font_16, mic_num, 196, MIC_REFRESH_TOP + 1, C_MUTED, 50);

    /* 卡片 4：存储与按键 */
    fillRoundRect(10, 712, 242, 138, 12, C_CARD);
    drawFrame(10, 712, 242, 138, C_BORDER);
    drawText(g_font_16, "存储与按键", 22, 722, C_CYAN);

    UsbSdInfo usb_info = {};
    usb_sd_get_info(&usb_info);
    if (usb_info.state == USB_SD_STATE_USB_MSC || usb_info.state == USB_SD_STATE_SWITCHING) {
        drawText(g_font_16, "SD卡: USB共享", 22, 752, C_CYAN, 150);
        drawText(g_font_16, "电脑独占，本地FAT已卸载", 22, 778, C_MUTED, 224);
    } else {
    drawText(g_font_16, info.sd_mounted ? "SD卡: 已挂载" : "SD卡: 未插入", 22, 752,
             info.sd_mounted ? C_GREEN : C_AMBER, 150);
    if (info.sd_mounted && info.sd_capacity_mb > 0) {
        char cap_str[24] = {};
        const unsigned gb10 = (info.sd_capacity_mb * 10U) / 1024U;
        snprintf(cap_str, sizeof(cap_str), "%u.%uGB", gb10 / 10U, gb10 % 10U);
        drawText(g_font_16, cap_str, 168, 752, C_TEXT, 80);
        snprintf(line, sizeof(line), "可用 %u MB", info.sd_free_mb);
        drawText(g_font_16, line, 22, 778, C_MUTED, 180);
    } else {
        drawText(g_font_16, "插卡后自动挂载(DET=GPIO45)", 22, 778, C_MUTED, 220);
    }
    }

    snprintf(line, sizeof(line), "按键单击: %u 次", info.key_clicks);
    drawText(g_font_16, line, 22, 814, C_TEXT, 140);
    drawText(g_font_16, "松开触发", 164, 814, C_MUTED, 86);

    /* 底部操作栏 */
    char bright_label[24] = {};
    snprintf(bright_label, sizeof(bright_label), "亮度 %u%%", s_brightness);
    drawButton(RECT_BRIGHT, bright_label, C_MUTED, pressed_btn == BTN_BRIGHT);
    drawButton(RECT_TEST_PAGE, "屏检", C_CYAN, pressed_btn == BTN_TEST_PAGE);
    drawButton(RECT_PLAYER_PAGE, "播放器", C_GREEN, pressed_btn == BTN_PLAYER_PAGE);
}

/* 仅重绘 MIC 电平条所在条带（局部 push，快且无闪烁） */
static void renderMicMeterStrip(int mic_peak)
{
    /* 只清卡片内部底色（保留左右 x=10/251 边框线与卡片外背景不动） */
    fillRect(11, MIC_REFRESH_TOP, 240, MIC_REFRESH_BOTTOM - MIC_REFRESH_TOP, C_CARD);

    drawText(g_font_16, "MIC 电平", MIC_METER_X, MIC_REFRESH_TOP + 1, C_MUTED);
    char mic_num[16] = {};
    snprintf(mic_num, sizeof(mic_num), "%d", mic_peak);
    drawText(g_font_16, mic_num, 196, MIC_REFRESH_TOP + 1, C_MUTED, 50);

    /* 对数感（平方根）归一化：底噪 100~400 时有几格微亮，说话峰值上千时冲高 */
    const float root = sqrtf(mic_peak > 0 ? static_cast<float>(mic_peak) : 0.0f);
    int lit = static_cast<int>(root * 18.0f / 100.0f + 0.5f); /* 峰值 10000 对应满 18 格 */
    if (lit < 0) lit = 0;
    if (lit > 18) lit = 18;

    for (int i = 0; i < 18; ++i) {
        uint32_t c = C_CARD_ALT;
        if (i < lit) {
            c = (i < 11) ? C_GREEN : ((i < 15) ? C_AMBER : C_RED);
        }
        fillRoundRect(MIC_METER_X + i * 12, MIC_METER_Y, 10, MIC_METER_H, 3, c);
    }
}

/* ---------------- 屏检页绘制 ---------------- */
static void renderSelfCheckPage(int pattern, int pressed_btn)
{
    static const uint32_t solid_colors[] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x000000};
    static const char *const solid_names[] = {"纯红", "纯绿", "纯蓝", "纯白", "纯黑"};
    static const uint32_t bars[8] = {
        0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF, 0x000000
    };

    if (pattern < 5) {
        fillRect(0, 0, LCD_W, 850, solid_colors[pattern]);
    } else if (pattern == 5) {
        /* 8 根竖彩条：检查 RGB 通道、MIPI lane 与色序 */
        const int bar_h = 850;
        for (int i = 0; i < 8; ++i) {
            const int x0 = (i * LCD_W) / 8;
            const int x1 = ((i + 1) * LCD_W) / 8;
            fillRect(x0, 0, x1 - x0, bar_h, bars[i]);
        }
    } else {
        /* 32 级水平灰阶：检查亮度渐变与均匀性 */
        for (int i = 0; i < 32; ++i) {
            const uint8_t v = static_cast<uint8_t>(i * 255 / 31);
            const uint32_t c = (static_cast<uint32_t>(v) << 16) | (static_cast<uint32_t>(v) << 8) | v;
            const int y0 = (i * 850) / 32;
            const int y1 = ((i + 1) * 850) / 32;
            fillRect(0, y0, LCD_W, y1 - y0, c);
        }
    }

    /* 切换后的前 1.2 秒显示图案名称角标，随后消失保持画面干净 */
    if (nowMs() - s_pattern_switch_ms < 1200) {
        char name[32] = {};
        if (pattern < 5) {
            snprintf(name, sizeof(name), "%s (%d/7)", solid_names[pattern], pattern + 1);
        } else if (pattern == 5) {
            snprintf(name, sizeof(name), "8色彩条 (6/7)");
        } else {
            snprintf(name, sizeof(name), "32级灰阶 (7/7)");
        }
        fillRoundRect(66, 20, 130, 34, 8, C_BG);
        centerText(g_font_16, name, {66, 20, 130, 34}, C_TEXT);
    }

    /* 底部固定操作栏 */
    fillRect(0, 850, LCD_W, LCD_H - 850, C_BG);
    fillRect(0, 850, LCD_W, 2, C_CYAN);
    drawButton(RECT_NEXT_PATTERN, "下一种", C_CYAN, pressed_btn == BTN_NEXT_PATTERN);
    drawButton(RECT_BACK_DASH, "返回面板", C_GREEN, pressed_btn == BTN_BACK_DASH);
}

/* ---------------- 音乐播放器页 ---------------- */
static int clamp_list_page(int page, int track_count)
{
    const int max_page = (track_count > 0) ? ((track_count - 1) / P_ROWS_PER_PAGE) : 0;
    if (page < 0) return 0;
    if (page > max_page) return max_page;
    return page;
}

static UiRect player_row_rect(int row)
{
    return {12, 352 + row * 58, 238, 52};
}

static void format_mmss(uint32_t ms, char *out, size_t cap)
{
    const uint32_t sec = ms / 1000U;
    snprintf(out, cap, "%02u:%02u", static_cast<unsigned>((sec / 60U) % 1000U),
             static_cast<unsigned>(sec % 60U));
}

static void renderPlayerPage(const AudioPlayerSnapshot &snap, const UsbSdInfo &usb_info, int pressed_btn)
{
    fillRect(0, 0, LCD_W, LCD_H, C_BG);

    /* 顶栏 */
    fillRect(0, 0, LCD_W, 64, C_CARD);
    fillRect(0, 63, LCD_W, 2, C_CYAN);
    drawButton(P_RECT_BACK, "返回", C_MUTED, pressed_btn == BTN_BACK_DASH);
    drawText(g_font_24, "音乐播放器", 84, 14, C_TEXT);
    const bool is_usb = (usb_info.state == USB_SD_STATE_USB_MSC);
    drawPill(206, 18, 44, 24, is_usb ? "USB" : (usb_info.fat_mounted ? "SD" : "无卡"),
             is_usb ? C_CYAN : (usb_info.fat_mounted ? C_GREEN : C_AMBER));

    /* 当前曲目卡片 */
    fillRoundRect(10, 72, 242, 192, 12, C_CARD);
    drawFrame(10, 72, 242, 192, C_BORDER);

    char line[64] = {};
    if (snap.track_count > 0 && snap.track_index >= 0) {
        snprintf(line, sizeof(line), "曲目 %d/%d", snap.track_index + 1, snap.track_count);
    } else {
        snprintf(line, sizeof(line), "曲目 --/--");
    }
    drawText(g_font_16, line, 20, 84, C_MUTED, 130);

    const char *state_label = "已停止";
    uint32_t state_color = C_MUTED;
    switch (snap.state) {
    case PLAYER_STATE_PLAYING: state_label = "播放中"; state_color = C_GREEN; break;
    case PLAYER_STATE_PAUSED:  state_label = "已暂停"; state_color = C_AMBER; break;
    case PLAYER_STATE_SCANNING: state_label = "扫描中"; state_color = C_CYAN; break;
    case PLAYER_STATE_USB_BUSY: state_label = "USB占用"; state_color = C_CYAN; break;
    case PLAYER_STATE_NO_SD:   state_label = "无SD卡"; state_color = C_AMBER; break;
    case PLAYER_STATE_ERROR:   state_label = "播放错误"; state_color = C_RED; break;
    default: break;
    }
    drawPill(154, 80, 90, 24, state_label, state_color);

    drawText(g_font_16, snap.current_name[0] ? snap.current_name : "（点击列表选择音乐）",
             20, 110, C_TEXT, 222);

    const char *dot = strrchr(snap.current_name, '.');
    char fmt[24] = "AUDIO";
    if (dot != nullptr && dot[1] != '\0') {
        for (int i = 0; i < 7 && dot[1 + i] != '\0'; ++i) {
            char c = dot[1 + i];
            fmt[i] = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 32) : c;
            fmt[i + 1] = '\0';
        }
    }
    if (snap.sample_rate > 0) {
        snprintf(line, sizeof(line), "%s  %uHz  %dch", fmt, static_cast<unsigned>(snap.sample_rate),
                 static_cast<int>(snap.channels));
    } else {
        snprintf(line, sizeof(line), "%s  待机", fmt);
    }
    drawText(g_font_16, line, 20, 134, C_MUTED, 222);

    int prog_pct = 0;
    if (snap.duration_ms > 0 && snap.position_ms > 0) {
        uint64_t p = static_cast<uint64_t>(snap.position_ms) * 100ULL / snap.duration_ms;
        prog_pct = static_cast<int>(p > 100ULL ? 100ULL : p);
    }
    drawProgressBar(20, 162, 222, 12, prog_pct, C_CYAN);
    char t_pos[16], t_dur[16];
    format_mmss(snap.position_ms, t_pos, sizeof(t_pos));
    format_mmss(snap.duration_ms, t_dur, sizeof(t_dur));
    drawText(g_font_16, t_pos, 20, 182, C_TEXT, 80);
    drawText(g_font_16, snap.duration_ms > 0 ? t_dur : "--:--", 186, 182, C_MUTED, 56);
    drawText(g_font_16, snap.duration_ms == 0 ? "(流式时长未知)" : "", 84, 182, C_MUTED, 100);

    /* 音量行 */
    drawButton(P_RECT_VOL_MINUS, "-", C_CYAN, pressed_btn == BTN_VOL_MINUS);
    char vlabel[24] = {};
    if (snap.muted) {
        snprintf(vlabel, sizeof(vlabel), "已静音");
    } else {
        snprintf(vlabel, sizeof(vlabel), "音量 %u%%", static_cast<unsigned>(snap.volume));
    }
    drawButton(P_RECT_MUTE, vlabel, snap.muted ? C_AMBER : C_CYAN, pressed_btn == BTN_MUTE);
    drawProgressBar(80, 250, 102, 6, static_cast<int>(snap.volume), snap.muted ? C_AMBER : C_GREEN);
    drawButton(P_RECT_VOL_PLUS, "+", C_CYAN, pressed_btn == BTN_VOL_PLUS);

    /* 播放控制 */
    drawButton(P_RECT_PREV, "上一曲", C_CYAN, pressed_btn == BTN_P_PREV);
    drawButton(P_RECT_PLAY, snap.state == PLAYER_STATE_PLAYING ? "暂停" : "播放", C_GREEN,
               pressed_btn == BTN_P_PLAY);
    drawButton(P_RECT_NEXT, "下一曲", C_CYAN, pressed_btn == BTN_P_NEXT);

    /* 播放列表 */
    snprintf(line, sizeof(line), "SD 列表(%d首)", snap.track_count);
    drawText(g_font_16, line, 16, 330, C_CYAN, 180);
    const int cur_page = clamp_list_page(s_list_page, snap.track_count);
    const int max_page = (snap.track_count > 0) ? ((snap.track_count - 1) / P_ROWS_PER_PAGE) : 0;
    char pg[24];
    snprintf(pg, sizeof(pg), "%d/%d", cur_page + 1, max_page + 1);
    drawText(g_font_16, pg, 206, 330, C_MUTED, 48);

    for (int i = 0; i < P_ROWS_PER_PAGE; ++i) {
        const UiRect r = player_row_rect(i);
        const int idx = cur_page * P_ROWS_PER_PAGE + i;
        const bool valid = (idx >= 0 && idx < snap.track_count);
        const bool current = valid && (idx == snap.track_index);
        fillRoundRect(r.x, r.y, r.w, r.h, 8, current ? C_CARD_ALT : C_CARD);
        drawFrame(r.x, r.y, r.w, r.h, current ? C_CYAN : C_BORDER);
        if (current) {
            fillRect(r.x, r.y + 8, 4, r.h - 16, C_CYAN);
        }
        if (valid) {
            char name[256];
            name[0] = '\0';
            audio_player_get_track_name(idx, name, sizeof(name));
            char num[12];
            snprintf(num, sizeof(num), "%d.", idx + 1);
            drawText(g_font_16, num, r.x + 8, r.y + 18, current ? C_CYAN : C_MUTED, 28);
            drawText(g_font_16, name, r.x + 38, r.y + 18, current ? C_CYAN : C_TEXT, 192);
        } else {
            drawText(g_font_16, "-", r.x + 12, r.y + 18, C_BORDER, 100);
        }
    }

    drawButton(P_RECT_PAGE_PREV, "上一页", cur_page > 0 ? C_MUTED : C_BORDER,
               pressed_btn == BTN_P_PAGE_PREV);
    drawButton(P_RECT_PAGE_NEXT, "下一页", cur_page < max_page ? C_MUTED : C_BORDER,
               pressed_btn == BTN_P_PAGE_NEXT);
    drawButton(P_RECT_RESCAN, "重扫", C_CYAN, pressed_btn == BTN_P_RESCAN);

    /* USB 磁盘模式切换按钮 */
    const char *usb_label = "进入 USB 磁盘模式";
    uint32_t usb_color = C_CYAN;
    if (usb_info.state == USB_SD_STATE_USB_MSC) {
        usb_label = "退出 USB 磁盘(归还本地)";
        usb_color = C_GREEN;
    } else if (usb_info.want_usb && usb_info.state != USB_SD_STATE_LOCAL) {
        usb_label = "取消 USB 磁盘请求";
        usb_color = C_AMBER;
    } else if (usb_info.state == USB_SD_STATE_SWITCHING) {
        usb_label = "USB 模式切换中...";
        usb_color = C_AMBER;
    }
    drawButton(P_RECT_USB, usb_label, usb_color, pressed_btn == BTN_P_USB);

    /* 状态提示与按键提示 */
    const char *msg = (is_usb || snap.state == PLAYER_STATE_USB_BUSY) ? usb_info.status_msg : snap.status_msg;
    drawText(g_font_16, msg, 14, 874, snap.state == PLAYER_STATE_ERROR ? C_RED : C_MUTED, 236);
    drawText(g_font_16, "单击:播放 双击:切页 三击:USB", 14, 898, C_MUTED, 236);
}

static void pushFullFrame()
{
    pushRegion(0, LCD_H);
}

/* ---------------- 触摸命中与动作 ---------------- */
static bool pointInRect(int x, int y, const UiRect &r)
{
    return x >= r.x && x < (r.x + r.w) && y >= r.y && y < (r.y + r.h);
}

static int hitTestButton(int x, int y, int page)
{
    if (page == 1) {
        if (pointInRect(x, y, RECT_NEXT_PATTERN)) return BTN_NEXT_PATTERN;
        if (pointInRect(x, y, RECT_BACK_DASH)) return BTN_BACK_DASH;
        return BTN_NONE;
    }
    if (page == 2) {
        if (pointInRect(x, y, P_RECT_BACK)) return BTN_BACK_DASH;
        if (pointInRect(x, y, P_RECT_VOL_MINUS)) return BTN_VOL_MINUS;
        if (pointInRect(x, y, P_RECT_VOL_PLUS)) return BTN_VOL_PLUS;
        if (pointInRect(x, y, P_RECT_MUTE)) return BTN_MUTE;
        if (pointInRect(x, y, P_RECT_PREV)) return BTN_P_PREV;
        if (pointInRect(x, y, P_RECT_PLAY)) return BTN_P_PLAY;
        if (pointInRect(x, y, P_RECT_NEXT)) return BTN_P_NEXT;
        if (pointInRect(x, y, P_RECT_PAGE_PREV)) return BTN_P_PAGE_PREV;
        if (pointInRect(x, y, P_RECT_PAGE_NEXT)) return BTN_P_PAGE_NEXT;
        if (pointInRect(x, y, P_RECT_RESCAN)) return BTN_P_RESCAN;
        if (pointInRect(x, y, P_RECT_USB)) return BTN_P_USB;
        for (int i = 0; i < P_ROWS_PER_PAGE; ++i) {
            if (pointInRect(x, y, player_row_rect(i))) {
                return BTN_P_ROW0 + i;
            }
        }
        return BTN_NONE;
    }
    if (pointInRect(x, y, RECT_VOL_MINUS)) return BTN_VOL_MINUS;
    if (pointInRect(x, y, RECT_VOL_PLUS)) return BTN_VOL_PLUS;
    if (pointInRect(x, y, RECT_MUTE)) return BTN_MUTE;
    if (pointInRect(x, y, RECT_TRY_TONE)) return BTN_TRY_TONE;
    if (pointInRect(x, y, RECT_BRIGHT)) return BTN_BRIGHT;
    if (pointInRect(x, y, RECT_TEST_PAGE)) return BTN_TEST_PAGE;
    if (pointInRect(x, y, RECT_PLAYER_PAGE)) return BTN_PLAYER_PAGE;
    return BTN_NONE;
}

static void nextSelfCheckPattern(void)
{
    s_pattern_idx = (s_pattern_idx + 1) % 7;
    s_pattern_switch_ms = nowMs();
}

static void executeButtonAction(int btn)
{
    switch (btn) {
    case BTN_VOL_MINUS:
        periph_ui_volume_step(-5);
        break;
    case BTN_VOL_PLUS:
        periph_ui_volume_step(+5);
        break;
    case BTN_MUTE:
        periph_ui_toggle_mute();
        break;
    case BTN_TRY_TONE:
        periph_ui_request_tone();
        break;
    case BTN_BRIGHT: {
        /* 亮度按 30% → 50% → 75% → 100% 循环 */
        static const uint8_t steps[] = {30, 50, 75, 100};
        int next = 0;
        for (int i = 0; i < 4; ++i) {
            if (steps[i] == s_brightness) {
                next = (i + 1) % 4;
                break;
            }
        }
        s_brightness = steps[next];
        (void)lcd_touch_set_brightness(s_brightness);
        ESP_LOGI(TAG, "背光亮度切换为 %u%%", static_cast<unsigned>(s_brightness));
        break;
    }
    case BTN_TEST_PAGE:
        s_page = 1;
        s_pattern_idx = 0;
        s_pattern_switch_ms = nowMs();
        ESP_LOGI(TAG, "进入屏检模式（点击「下一种」切换纯色/彩条/灰阶）");
        break;
    case BTN_PLAYER_PAGE:
        s_page = 2;
        ESP_LOGI(TAG, "进入音乐播放器页");
        break;
    case BTN_P_PREV:
        audio_player_play_prev();
        break;
    case BTN_P_PLAY:
        audio_player_toggle_play_pause();
        break;
    case BTN_P_NEXT:
        audio_player_play_next();
        break;
    case BTN_P_USB:
        usb_sd_toggle_mode();
        ESP_LOGI(TAG, "请求切换 USB 磁盘模式");
        break;
    case BTN_P_RESCAN:
        audio_player_rescan();
        break;
    case BTN_P_PAGE_PREV:
        if (s_list_page > 0) --s_list_page;
        break;
    case BTN_P_PAGE_NEXT: {
        AudioPlayerSnapshot snap = {};
        audio_player_get_snapshot(&snap);
        s_list_page = clamp_list_page(s_list_page + 1, snap.track_count);
        break;
    }

    case BTN_NEXT_PATTERN:
        nextSelfCheckPattern();
        break;
    case BTN_BACK_DASH:
        s_page = 0;
        ESP_LOGI(TAG, "返回仪表盘");
        break;
    default:
        if (btn >= BTN_P_ROW0 && btn < BTN_P_ROW0 + P_ROWS_PER_PAGE) {
            AudioPlayerSnapshot snap = {};
            audio_player_get_snapshot(&snap);
            const int cur_page = clamp_list_page(s_list_page, snap.track_count);
            const int idx = cur_page * P_ROWS_PER_PAGE + (btn - BTN_P_ROW0);
            if (idx >= 0 && idx < snap.track_count) {
                audio_player_play_index(idx);
                ESP_LOGI(TAG, "列表点选曲目 index=%d", idx);
            }
        }
        break;
    }
}

extern "C" void board_ui_task(void *pvParameters)
{
    /* UI 自带 PSRAM 帧缓冲，lcd_touch_demo() 分配的 12KB 行带缓冲直接归还 */
    if (pvParameters != nullptr) {
        heap_caps_free(pvParameters);
    }

    s_panel = lcd_touch_panel();
    s_touch = lcd_touch_handle();
    if (s_panel == nullptr || s_touch == nullptr) {
        ESP_LOGE(TAG, "LCD 或触摸句柄为空，UI 任务退出");
        vTaskDelete(nullptr);
        return;
    }

    s_fb = static_cast<uint8_t *>(heap_caps_malloc(FB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (s_fb == nullptr) {
        ESP_LOGE(TAG, "PSRAM 帧缓冲分配失败 (%u B)，UI 任务退出", static_cast<unsigned>(FB_BYTES));
        vTaskDelete(nullptr);
        return;
    }
    memset(s_fb, 0, FB_BYTES);

    bool need_full_redraw = true;
    int last_drawn_page = -1;   /* 物理按键切页时立即触发整屏重绘 */
    bool touch_was_down = false;
    int active_btn = 0;
    uint16_t last_touch_x = 0xFFFF, last_touch_y = 0xFFFF;
    uint32_t last_full_ms = nowMs();
    uint32_t last_mic_ms = 0;

    ESP_LOGI(TAG, "中文仪表盘 UI 已启动（PSRAM 帧缓冲 %u B）", static_cast<unsigned>(FB_BYTES));

    while (1) {
        /* 1. 触摸读取（按下记录高亮，松开在按钮内才执行动作） */
        uint16_t tx = 0xFFFF, ty = 0xFFFF;
        bool touching = false;
        if (esp_lcd_touch_read_data(s_touch) == ESP_OK) {
            uint16_t xs[1] = {}, ys[1] = {}, strengths[1] = {};
            uint8_t count = 0;
            if (esp_lcd_touch_get_coordinates(s_touch, xs, ys, strengths, &count, 1) && count > 0) {
                touching = true;
                tx = xs[0];
                ty = ys[0];
            }
        }

        if (touching) {
            if (!touch_was_down) {
                touch_was_down = true;
                active_btn = hitTestButton(tx, ty, s_page);
                need_full_redraw = true;
                ESP_LOGI(TAG, "触摸按下 x=%u y=%u (btn=%d)", static_cast<unsigned>(tx),
                         static_cast<unsigned>(ty), active_btn);
            }
            last_touch_x = tx;
            last_touch_y = ty;
        } else if (touch_was_down) {
            /* 松开：必须在按钮区域内松开才触发对应按钮；屏检模式下点击上方色块区也可切下一种 */
            const int up_btn = hitTestButton(last_touch_x, last_touch_y, s_page);
            if (active_btn != BTN_NONE && up_btn == active_btn) {
                executeButtonAction(active_btn);
            } else if (s_page == 1 && active_btn == BTN_NONE && last_touch_y < 845) {
                nextSelfCheckPattern();
            }
            active_btn = BTN_NONE;
            touch_was_down = false;
            need_full_redraw = true;
        }

        /* 2. 数据刷新与绘制 */
        PeriphUiInfo info = {};
        periph_ui_get_info(&info);
        U4ApBrief aps[4] = {};
        const unsigned ap_shown = u4_essl_ui_top_aps(aps, 4);
        const int total_aps = u4_essl_ui_ap_count();
        const bool efuse_ok = u4_essl_ui_efuse_ok();
        const uint32_t t = nowMs();

        if (last_drawn_page != s_page) {
            last_drawn_page = s_page;
            need_full_redraw = true;
        }
        const uint32_t full_period_ms = (s_page == 2) ? 400U : 1000U;
        if (need_full_redraw || (t - last_full_ms >= full_period_ms)) {
            need_full_redraw = false;
            last_full_ms = t;
            last_mic_ms = t;
            if (s_page == 0) {
                renderDashboard(info, aps, ap_shown, total_aps, efuse_ok, active_btn);
            } else if (s_page == 1) {
                renderSelfCheckPage(s_pattern_idx, active_btn);
            } else {
                AudioPlayerSnapshot player_snap = {};
                UsbSdInfo usb_info = {};
                audio_player_get_snapshot(&player_snap);
                usb_sd_get_info(&usb_info);
                s_list_page = clamp_list_page(s_list_page, player_snap.track_count);
                renderPlayerPage(player_snap, usb_info, active_btn);
            }
            pushFullFrame();
        } else if (s_page == 0 && (t - last_mic_ms >= 80U)) {
            /* 屏检页在角标 1.2s 到期时做一次整屏刷新，其余无需高频重画 */
            last_mic_ms = t;
            renderMicMeterStrip(info.mic_peak);
            pushRegion(MIC_REFRESH_TOP, MIC_REFRESH_BOTTOM);
        }

        /* 屏检角标到期消隐 */
        if (s_page == 1 && (t - s_pattern_switch_ms) < 1300U && (t - s_pattern_switch_ms) >= 1200U) {
            renderSelfCheckPage(s_pattern_idx, active_btn);
            pushFullFrame();
        }

        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

extern "C" bool board_ui_is_player_page(void)
{
    return s_page == 2;
}

extern "C" void board_ui_toggle_player_page(void)
{
    s_page = (s_page == 2) ? 0 : 2;
}
