#include "ui_theme.hpp"

#include <cstddef>

UiThemeMode UiTheme::s_mode = UiThemeMode::Light;
UiTheme::ModeChangedCb UiTheme::s_cb = nullptr;
void *UiTheme::s_cbUser = nullptr;

void UiTheme::setMode(UiThemeMode mode)
{
    if (s_mode == mode) {
        return;
    }
    s_mode = mode;
    /* 模式真的变了才广播：框架层据此重刷骨架 / 状态栏 / 指示器 / 覆盖层 */
    if (s_cb != nullptr) {
        s_cb(s_cbUser);
    }
}

void UiTheme::onModeChanged(ModeChangedCb cb, void *user)
{
    s_cb = cb;
    s_cbUser = user;
}

UiThemeMode UiTheme::mode()
{
    return s_mode;
}

uint32_t UiTheme::argb(tok::Color id)
{
    const tok::ColorPair &pair = tok::kColor[static_cast<std::size_t>(id)];
    return s_mode == UiThemeMode::Light ? pair.light : pair.dark;
}

lv_color_t UiTheme::color(tok::Color id)
{
    return lv_color_hex(argb(id) & 0x00FFFFFFU);
}

lv_opa_t UiTheme::opa(tok::Color id)
{
    return static_cast<lv_opa_t>((argb(id) >> 24) & 0xFFU);
}

void UiTheme::applyBg(lv_obj_t *obj, tok::Color id)
{
    lv_obj_set_style_bg_color(obj, color(id), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, opa(id), LV_PART_MAIN);
}

void UiTheme::applyTextColor(lv_obj_t *obj, tok::Color id)
{
    lv_obj_set_style_text_color(obj, color(id), LV_PART_MAIN);
    /* 图标是 A8 位图，颜色靠 image_recolor 表达（S1 §5.1「默认 currentColor」）。
       这里一并写入，调用方不必区分 label 与 image，图标着色与文字着色保持同一个入口。 */
    lv_obj_set_style_image_recolor(obj, color(id), LV_PART_MAIN);
    lv_obj_set_style_image_recolor_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
}

void UiTheme::applyBorder(lv_obj_t *obj, tok::Color id, int32_t widthPx)
{
    lv_obj_set_style_border_color(obj, color(id), LV_PART_MAIN);
    lv_obj_set_style_border_width(obj, widthPx, LV_PART_MAIN);
    lv_obj_set_style_border_opa(obj, opa(id), LV_PART_MAIN);
}

void UiTheme::applyShadow(lv_obj_t *obj, tok::Shadow id, int32_t pxPerDu)
{
    const tok::ShadowSpec &spec = tok::kShadow[static_cast<std::size_t>(id)];
    if (s_mode == UiThemeMode::Dark) {
        /* 深色模式投影不生效：必须显式清零，否则浅色时期写下的投影会残留（docs/09 §4.3-9） */
        lv_obj_set_style_shadow_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_shadow_width(obj, 0, LV_PART_MAIN);
        lv_obj_set_style_shadow_offset_x(obj, 0, LV_PART_MAIN);
        lv_obj_set_style_shadow_offset_y(obj, 0, LV_PART_MAIN);
        return;
    }

    lv_obj_set_style_shadow_color(obj, color(tok::Color::ShadowColor), LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_x(obj, spec.x * pxPerDu, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(obj, spec.y * pxPerDu, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(obj, spec.blur * pxPerDu, LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(obj, static_cast<lv_opa_t>(spec.opacityPermille * 255 / 1000), LV_PART_MAIN);
}
