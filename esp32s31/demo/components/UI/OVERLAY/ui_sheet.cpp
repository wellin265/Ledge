#include "ui_overlay.hpp"

#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_frame.hpp"
#include "ui_gesture.hpp"
#include "ui_material.hpp"
#include "ui_press.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

/*
 * Sheet（S2 §7.4）：底部贴边的模态覆盖层，唯一覆盖内容的覆盖层。
 *
 * 高度 = 12（柄区）+ 44（标题行）+ 1（发丝线）+ 内容 + 16 + 48（按钮）+ 20（下内边距），
 * 无按钮时去掉 16 + 48；夹在 [200du, 0.6 屏高] 且顶边不低于「状态栏底 + 0.4 屏高」。
 * 没有关闭按钮，关闭只有下拉收起与点遮罩两条路，待授权 Sheet 两条都封死。
 */

namespace {
constexpr const char *TAG = "UI_SHEET";
constexpr uint32_t kSheetPollPeriodMs = 8;

bool pointInArea(const lv_point_t &p, const lv_area_t &area)
{
    return p.x >= area.x1 && p.x <= area.x2 && p.y >= area.y1 && p.y <= area.y2;
}

lv_obj_t *makePlain(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
    return obj;
}

/* 面板底边往屏幕外多伸一个圆角，把底部圆角挤出屏幕：LVGL 只有统一圆角 */
lv_obj_t *makeButton(lv_obj_t *parent, const char *label, bool primary, int32_t widthDu, bool enabled)
{
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_height(btn, UiBoard::px(ui::size(tok::Size::SheetButtonHeight)));
    if (widthDu > 0) {
        lv_obj_set_width(btn, UiBoard::px(widthDu));
    } else {
        lv_obj_set_flex_grow(btn, 1);
    }
    lv_obj_set_style_radius(btn, UiBoard::px(ui::size(tok::Size::RadiusControl)), LV_PART_MAIN);
    UiTheme::applyBg(btn, primary ? tok::Color::AccentBase : tok::Color::BgCard);

    lv_obj_t *text = lv_label_create(btn);
    lv_obj_set_style_pad_all(text, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(text, UiFont::get(tok::Type::Body, UiWeight::Medium), LV_PART_MAIN);
    UiTheme::applyTextColor(text, primary ? tok::Color::TextOnAccent : tok::Color::TextPrimary);
    lv_label_set_text(text, label != nullptr ? label : "");
    lv_obj_center(text);

    if (!enabled) {
        /* 不可用：整体降不透明度并摘掉点击与按压反馈 */
        lv_obj_set_style_opa(btn, LV_OPA_40, LV_PART_MAIN);
        lv_obj_clear_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        return btn;
    }

    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    UiPress::attach(btn, UiPressStyle::Scale);
    return btn;
}
}  // namespace

lv_obj_t *UiOverlay::s_sheetLayer = nullptr;
lv_obj_t *UiOverlay::s_sheetScrim = nullptr;
lv_obj_t *UiOverlay::s_sheetPanel = nullptr;
lv_obj_t *UiOverlay::s_sheetHandle = nullptr;
lv_obj_t *UiOverlay::s_sheetHeader = nullptr;
lv_obj_t *UiOverlay::s_sheetTitle = nullptr;
lv_obj_t *UiOverlay::s_sheetInfo = nullptr;
lv_obj_t *UiOverlay::s_sheetHairline = nullptr;
lv_obj_t *UiOverlay::s_sheetContent = nullptr;
lv_obj_t *UiOverlay::s_sheetButtons = nullptr;
lv_timer_t *UiOverlay::s_sheetTimer = nullptr;
bool UiOverlay::s_sheetOpen = false;
bool UiOverlay::s_sheetClosing = false;
bool UiOverlay::s_sheetAnimating = false;
bool UiOverlay::s_sheetDismissible = true;
UiActionCb UiOverlay::s_sheetOnPrimary = nullptr;
UiActionCb UiOverlay::s_sheetOnSecondary = nullptr;
void *UiOverlay::s_sheetActionUser = nullptr;
void (*UiOverlay::s_sheetBuildContent)(lv_obj_t *parent, void *user) = nullptr;
void *UiOverlay::s_sheetBuildUser = nullptr;
int32_t UiOverlay::s_sheetY = 0;
int32_t UiOverlay::s_sheetRestY = 0;
int32_t UiOverlay::s_sheetLayerH = 0;
int32_t UiOverlay::s_scrimOpa = 255;
int32_t UiOverlay::s_handleW = 0;

bool UiOverlay::s_dragActive = false;
bool UiOverlay::s_pressInside = false;
bool UiOverlay::s_pressInContent = false;
int32_t UiOverlay::s_pressY = 0;
int32_t UiOverlay::s_dragOriginY = 0;
int32_t UiOverlay::s_dragDy = 0;

int32_t UiOverlay::s_sheetSampleTime[UiOverlay::kSheetSampleCount] = {};
int32_t UiOverlay::s_sheetSampleY[UiOverlay::kSheetSampleCount] = {};
uint8_t UiOverlay::s_sheetSampleHead = 0;
uint8_t UiOverlay::s_sheetSampleUsed = 0;

bool UiOverlay::s_hasPendingSheet = false;
UiSheetConfig UiOverlay::s_pendingCfg{};
char UiOverlay::s_pendingTitle[64] = {};
char UiOverlay::s_pendingInfo[32] = {};
char UiOverlay::s_pendingPrimary[24] = {};
char UiOverlay::s_pendingSecondary[24] = {};

/* 按 UTF-8 码点边界拷贝：放不下整个码点就停，避免把字符切成两半导致渲染异常 */
void UiOverlay::copyUtf8(char *dst, std::size_t dstSize, const char *src)
{
    if (dst == nullptr || dstSize == 0) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }

