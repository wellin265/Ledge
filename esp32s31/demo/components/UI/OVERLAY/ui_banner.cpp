#include "ui_overlay.hpp"

#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_frame.hpp"
#include "ui_icon.hpp"
#include "ui_press.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

/*
 * StatusBanner（S2 §7.3）：44du 带里的 222du 胶囊，推挤内容区、常驻、
 * 不可滑动或点空白关闭，只能靠动作按钮或条件解除。
 */

void UiOverlay::buildBanner()
{
    lv_obj_t *band = UiFrame::bannerRoot();
    if (band == nullptr) {
        return;
    }

    const int32_t heightPx = UiBoard::px(ui::size(tok::Size::StatusBannerHeight));
    const int32_t insetPx = UiBoard::px(ui::size(tok::Size::StatusBannerInset));
    const int32_t padXPx = UiBoard::px(ui::size(tok::Size::StatusBannerPadX));
    const int32_t iconGapPx = UiBoard::px(ui::size(tok::Size::StatusBannerIconGap));
    const int32_t touchMinPx = UiBoard::px(ui::size(tok::Size::TouchMin));

    /* 胶囊：屏宽 - 2 x 20du，圆角 12du，底色按类型取 pill.error / pill.pending */
    s_bannerCapsule = lv_obj_create(band);
    lv_obj_remove_style_all(s_bannerCapsule);
    lv_obj_clear_flag(s_bannerCapsule, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_bannerCapsule, lv_obj_get_width(band) - 2 * insetPx, heightPx);
    lv_obj_set_pos(s_bannerCapsule, insetPx, 0);
    lv_obj_set_style_radius(s_bannerCapsule, UiBoard::px(ui::size(tok::Size::StatusBannerRadius)), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_bannerCapsule, LV_OPA_COVER, LV_PART_MAIN);
    UiTheme::applyBg(s_bannerCapsule, tok::Color::PillPending);
    /* 条件区初始高度为 0，靠父容器裁剪隐藏；这里再显式置 HIDDEN，
       避免对象树出现「hid=0 但不可见」的假象，也避免 0 高时参与命中测试 */
    lv_obj_add_flag(s_bannerCapsule, LV_OBJ_FLAG_HIDDEN);

    /* 内容行：图标 + 单行文案 + 可选动作；整行一起做 250ms fade */
    s_bannerRow = lv_obj_create(s_bannerCapsule);
    lv_obj_remove_style_all(s_bannerRow);
    lv_obj_clear_flag(s_bannerRow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_bannerRow, lv_obj_get_width(s_bannerCapsule), heightPx);
    lv_obj_set_pos(s_bannerRow, 0, 0);
    lv_obj_set_flex_flow(s_bannerRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_bannerRow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(s_bannerRow, padXPx, LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_bannerRow, padXPx, LV_PART_MAIN);
    lv_obj_set_style_pad_column(s_bannerRow, iconGapPx, LV_PART_MAIN);
    /* 入场是 0 -> 255 的 fade，初值必须落在 0，否则首次显示会先闪一帧满透明度 */
    lv_obj_set_style_opa(s_bannerRow, 0, LV_PART_MAIN);

    s_bannerIcon = lv_image_create(s_bannerRow);
    lv_obj_set_style_pad_all(s_bannerIcon, 0, LV_PART_MAIN);
    UiIcon::apply(s_bannerIcon, UiIconId::Warning, ui::size(tok::Size::StatusBannerIcon));

    s_bannerText = lv_label_create(s_bannerRow);
    lv_obj_set_style_pad_all(s_bannerText, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_bannerText, UiFont::get(tok::Type::Body), LV_PART_MAIN);
    UiTheme::applyTextColor(s_bannerText, tok::Color::TextPrimary);
    lv_label_set_long_mode(s_bannerText, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(s_bannerText, 0);
    lv_obj_set_flex_grow(s_bannerText, 1);
    lv_label_set_text(s_bannerText, "");

    /* 动作按钮：label 11du/500，点击区不小于 44 x 44du */
    s_bannerAction = lv_obj_create(s_bannerRow);
    lv_obj_remove_style_all(s_bannerAction);
    lv_obj_clear_flag(s_bannerAction, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_bannerAction, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_bannerAction, LV_SIZE_CONTENT, heightPx);
    lv_obj_set_style_min_width(s_bannerAction, touchMinPx, LV_PART_MAIN);
    lv_obj_add_event_cb(s_bannerAction, onBannerAction, LV_EVENT_CLICKED, nullptr);

    s_bannerActionLabel = lv_label_create(s_bannerAction);
    lv_obj_set_style_pad_all(s_bannerActionLabel, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_bannerActionLabel, UiFont::get(tok::Type::Label), LV_PART_MAIN);
    lv_obj_center(s_bannerActionLabel);
    lv_obj_add_flag(s_bannerAction, LV_OBJ_FLAG_HIDDEN);

    /* 文字按钮不做缩放，只降透明度（S5 §4）；text_opa 会被子 label 继承 */
    UiPress::attach(s_bannerAction, UiPressStyle::TextDim);
}

/* 按当前类型落底色 / 图标 / 文字色：banner() 与主题重刷共用同一套取色 */
void UiOverlay::applyBannerLook()
{
    if (s_bannerCapsule == nullptr) {
        return;
    }

    const bool isError = s_bannerType == UiBannerType::Error;
    UiTheme::applyBg(s_bannerCapsule, isError ? tok::Color::PillError : tok::Color::PillPending);
    UiIcon::apply(s_bannerIcon, isError ? UiIconId::Error : UiIconId::Warning, ui::size(tok::Size::StatusBannerIcon));
    UiTheme::applyTextColor(s_bannerIcon, isError ? tok::Color::StateError : tok::Color::StatePending);
    if (s_bannerText != nullptr) {
        UiTheme::applyTextColor(s_bannerText, tok::Color::TextPrimary);
    }
    if (s_bannerActionLabel != nullptr) {
        UiTheme::applyTextColor(s_bannerActionLabel,
                                isError ? tok::Color::StateTextError : tok::Color::StateTextPending);
    }
}

void UiOverlay::banner(UiBannerType type, const char *text, const char *actionLabel, UiActionCb onAction,
                       void *user)
{
    if (s_bannerCapsule == nullptr) {
        return;
    }

    /* 同一时刻最多 1 条，error 优先于 pending：正在显示 error 时忽略 pending 请求 */
    if (s_bannerShown && s_bannerType == UiBannerType::Error && type == UiBannerType::Pending) {
        return;
    }

    s_bannerType = type;
    s_bannerCb = onAction;
    s_bannerUser = user;

    applyBannerLook();
    lv_label_set_text(s_bannerText, text != nullptr ? text : "");

    const bool hasAction = actionLabel != nullptr && actionLabel[0] != '\0';
    if (hasAction) {
        lv_label_set_text(s_bannerActionLabel, actionLabel);
        UiTheme::applyTextColor(s_bannerActionLabel,
                                type == UiBannerType::Error ? tok::Color::StateTextError : tok::Color::StateTextPending);
        lv_obj_clear_flag(s_bannerAction, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_bannerAction, LV_OBJ_FLAG_HIDDEN);
    }

    if (s_bannerShown) {
        return; /* 已在显示：只换内容，不重新入场 */
    }

    s_bannerShown = true;
    /* 带高 0 -> 44du，300ms standard，内容区被推挤并触发 onFrameChanged */
    UiFrame::setBannerVisible(true);
    /* 收起途中被重新拉起：取消待执行的隐藏，否则会把刚显示的胶囊藏掉 */
    if (s_bannerHideTimer != nullptr) {
        lv_timer_delete(s_bannerHideTimer);
        s_bannerHideTimer = nullptr;
    }
    lv_obj_clear_flag(s_bannerCapsule, LV_OBJ_FLAG_HIDDEN);

    /* 文案 250ms fade */
    lv_anim_delete(&s_bannerOpa, bannerOpaStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_bannerOpa);
    lv_anim_set_exec_cb(&anim, bannerOpaStep);
    lv_anim_set_values(&anim, 0, 255);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

void UiOverlay::clearBanner()
{
    if (!s_bannerShown) {
        return;
    }

    s_bannerShown = false;
    s_bannerCb = nullptr;
    s_bannerUser = nullptr;
    /* 300ms standard 收起，内容区上移回位 */
    UiFrame::setBannerVisible(false);
    /* 带高是 300ms 动画收回的，立刻 HIDDEN 会让胶囊在收起过程中凭空消失。
       等带高归零后再置 HIDDEN，保持对象树与实际可见性一致 */
    if (s_bannerHideTimer != nullptr) {
        lv_timer_delete(s_bannerHideTimer);
    }
    s_bannerHideTimer = lv_timer_create(onBannerHideTimer, ui::motion(tok::Motion::DurationStandard) + 20, nullptr);
    lv_timer_set_repeat_count(s_bannerHideTimer, 1);
}

bool UiOverlay::bannerVisible()
{
    return s_bannerShown;
}

void UiOverlay::onBannerAction(lv_event_t *e)
{
    (void)e;

    UiActionCb cb = s_bannerCb;
    void *user = s_bannerUser;
    /* 动作即确认：先收起，回调里可以重新拉起 */
    clearBanner();
    if (cb != nullptr) {
        cb(user);
    }
}

void UiOverlay::bannerOpaStep(void *var, int32_t value)
{
    (void)var;

    s_bannerOpa = value;
    if (s_bannerRow != nullptr) {
        lv_obj_set_style_opa(s_bannerRow, static_cast<lv_opa_t>(value), LV_PART_MAIN);
    }
}

void UiOverlay::onBannerHideTimer(lv_timer_t *timer)
{
    (void)timer;

    s_bannerHideTimer = nullptr;
    /* 收起动画走完后再隐藏；期间若又被拉起，banner() 已经取消本定时器 */
    if (!s_bannerShown && s_bannerCapsule != nullptr) {
        lv_obj_add_flag(s_bannerCapsule, LV_OBJ_FLAG_HIDDEN);
    }
}
