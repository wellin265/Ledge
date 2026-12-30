#pragma once

#include <cstdint>

#include "lvgl.h"
#include "ui_tokens_gen.h"

/*
 * 主题：把令牌色值按当前明暗模式落到 LVGL 样式上。
 * 色值唯一来源是 tokens.json，页面与组件禁止写死颜色。
 */
enum class UiThemeMode : uint8_t {
    Light = 0,
    Dark = 1,
};

class UiTheme {
public:
    /* 模式变更通知：框架层据此重刷骨架 / 状态栏 / 指示器 / 覆盖层。
       页面层不需要订阅——各自的 refresh() 会自行比对 UiTheme::mode() 并重刷。 */
    using ModeChangedCb = void (*)(void *user);

    static void setMode(UiThemeMode mode);
    static UiThemeMode mode();
    static void onModeChanged(ModeChangedCb cb, void *user);

    /* 令牌色（含 alpha），0xAARRGGBB */
    static uint32_t argb(tok::Color id);
    static lv_color_t color(tok::Color id);
    static lv_opa_t opa(tok::Color id);

    static void applyBg(lv_obj_t *obj, tok::Color id);
    static void applyTextColor(lv_obj_t *obj, tok::Color id);
    static void applyBorder(lv_obj_t *obj, tok::Color id, int32_t widthPx);

    /* 令牌投影；深色模式下投影不生效（显式清零），由调用方改用 line.hairline 分层 */
    static void applyShadow(lv_obj_t *obj, tok::Shadow id, int32_t pxPerDu);

private:
    static UiThemeMode s_mode;
    static ModeChangedCb s_cb;
    static void *s_cbUser;
};