    const std::size_t limit = dstSize - 1;
    std::size_t i = 0;
    while (src[i] != '\0' && i < limit) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        std::size_t len = 1;
        if ((c & 0x80U) == 0U) {
            len = 1;
        } else if ((c & 0xE0U) == 0xC0U) {
            len = 2;
        } else if ((c & 0xF0U) == 0xE0U) {
            len = 3;
        } else if ((c & 0xF8U) == 0xF0U) {
            len = 4;
        }
        if (i + len > limit) {
            break; /* 剩余空间放不下整个码点：宁可少一个字符，也不留半个 */
        }
        for (std::size_t k = 0; k < len; ++k) {
            dst[i + k] = src[i + k];
        }
        i += len;
    }
    dst[i] = '\0';
}

void UiOverlay::sheet(const UiSheetConfig &cfg)
{
    if (UiFrame::root() == nullptr) {
        return;
    }

    if (s_sheetOpen || s_sheetClosing) {
        if (s_sheetClosing && !s_hasPendingSheet) {
            /* 上一个 Sheet 正在收起：排队，等收起完成自动打开。
               字符串必须拷贝——调用方常传栈上缓冲，回调返回后就失效了。 */
            s_pendingCfg = cfg;
            copyUtf8(s_pendingTitle, sizeof(s_pendingTitle), cfg.title);
            copyUtf8(s_pendingInfo, sizeof(s_pendingInfo), cfg.info);
            copyUtf8(s_pendingPrimary, sizeof(s_pendingPrimary), cfg.primaryLabel);
            copyUtf8(s_pendingSecondary, sizeof(s_pendingSecondary), cfg.secondaryLabel);
            s_pendingCfg.title = cfg.title != nullptr ? s_pendingTitle : nullptr;
            s_pendingCfg.info = cfg.info != nullptr ? s_pendingInfo : nullptr;
            s_pendingCfg.primaryLabel = cfg.primaryLabel != nullptr ? s_pendingPrimary : nullptr;
            s_pendingCfg.secondaryLabel = cfg.secondaryLabel != nullptr ? s_pendingSecondary : nullptr;
            s_hasPendingSheet = true;
            ESP_LOGI(TAG, "Sheet 待开：当前 Sheet 收起完成后会打开");
            return;
        }
        ESP_LOGW(TAG, "同一时刻最多 1 个 Sheet，本次请求被忽略");
        return;
    }

    openSheetNow(cfg);
}

bool UiOverlay::sheetPending()
{
    return s_hasPendingSheet;
}

