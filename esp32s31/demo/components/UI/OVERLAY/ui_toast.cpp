#include "ui_overlay.hpp"

#include <cstring>

#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_frame.hpp"
#include "ui_icon.hpp"
#include "ui_material.hpp"
#include "ui_press.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

/*
 * Toast（S2 §7.2）：带高 = Toast 高 + 8du（单行 48du / 双行 64du），推挤内容区。
 * 同时最多 1 条；替换时旧条 150ms 淡出后新条 250ms 淡入 + 自上方 8du 滑入；
 * 同类型同文案只刷新时长。success / info / warn 不响应点击也不消费手势，
 * error 常驻并带「知道了」动作。
 */

void UiOverlay::buildToast()
{
    lv_obj_t *band = UiFrame::toastRoot();
    if (band == nullptr) {
        return;
    }

    s_toastCapsule = lv_obj_create(band);
    lv_obj_remove_style_all(s_toastCapsule);
    lv_obj_clear_flag(s_toastCapsule, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(s_toastCapsule, UiBoard::px(ui::size(tok::Size::ToastRadius)), LV_PART_MAIN);
    /* 底色先铺 bg.elevated：磨砂层可用时被图片盖住，不可用时至少不是透明底 */
    lv_obj_set_style_bg_opa(s_toastCapsule, LV_OPA_COVER, LV_PART_MAIN);
    UiTheme::applyBg(s_toastCapsule, tok::Color::BgElevated);
    UiTheme::applyShadow(s_toastCapsule, tok::Shadow::ShadowCard, UiBoard::pxPerDu());
    lv_obj_add_flag(s_toastCapsule, LV_OBJ_FLAG_HIDDEN);

    s_toastRow = lv_obj_create(s_toastCapsule);
    lv_obj_remove_style_all(s_toastRow);
    lv_obj_clear_flag(s_toastRow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(s_toastRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_toastRow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_toastRow, UiBoard::px(ui::size(tok::Size::ToastIconGap)), LV_PART_MAIN);

    s_toastIcon = lv_image_create(s_toastRow);
    lv_obj_set_style_pad_all(s_toastIcon, 0, LV_PART_MAIN);
    UiIcon::apply(s_toastIcon, UiIconId::Info, ui::size(tok::Size::ToastIcon));

    s_toastText = lv_label_create(s_toastRow);
    lv_obj_set_style_pad_all(s_toastText, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_toastText, UiFont::get(tok::Type::Body), LV_PART_MAIN);
    UiTheme::applyTextColor(s_toastText, tok::Color::TextPrimary);
    lv_label_set_long_mode(s_toastText, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(s_toastText, "");

    /* error 专用动作：点击后 150ms 淡出 */
    s_toastAction = lv_obj_create(s_toastRow);
    lv_obj_remove_style_all(s_toastAction);
    lv_obj_clear_flag(s_toastAction, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_toastAction, LV_OBJ_FLAG_CLICKABLE);
    /* 固定宽而不是 LV_SIZE_CONTENT：showToast() 要在布局前就算出胶囊宽度，
       内容宽必须是一个不依赖父容器布局的确定值 */
    lv_obj_set_size(s_toastAction, UiBoard::px(ui::size(tok::Size::ToastActionWidth)), LV_SIZE_CONTENT);
    lv_obj_add_event_cb(s_toastAction, onToastAction, LV_EVENT_CLICKED, nullptr);

    s_toastActionLabel = lv_label_create(s_toastAction);
    lv_obj_set_style_pad_all(s_toastActionLabel, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_toastActionLabel, UiFont::get(tok::Type::Label), LV_PART_MAIN);
    UiTheme::applyTextColor(s_toastActionLabel, tok::Color::StateTextError);
    lv_label_set_text(s_toastActionLabel, "知道了");
    lv_obj_center(s_toastActionLabel);
    lv_obj_add_flag(s_toastAction, LV_OBJ_FLAG_HIDDEN);

    UiPress::attach(s_toastAction, UiPressStyle::TextDim);
}

uint8_t UiOverlay::measureToastLines(const char *text, int32_t maxTextWidthPx, int32_t *textWidthPx)
{
    lv_point_t size{};
    lv_text_get_size(&size, text, UiFont::get(tok::Type::Body), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x <= maxTextWidthPx) {
        *textWidthPx = size.x;
        return 1;
    }
    *textWidthPx = maxTextWidthPx;
    return 2;
}

void UiOverlay::toast(UiToastType type, const char *text)
{
    if (s_toastCapsule == nullptr || text == nullptr) {
        return;
    }

    if (s_toastShown) {
        if (type == s_toastType && std::strcmp(text, s_toastTextBuf) == 0) {
            restartToastTimer(); /* 同类合并：只刷新时长，不重新入场 */
            return;
        }

        s_pendingToastType = type;
        copyUtf8(s_pendingToastText, sizeof(s_pendingToastText), text);
        s_toastPending = true;
        hideToast(); /* 旧条先淡出，ready 后接新条 */
        return;
    }

    showToast(type, text);
}

/* 按当前类型落图标 / 底色 / 文字色：showToast() 与主题重刷共用同一套取色 */
void UiOverlay::applyToastLook()
{
    if (s_toastCapsule == nullptr) {
        return;
    }

    UiIconId icon = UiIconId::Info;
    tok::Color iconColor = tok::Color::AccentBase;
    if (s_toastType == UiToastType::Success) {
        icon = UiIconId::Check;
        iconColor = tok::Color::StateOnline;
    } else if (s_toastType == UiToastType::Warn) {
        icon = UiIconId::Warning;
        iconColor = tok::Color::StatePending;
    } else if (s_toastType == UiToastType::Error) {
        icon = UiIconId::Error;
        iconColor = tok::Color::StateError;
    }

    UiTheme::applyBg(s_toastCapsule, tok::Color::BgElevated);
    UiTheme::applyShadow(s_toastCapsule, tok::Shadow::ShadowCard, UiBoard::pxPerDu());
    UiIcon::apply(s_toastIcon, icon, ui::size(tok::Size::ToastIcon));
    UiTheme::applyTextColor(s_toastIcon, iconColor);
    if (s_toastText != nullptr) {
        UiTheme::applyTextColor(s_toastText, tok::Color::TextPrimary);
    }
    if (s_toastActionLabel != nullptr) {
        UiTheme::applyTextColor(s_toastActionLabel, tok::Color::StateTextError);
    }
}

void UiOverlay::showToast(UiToastType type, const char *text)
{
    s_toastType = type;
    copyUtf8(s_toastTextBuf, sizeof(s_toastTextBuf), text);

    lv_obj_t *band = UiFrame::toastRoot();
    const bool isError = type == UiToastType::Error;
    const int32_t padXPx = UiBoard::px(ui::size(tok::Size::ToastPadX));
    const int32_t iconPx = UiBoard::px(ui::size(tok::Size::ToastIcon));
    const int32_t iconGapPx = UiBoard::px(ui::size(tok::Size::ToastIconGap));
    const int32_t insetPx = UiBoard::px(ui::size(tok::Size::ToastInset));
    const int32_t padTopPx = UiBoard::px(ui::size(tok::Size::ToastBandPad));
    /* error 多一个动作按钮：它自己占宽，还要占一个 pad_column。
       不预留的话 flex 不收缩，按钮会被胶囊裁掉，命中测试也够不着。 */
    const int32_t actionPx = isError ? UiBoard::px(ui::size(tok::Size::ToastActionWidth)) : 0;
    const int32_t actionGapPx = isError ? iconGapPx : 0;
    const int32_t maxWidthPx = lv_obj_get_width(band) - 2 * insetPx;
    const int32_t maxTextWidthPx = maxWidthPx - 2 * padXPx - iconPx - iconGapPx - actionGapPx - actionPx;

    int32_t textWidthPx = 0;
    const uint8_t lines = measureToastLines(s_toastTextBuf, maxTextWidthPx, &textWidthPx);
    const int32_t heightPx =
        UiBoard::px(ui::size(lines == 1 ? tok::Size::ToastHeightOneLine : tok::Size::ToastHeightTwoLine));
    const int32_t lineHeightPx = UiFont::get(tok::Type::Body)->line_height;

    applyToastLook();

    lv_label_set_text(s_toastText, s_toastTextBuf);
    lv_obj_set_size(s_toastText, textWidthPx, lineHeightPx * lines);

    if (isError) {
        lv_obj_set_height(s_toastAction, heightPx); /* 动作区吃满胶囊高度，点击区尽量大 */
        lv_obj_clear_flag(s_toastAction, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_toastAction, LV_OBJ_FLAG_HIDDEN);
    }

    const int32_t widthPx = 2 * padXPx + iconPx + iconGapPx + textWidthPx + actionGapPx + actionPx;
    lv_obj_set_size(s_toastCapsule, widthPx, heightPx);
    lv_obj_set_size(s_toastRow, widthPx, heightPx);
    lv_obj_set_style_pad_left(s_toastRow, padXPx, LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_toastRow, padXPx, LV_PART_MAIN);
    lv_obj_set_x(s_toastCapsule, (lv_obj_get_width(band) - widthPx) / 2);
    lv_obj_clear_flag(s_toastCapsule, LV_OBJ_FLAG_HIDDEN);

    s_toastShown = true;
    /* 带高跟随行数推挤内容区：单行 48du / 双行 64du */
    UiFrame::setToastLines(lines);

    /* 磨砂底：快照背后画面并模糊；带还在动画时以整屏为背景源，几何才不会错 */
    UiMaterial::frost(s_toastCapsule, UiFrame::root(), tok::Color::BgElevated);

    /* 250ms 淡入 + 300ms standard 自上方 8du 滑入 */
    lv_anim_delete(&s_toastOpa, toastOpaStep);
    lv_anim_t fade;
    lv_anim_init(&fade);
    lv_anim_set_var(&fade, &s_toastOpa);
    lv_anim_set_exec_cb(&fade, toastOpaStep);
    lv_anim_set_values(&fade, 0, 255);
    lv_anim_set_duration(&fade, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&fade, lv_anim_path_ease_out);
    lv_anim_start(&fade);

    lv_anim_delete(&s_toastY, toastYStep);
    lv_anim_t slide;
    lv_anim_init(&slide);
    lv_anim_set_var(&slide, &s_toastY);
    lv_anim_set_exec_cb(&slide, toastYStep);
    lv_anim_set_values(&slide, 0, padTopPx); /* 起点比终点上移 8du */
    lv_anim_set_duration(&slide, ui::motion(tok::Motion::DurationStandard));
    lv_anim_set_path_cb(&slide, lv_anim_path_ease_out);
    lv_anim_start(&slide);

    restartToastTimer();
}

void UiOverlay::hideToast()
{
    if (!s_toastShown) {
        return;
    }

    if (s_toastTimer != nullptr) {
        lv_timer_delete(s_toastTimer);
        s_toastTimer = nullptr;
    }

    /* 带先收，内容区回位；Toast 本体 150ms 淡出 */
    UiFrame::setToastLines(0);

    lv_anim_delete(&s_toastOpa, toastOpaStep);
    lv_anim_t fade;
    lv_anim_init(&fade);
    lv_anim_set_var(&fade, &s_toastOpa);
    lv_anim_set_exec_cb(&fade, toastOpaStep);
    lv_anim_set_values(&fade, s_toastOpa, 0);
    lv_anim_set_duration(&fade, ui::motion(tok::Motion::DurationToastOut));
    lv_anim_set_path_cb(&fade, lv_anim_path_linear);
    lv_anim_set_ready_cb(&fade, toastHideReady);
    lv_anim_start(&fade);
}

void UiOverlay::restartToastTimer()
{
    if (s_toastTimer != nullptr) {
        lv_timer_delete(s_toastTimer);
        s_toastTimer = nullptr;
    }

    int32_t duration = 0;
    switch (s_toastType) {
    case UiToastType::Success:
        duration = ui::threshold(tok::Threshold::ToastSuccessMs);
        break;
    case UiToastType::Info:
        duration = ui::threshold(tok::Threshold::ToastInfoMs);
        break;
    case UiToastType::Warn:
        duration = ui::threshold(tok::Threshold::ToastWarnMs);
        break;
    case UiToastType::Error:
    default:
        return; /* error 常驻，只能靠「知道了」关闭 */
    }

    s_toastTimer = lv_timer_create(onToastTimer, static_cast<uint32_t>(duration), nullptr);
    lv_timer_set_repeat_count(s_toastTimer, 1);
}

void UiOverlay::onToastTimer(lv_timer_t *timer)
{
    (void)timer;
    s_toastTimer = nullptr; /* 一次性定时器，跑完即失效 */
    hideToast();
}

void UiOverlay::onToastAction(lv_event_t *e)
{
    (void)e;
    hideToast();
}

void UiOverlay::toastOpaStep(void *var, int32_t value)
{
    (void)var;

    s_toastOpa = value;
    if (s_toastCapsule != nullptr) {
        lv_obj_set_style_opa(s_toastCapsule, static_cast<lv_opa_t>(value), LV_PART_MAIN);
    }
}

void UiOverlay::toastYStep(void *var, int32_t value)
{
    (void)var;

    s_toastY = value;
    if (s_toastCapsule != nullptr) {
        lv_obj_set_y(s_toastCapsule, value);
    }
}

void UiOverlay::toastHideReady(lv_anim_t *anim)
{
    (void)anim;

    s_toastShown = false;
    if (s_toastCapsule != nullptr) {
        lv_obj_add_flag(s_toastCapsule, LV_OBJ_FLAG_HIDDEN);
    }

    if (s_toastPending) {
        s_toastPending = false;
        showToast(s_pendingToastType, s_pendingToastText);
    }
}