void UiOverlay::openSheetNow(const UiSheetConfig &cfg)
{
    s_sheetDismissible = cfg.dismissible;
    s_sheetOnPrimary = cfg.onPrimary;
    s_sheetOnSecondary = cfg.onSecondary;
    s_sheetActionUser = cfg.actionUser;
    s_sheetBuildContent = cfg.buildContent;
    s_sheetBuildUser = cfg.user;

    buildSheet(cfg);
    layoutSheetGeometry(cfg);

    /* 磨砂在最终位置取：模糊结果随面板一起滑入，不会出现「先透明后有底」 */
    lv_obj_add_flag(s_sheetScrim, LV_OBJ_FLAG_HIDDEN);
    UiMaterial::frost(s_sheetPanel, UiFrame::root(), tok::Color::BgFrosted);
    lv_obj_clear_flag(s_sheetScrim, LV_OBJ_FLAG_HIDDEN);

    s_sheetOpen = true;
    s_sheetClosing = false;
    s_sheetAnimating = true;
    UiGesture::setModal(true);

    /* 展开：300ms spring 从底部滑入，遮罩同步淡入 */
    s_scrimOpa = 0;
    lv_obj_set_style_opa(s_sheetScrim, 0, LV_PART_MAIN);
    lv_anim_t scrim;
    lv_anim_init(&scrim);
    lv_anim_set_var(&scrim, &s_scrimOpa);
    lv_anim_set_exec_cb(&scrim, scrimOpaStep);
    lv_anim_set_values(&scrim, 0, 255);
    lv_anim_set_duration(&scrim, ui::motion(tok::Motion::DurationSpring));
    lv_anim_set_path_cb(&scrim, lv_anim_path_ease_out);
    lv_anim_start(&scrim);

    s_sheetY = s_sheetLayerH;
    lv_obj_set_y(s_sheetPanel, s_sheetY);
    lv_anim_t slide;
    lv_anim_init(&slide);
    lv_anim_set_var(&slide, &s_sheetY);
    lv_anim_set_exec_cb(&slide, sheetYStep);
    lv_anim_set_values(&slide, s_sheetLayerH, s_sheetRestY);
    lv_anim_set_duration(&slide, ui::motion(tok::Motion::DurationSpring));
    lv_anim_set_path_cb(&slide, lv_anim_path_overshoot);
    lv_anim_set_ready_cb(&slide, sheetExpandReady);
    lv_anim_start(&slide);

    s_sheetTimer = lv_timer_create(sheetPoll, kSheetPollPeriodMs, nullptr);
}

void UiOverlay::buildSheet(const UiSheetConfig &cfg)
{
    const int32_t insetPx = UiBoard::px(ui::size(tok::Size::ContentInset));

    /* 覆盖层挂在骨架根节点最后，压在内容区之上；遮罩只覆盖状态栏以下 */
    s_sheetLayer = makePlain(UiFrame::root());

    s_sheetScrim = lv_obj_create(s_sheetLayer);
    lv_obj_remove_style_all(s_sheetScrim);
    lv_obj_clear_flag(s_sheetScrim, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_sheetScrim, LV_OBJ_FLAG_CLICKABLE);
    UiTheme::applyBg(s_sheetScrim, tok::Color::BgScrim);
    lv_obj_add_event_cb(s_sheetScrim, onScrimClicked, LV_EVENT_CLICKED, nullptr);

    s_sheetPanel = lv_obj_create(s_sheetLayer);
    lv_obj_remove_style_all(s_sheetPanel);
    lv_obj_clear_flag(s_sheetPanel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_sheetPanel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_sheetPanel, UiBoard::px(ui::size(tok::Size::RadiusCard)), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_sheetPanel, LV_OPA_COVER, LV_PART_MAIN);
    UiTheme::applyBg(s_sheetPanel, tok::Color::BgFrosted);
    UiTheme::applyShadow(s_sheetPanel, tok::Shadow::ShadowSheet, UiBoard::pxPerDu());

    s_sheetHandle = lv_obj_create(s_sheetPanel);
    lv_obj_remove_style_all(s_sheetHandle);
    lv_obj_clear_flag(s_sheetHandle, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(s_sheetHandle, UiBoard::px(ui::size(tok::Size::RadiusPill)), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_sheetHandle, LV_OPA_COVER, LV_PART_MAIN);
    UiTheme::applyBg(s_sheetHandle, tok::Color::LineStrong);

    /* 标题行：标题 + 右侧上下文信息，没有关闭按钮 */
    s_sheetHeader = makePlain(s_sheetPanel);
    lv_obj_add_flag(s_sheetHeader, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(s_sheetHeader, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_sheetHeader, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(s_sheetHeader, insetPx, LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_sheetHeader, insetPx, LV_PART_MAIN);
    lv_obj_set_style_pad_column(s_sheetHeader, UiBoard::px(ui::size(tok::Size::TouchGap)), LV_PART_MAIN);

    s_sheetTitle = lv_label_create(s_sheetHeader);
    lv_obj_set_style_pad_all(s_sheetTitle, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_sheetTitle, UiFont::get(tok::Type::Headline), LV_PART_MAIN);
    UiTheme::applyTextColor(s_sheetTitle, tok::Color::TextPrimary);
    lv_label_set_long_mode(s_sheetTitle, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(s_sheetTitle, 0);
    lv_obj_set_flex_grow(s_sheetTitle, 1);
    lv_label_set_text(s_sheetTitle, cfg.title != nullptr ? cfg.title : "");

    s_sheetInfo = lv_label_create(s_sheetHeader);
    lv_obj_set_style_pad_all(s_sheetInfo, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_sheetInfo, UiFont::get(tok::Type::Caption, UiWeight::Medium), LV_PART_MAIN);
    lv_label_set_text(s_sheetInfo, cfg.info != nullptr ? cfg.info : "");
    if (cfg.info == nullptr || cfg.info[0] == '\0') {
        lv_obj_add_flag(s_sheetInfo, LV_OBJ_FLAG_HIDDEN);
    }

    if (cfg.infoPill && cfg.info != nullptr && cfg.info[0] != '\0') {
        /* 状态胶囊：与页面胶囊同色同尺寸，标题行右侧 */
        lv_obj_t *pill = lv_obj_create(s_sheetHeader);
        lv_obj_remove_style_all(pill);
        lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        UiTheme::applyBg(pill, cfg.infoPillBg);
        lv_obj_set_height(pill, UiBoard::px(ui::workbench(tok::Workbench::SheetsPillHeight)));
        lv_obj_set_style_pad_left(pill, UiBoard::px(ui::workbench(tok::Workbench::SheetsPillPadX)), LV_PART_MAIN);
        lv_obj_set_style_pad_right(pill, UiBoard::px(ui::workbench(tok::Workbench::SheetsPillPadX)), LV_PART_MAIN);
        lv_obj_set_style_pad_column(pill, UiBoard::px(ui::workbench(tok::Workbench::SheetsPillDotGap)),
                                    LV_PART_MAIN);
        lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        lv_obj_t *dot = lv_obj_create(pill);
        lv_obj_remove_style_all(dot);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        UiTheme::applyBg(dot, cfg.infoPillDot);
        const int32_t dotPx = UiBoard::px(ui::workbench(tok::Workbench::SheetsPillDot));
        lv_obj_set_size(dot, dotPx, dotPx);

        lv_obj_set_parent(s_sheetInfo, pill);
        UiTheme::applyTextColor(s_sheetInfo, cfg.infoPillText);
    } else {
        lv_obj_set_style_text_font(s_sheetInfo, UiFont::get(tok::Type::Caption), LV_PART_MAIN);
        UiTheme::applyTextColor(s_sheetInfo, tok::Color::TextSecondary);
    }

    s_sheetHairline = lv_obj_create(s_sheetPanel);
    lv_obj_remove_style_all(s_sheetHairline);
    lv_obj_clear_flag(s_sheetHairline, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(s_sheetHairline, LV_OPA_COVER, LV_PART_MAIN);
    UiTheme::applyBg(s_sheetHairline, tok::Color::LineHairline);

    /* 内容区：可滚动，内边距由 builder 自己负责 */
    s_sheetContent = lv_obj_create(s_sheetPanel);
    lv_obj_remove_style_all(s_sheetContent);
    lv_obj_add_flag(s_sheetContent, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(s_sheetContent, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_sheetContent, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_opa(s_sheetContent, LV_OPA_TRANSP, LV_PART_MAIN);

    const bool hasButtons = (cfg.primaryLabel != nullptr && cfg.primaryLabel[0] != '\0') ||
                            (cfg.secondaryLabel != nullptr && cfg.secondaryLabel[0] != '\0');
    if (hasButtons) {
        s_sheetButtons = makePlain(s_sheetPanel);
        lv_obj_set_flex_flow(s_sheetButtons, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(s_sheetButtons, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_left(s_sheetButtons, insetPx, LV_PART_MAIN);
        lv_obj_set_style_pad_right(s_sheetButtons, insetPx, LV_PART_MAIN);
        lv_obj_set_style_pad_column(s_sheetButtons, UiBoard::px(ui::size(tok::Size::TouchGap)), LV_PART_MAIN);

        if (cfg.secondaryLabel != nullptr && cfg.secondaryLabel[0] != '\0') {
            lv_obj_t *btn = makeButton(s_sheetButtons, cfg.secondaryLabel, false, cfg.secondaryWidthDu,
                                       cfg.secondaryEnabled);
            if (cfg.secondaryEnabled) {
                lv_obj_add_event_cb(btn, onSheetSecondary, LV_EVENT_CLICKED, nullptr);
            }
        }
        if (cfg.primaryLabel != nullptr && cfg.primaryLabel[0] != '\0') {
            lv_obj_t *btn = makeButton(s_sheetButtons, cfg.primaryLabel, true, 0, cfg.primaryEnabled);
            if (cfg.primaryEnabled) {
                lv_obj_add_event_cb(btn, onSheetPrimary, LV_EVENT_CLICKED, nullptr);
            }
        }
    }
}

void UiOverlay::layoutSheetGeometry(const UiSheetConfig &cfg)
{
    int32_t vx = 0;
    int32_t vy = 0;
    int32_t vw = 0;
    int32_t vh = 0;
    UiBoard::viewport(&vx, &vy, &vw, &vh);

    const bool portrait = UiBoard::isPortrait();
    const int32_t statusbarDu = ui::size(portrait ? tok::Size::StatusBarPortrait : tok::Size::StatusBarLandscape);
    const int32_t statusbarPx = UiBoard::px(statusbarDu);
    const int32_t screenDu = UiBoard::logicalH();

    /* 顶边不低于「状态栏底 + 0.4 屏高」，与「最大 0.6 屏高」取更严的一个 */
    const int32_t maxDu = screenDu * ui::threshold(tok::Threshold::SheetMaxHeightPermille) / 1000;
    const int32_t topRuleDu = screenDu - statusbarDu - screenDu * 400 / 1000;
    const int32_t limitDu = maxDu < topRuleDu ? maxDu : topRuleDu;
    const int32_t minDu = ui::size(tok::Size::SheetMinHeight);

    const int32_t handleZonePx =
        UiBoard::px(ui::size(tok::Size::SheetHandleTop) + ui::size(tok::Size::SheetHandleHeight));
    const int32_t headerPx = UiBoard::px(ui::size(tok::Size::SheetHeaderHeight));
    const int32_t hairlinePx = UiBoard::px(tok::kHairlineWeightX10) / 10 > 1 ? UiBoard::px(tok::kHairlineWeightX10) / 10 : 1;
    const int32_t padBottomPx = UiBoard::px(ui::size(tok::Size::SheetPadBottom));
    const bool hasButtons = s_sheetButtons != nullptr;
    const int32_t buttonBlockPx =
        hasButtons ? UiBoard::px(ui::size(tok::Size::LayoutSectionGap)) + UiBoard::px(ui::size(tok::Size::SheetButtonHeight))
                   : 0;

    int32_t contentPx = UiBoard::px(cfg.contentHeightDu);
    int32_t totalPx = handleZonePx + headerPx + hairlinePx + contentPx + buttonBlockPx + padBottomPx;
    const int32_t minPx = UiBoard::px(minDu);
    const int32_t limitPx = UiBoard::px(limitDu);
    if (totalPx < minPx) {
        contentPx += minPx - totalPx; /* 高度不足时由内容区吸收，内容区本来就可滚动 */
        totalPx = minPx;
    } else if (totalPx > limitPx) {
        contentPx -= totalPx - limitPx;
        totalPx = limitPx;
        if (contentPx < 0) {
            ESP_LOGE(TAG, "Sheet 固定部分已超过上限 %d du，内容区被压到 0", limitDu);
            contentPx = 0;
        }
    }

    const int32_t radiusPx = UiBoard::px(ui::size(tok::Size::RadiusCard));
    s_sheetLayerH = vh - statusbarPx;

    lv_obj_set_pos(s_sheetLayer, 0, statusbarPx);
    lv_obj_set_size(s_sheetLayer, vw, s_sheetLayerH);
    lv_obj_set_size(s_sheetScrim, vw, s_sheetLayerH);
    lv_obj_set_pos(s_sheetScrim, 0, 0);

    lv_obj_set_size(s_sheetPanel, vw, totalPx + radiusPx);
    s_sheetRestY = s_sheetLayerH - totalPx;
    lv_obj_set_pos(s_sheetPanel, 0, s_sheetRestY);

    const int32_t handleWPx = UiBoard::px(ui::size(tok::Size::SheetHandleWidth));
    s_handleW = handleWPx;
    lv_obj_set_size(s_sheetHandle, handleWPx, UiBoard::px(ui::size(tok::Size::SheetHandleHeight)));
    lv_obj_set_pos(s_sheetHandle, (vw - handleWPx) / 2, UiBoard::px(ui::size(tok::Size::SheetHandleTop)));

    lv_obj_set_pos(s_sheetHeader, 0, handleZonePx);
    lv_obj_set_size(s_sheetHeader, vw, headerPx);

    lv_obj_set_pos(s_sheetHairline, 0, handleZonePx + headerPx);
    lv_obj_set_size(s_sheetHairline, vw, hairlinePx);

    lv_obj_set_pos(s_sheetContent, 0, handleZonePx + headerPx + hairlinePx);
    lv_obj_set_size(s_sheetContent, vw, contentPx);

    if (s_sheetButtons != nullptr) {
        const int32_t buttonH = UiBoard::px(ui::size(tok::Size::SheetButtonHeight));
        lv_obj_set_size(s_sheetButtons, vw, buttonH);
        lv_obj_set_pos(s_sheetButtons, 0, totalPx - padBottomPx - buttonH);
    }

    lv_obj_update_layout(s_sheetLayer);

    /* 内容必须等几何定下来再构建：行按内容区宽度做绝对定位 */
    if (s_sheetBuildContent != nullptr) {
        s_sheetBuildContent(s_sheetContent, s_sheetBuildUser);
    }
}

void UiOverlay::closeSheet()
{
    if (!s_sheetOpen || s_sheetClosing) {
        return;
    }

    s_sheetClosing = true;
    s_sheetAnimating = true;
    s_dragActive = false;
    if (s_sheetContent != nullptr) {
        lv_obj_set_scroll_dir(s_sheetContent, LV_DIR_VER);
    }
    setHandleActive(false);

    lv_anim_delete(&s_sheetY, sheetYStep);
    lv_anim_t slide;
    lv_anim_init(&slide);
    lv_anim_set_var(&slide, &s_sheetY);
    lv_anim_set_exec_cb(&slide, sheetYStep);
    lv_anim_set_values(&slide, s_sheetY, s_sheetLayerH);
    lv_anim_set_duration(&slide, ui::motion(tok::Motion::DurationStandard));
    lv_anim_set_path_cb(&slide, lv_anim_path_ease_out);
    lv_anim_set_ready_cb(&slide, sheetCollapseReady);
    lv_anim_start(&slide);

    lv_anim_delete(&s_scrimOpa, scrimOpaStep);
    lv_anim_t scrim;
    lv_anim_init(&scrim);
    lv_anim_set_var(&scrim, &s_scrimOpa);
    lv_anim_set_exec_cb(&scrim, scrimOpaStep);
    lv_anim_set_values(&scrim, s_scrimOpa, 0);
    lv_anim_set_duration(&scrim, ui::motion(tok::Motion::DurationStandard));
    lv_anim_set_path_cb(&scrim, lv_anim_path_linear);
    lv_anim_start(&scrim);
}

bool UiOverlay::sheetOpen()
{
    return s_sheetOpen;
}

void UiOverlay::refreshSheetMaterial()
{
    if (!s_sheetOpen || s_sheetPanel == nullptr) {
        return;
    }

    /* 模糊是快照出来的：内容变化后必须重取，否则磨砂层还停在旧画面上 */
    lv_obj_add_flag(s_sheetScrim, LV_OBJ_FLAG_HIDDEN);
    UiMaterial::frost(s_sheetPanel, UiFrame::root(), tok::Color::BgFrosted);
    lv_obj_clear_flag(s_sheetScrim, LV_OBJ_FLAG_HIDDEN);
}

void UiOverlay::destroySheet()
{
    lv_anim_delete(&s_sheetY, sheetYStep);
    lv_anim_delete(&s_scrimOpa, scrimOpaStep);
    lv_anim_delete(&s_handleW, handleWStep);

    if (s_sheetTimer != nullptr) {
        lv_timer_delete(s_sheetTimer);
        s_sheetTimer = nullptr;
    }

    if (s_sheetPanel != nullptr) {
        UiMaterial::release(s_sheetPanel);
    }
    if (s_sheetLayer != nullptr) {
        lv_obj_delete(s_sheetLayer);
    }

    s_sheetLayer = nullptr;
    s_sheetScrim = nullptr;
    s_sheetPanel = nullptr;
    s_sheetHandle = nullptr;
    s_sheetHeader = nullptr;
    s_sheetTitle = nullptr;
    s_sheetInfo = nullptr;
    s_sheetHairline = nullptr;
    s_sheetContent = nullptr;
    s_sheetButtons = nullptr;
    s_sheetOpen = false;
    s_sheetClosing = false;
    s_sheetAnimating = false;
    s_sheetDismissible = true;
    s_sheetOnPrimary = nullptr;
    s_sheetOnSecondary = nullptr;
    s_sheetActionUser = nullptr;
    s_sheetBuildContent = nullptr;
    s_sheetBuildUser = nullptr;
    s_sheetY = 0;
    s_sheetRestY = 0;
    s_sheetLayerH = 0;
    s_scrimOpa = 255;
    s_dragActive = false;
    s_pressInside = false;
    s_pressInContent = false;
    s_pressY = 0;
    s_dragOriginY = 0;
    s_dragDy = 0;
    s_sheetSampleHead = 0;
    s_sheetSampleUsed = 0;

    UiGesture::setModal(false);
}

void UiOverlay::onScrimClicked(lv_event_t *e)
{
    (void)e;
    if (!s_sheetDismissible) {
        return; /* 待授权 Sheet：点遮罩不关 */
    }
    closeSheet();
}

void UiOverlay::onSheetPrimary(lv_event_t *e)
{
    (void)e;

    UiActionCb cb = s_sheetOnPrimary;
    void *user = s_sheetActionUser;
    closeSheet(); /* 先收起，回调里才能接下一个 Sheet */
    if (cb != nullptr) {
        cb(user);
    }
}

void UiOverlay::onSheetSecondary(lv_event_t *e)
{
    (void)e;

    UiActionCb cb = s_sheetOnSecondary;
    void *user = s_sheetActionUser;
    closeSheet();
    if (cb != nullptr) {
        cb(user);
    }
}

void UiOverlay::sheetYStep(void *var, int32_t value)
{
    (void)var;

    s_sheetY = value;
    if (s_sheetPanel != nullptr) {
        lv_obj_set_y(s_sheetPanel, value);
    }
}

void UiOverlay::scrimOpaStep(void *var, int32_t value)
{
    (void)var;

    s_scrimOpa = value;
    if (s_sheetScrim != nullptr) {
        lv_obj_set_style_opa(s_sheetScrim, static_cast<lv_opa_t>(value), LV_PART_MAIN);
    }
}

void UiOverlay::sheetExpandReady(lv_anim_t *anim)
{
    (void)anim;
    s_sheetAnimating = false;
}

void UiOverlay::sheetCollapseReady(lv_anim_t *anim)
{
    (void)anim;
    destroySheet();

    /* 排队中的 Sheet 在这里接上：这就是「回调里可以接下一个 Sheet」的落点 */
    if (s_hasPendingSheet) {
        s_hasPendingSheet = false;
        openSheetNow(s_pendingCfg);
    }
}

void UiOverlay::setHandleActive(bool active)
{
    if (s_sheetHandle == nullptr || s_sheetPanel == nullptr) {
        return;
    }

    /* 拖拽中柄变宽到 44du 并保持居中，100ms linear（S5 §4 / §6） */
    const int32_t targetPx =
        UiBoard::px(ui::size(active ? tok::Size::SheetHandleWidthActive : tok::Size::SheetHandleWidth));
    if (s_handleW == targetPx) {
        return;
    }
    lv_anim_delete(&s_handleW, handleWStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_handleW);
    lv_anim_set_exec_cb(&anim, handleWStep);
    lv_anim_set_values(&anim, s_handleW, targetPx);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationPress));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

void UiOverlay::handleWStep(void *var, int32_t value)
{
    (void)var;

    s_handleW = value;
    if (s_sheetHandle == nullptr || s_sheetPanel == nullptr) {
        return;
    }
    lv_obj_set_width(s_sheetHandle, value);
    lv_obj_set_x(s_sheetHandle, (lv_obj_get_width(s_sheetPanel) - value) / 2);
}

void UiOverlay::pushSheetSample(int32_t timeMs, int32_t y)
{
    s_sheetSampleTime[s_sheetSampleHead] = timeMs;
    s_sheetSampleY[s_sheetSampleHead] = y;
    s_sheetSampleHead = static_cast<uint8_t>((s_sheetSampleHead + 1) % kSheetSampleCount);
    if (s_sheetSampleUsed < kSheetSampleCount) {
        s_sheetSampleUsed++;
    }
}

int32_t UiOverlay::sheetVelocityDuPerSec()
{
    if (s_sheetSampleUsed < 2) {
        return 0;
    }

    const int32_t now = static_cast<int32_t>(lv_tick_get());
    const int32_t window = ui::threshold(tok::Threshold::GestureCommitVelocityWindowMs);
    const uint8_t newest = static_cast<uint8_t>((s_sheetSampleHead + kSheetSampleCount - 1) % kSheetSampleCount);
    if (now - s_sheetSampleTime[newest] > window) {
        return 0; /* 松手前手指已经停住 */
    }

    uint8_t oldest = newest;
    for (uint8_t i = 1; i < s_sheetSampleUsed; ++i) {
        const uint8_t idx = static_cast<uint8_t>((newest + kSheetSampleCount - i) % kSheetSampleCount);
        if (now - s_sheetSampleTime[idx] > window) {
            break;
        }
        oldest = idx;
    }

    const int32_t dt = s_sheetSampleTime[newest] - s_sheetSampleTime[oldest];
    if (dt <= 0) {
        return 0;
    }
    const int32_t velocityPx = (s_sheetSampleY[newest] - s_sheetSampleY[oldest]) * 1000 / dt;
    return velocityPx * 1000 / UiBoard::duX1000();
}

void UiOverlay::sheetPoll(lv_timer_t *timer)
{
    (void)timer;

    lv_indev_t *indev = UiGesture::pointer();
    if (!s_sheetOpen || s_sheetClosing || indev == nullptr) {
        return;
    }

    lv_point_t point{};
    lv_indev_get_point(indev, &point);
    const bool pressed = lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED;

    if (!pressed) {
        if (!s_pressInside) {
            return;
        }

        if (s_dragActive) {
            const int32_t velocity = sheetVelocityDuPerSec();
            const int32_t dismissPx = UiBoard::px(ui::threshold(tok::Threshold::SheetDismissDistance));
            const bool dismiss = s_dragDy >= dismissPx ||
                                 velocity >= ui::threshold(tok::Threshold::SheetDismissVelocity);
            s_dragActive = false;
            s_pressInside = false;
            if (s_sheetContent != nullptr) {
                lv_obj_set_scroll_dir(s_sheetContent, LV_DIR_VER);
            }
            setHandleActive(false);

            if (dismiss && s_sheetDismissible) {
                closeSheet();
                return;
            }

            /* 未达阈值：300ms spring 回弹 */
            lv_anim_delete(&s_sheetY, sheetYStep);
            lv_anim_t back;
            lv_anim_init(&back);
            lv_anim_set_var(&back, &s_sheetY);
            lv_anim_set_exec_cb(&back, sheetYStep);
            lv_anim_set_values(&back, s_sheetY, s_sheetRestY);
            lv_anim_set_duration(&back, ui::motion(tok::Motion::DurationSpring));
            lv_anim_set_path_cb(&back, lv_anim_path_overshoot);
            lv_anim_set_ready_cb(&back, sheetExpandReady);
            lv_anim_start(&back);
            s_sheetAnimating = true;
            return;
        }

        s_pressInside = false;
        return;
    }

    if (!s_pressInside) {
        if (s_sheetAnimating || !s_sheetDismissible || s_sheetPanel == nullptr) {
            return;
        }
        lv_area_t panelArea{};
        lv_obj_get_coords(s_sheetPanel, &panelArea);
        if (!pointInArea(point, panelArea)) {
            return; /* 起点在遮罩或状态栏上：不参与下拉 */
        }

        lv_area_t contentArea{};
        lv_obj_get_coords(s_sheetContent, &contentArea);
        s_pressInContent = pointInArea(point, contentArea);
        s_pressInside = true;
        s_pressY = point.y;
        s_dragDy = 0;
        s_sheetSampleHead = 0;
        s_sheetSampleUsed = 0;
        pushSheetSample(static_cast<int32_t>(lv_tick_get()), point.y);
        return;
    }

    pushSheetSample(static_cast<int32_t>(lv_tick_get()), point.y);

    if (!s_dragActive) {
        const int32_t slopPx = UiBoard::px(ui::threshold(tok::Threshold::GestureLongPressSlop));
        if (point.y - s_pressY <= slopPx) {
            return;
        }
        /* 内容区优先滚动：只有内容已在顶部且继续下拉才接管 */
        if (s_pressInContent && s_sheetContent != nullptr && lv_obj_get_scroll_y(s_sheetContent) > 0) {
            return;
        }

        s_dragActive = true;
        s_dragOriginY = point.y; /* 从接管点起算，避免把滚动距离算成位移 */
        lv_anim_delete(&s_sheetY, sheetYStep);
        if (s_sheetContent != nullptr) {
            lv_obj_set_scroll_dir(s_sheetContent, LV_DIR_NONE);
        }
        setHandleActive(true);
    }

    s_dragDy = point.y - s_dragOriginY;
    if (s_dragDy < 0) {
        s_dragDy = 0; /* 面板不能越过停靠位往上走 */
    }
    s_sheetY = s_sheetRestY + s_dragDy;
    lv_obj_set_y(s_sheetPanel, s_sheetY);
}
