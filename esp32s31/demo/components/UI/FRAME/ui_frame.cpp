#include "ui_frame.hpp"

#include <cmath>

#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

namespace {
constexpr const char *TAG = "UI_FRAME";

/* 建一个无样式容器：框架只管几何与底色，内容由各自模块填充 */
lv_obj_t *makeBand(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
    return obj;
}
}  // namespace

lv_obj_t *UiFrame::s_root = nullptr;
lv_obj_t *UiFrame::s_chrome = nullptr;
lv_obj_t *UiFrame::s_statusbar = nullptr;
lv_obj_t *UiFrame::s_indicator = nullptr;
lv_obj_t *UiFrame::s_banner = nullptr;
lv_obj_t *UiFrame::s_toast = nullptr;
lv_obj_t *UiFrame::s_content = nullptr;

uint8_t UiFrame::s_pageCount = 2;
bool UiFrame::s_bannerVisible = false;
uint8_t UiFrame::s_toastLines = 0;

int32_t UiFrame::s_bannerH = 0;
int32_t UiFrame::s_toastH = 0;

UiOpHeightFn UiFrame::s_opHeightFn = nullptr;
void *UiFrame::s_opHeightUser = nullptr;

UiFrameChangedCb UiFrame::s_cb = nullptr;
void *UiFrame::s_cbUser = nullptr;
UiPageFrame UiFrame::s_frame{};

namespace {
/* 分区边界（视口内 y，物理像素），由 applyLayout 维护，zoneAt 只读 */
int32_t s_vx = 0;
int32_t s_vy = 0;
int32_t s_vw = 0;
int32_t s_vh = 0;
int32_t s_statusbarEnd = 0;
int32_t s_indicatorEnd = 0;
int32_t s_bannerEnd = 0;
int32_t s_toastEnd = 0;
int32_t s_contentEnd = 0;

int32_t bandTargetDu(bool visible, int32_t du)
{
    return visible ? du : 0;
}

int32_t bannerBandDu(bool visible)
{
    return bandTargetDu(visible, ui::size(tok::Size::StatusBannerHeight));
}

int32_t toastBandDu(uint8_t lines)
{
    if (lines == 0) {
        return 0;
    }
    return ui::size(lines == 1 ? tok::Size::ToastBandOneLine : tok::Size::ToastBandTwoLine);
}
}  // namespace

esp_err_t UiFrame::init(lv_obj_t *parent)
{
    if (parent == nullptr) {
        ESP_LOGE(TAG, "父对象为空");
        return ESP_ERR_INVALID_ARG;
    }

    /* 步骤 1：骨架根节点，占满视口，底色取 bg.base；圆角跟随板型，直角面板为 0 */
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_clear_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    UiTheme::applyBg(s_root, tok::Color::BgBase);

    const int32_t radiusPx = UiBoard::px(UiBoard::profile().radiusDu);
    if (radiusPx > 0) {
        lv_obj_set_style_radius(s_root, radiusPx, LV_PART_MAIN);
        lv_obj_set_style_clip_corner(s_root, true, LV_PART_MAIN);
    }

    /* 步骤 2：chrome 带（状态栏 / 指示器 / Banner / Toast）与内容区 */
    s_chrome = makeBand(s_root);
    s_statusbar = makeBand(s_chrome);
    s_indicator = makeBand(s_chrome);
    s_banner = makeBand(s_chrome);
    s_toast = makeBand(s_chrome);
    s_content = makeBand(s_root);

    /* 条件区初始为 0，出现时再动画推开 */
    s_bannerH = 0;
    s_toastH = 0;

    layout();
    checkCornerSafety();
    return ESP_OK;
}

void UiFrame::setPageCount(uint8_t count)
{
    if (s_pageCount == count) {
        return;
    }
    s_pageCount = count;
    layout();
}

void UiFrame::setBannerVisible(bool visible)
{
    if (s_bannerVisible == visible) {
        return;
    }
    s_bannerVisible = visible;
    animateBands(UiBoard::px(bannerBandDu(s_bannerVisible)), UiBoard::px(toastBandDu(s_toastLines)));
}

void UiFrame::setToastLines(uint8_t lines)
{
    const uint8_t clamped = lines > 2 ? 2 : lines;
    if (s_toastLines == clamped) {
        return;
    }
    s_toastLines = clamped;
    animateBands(UiBoard::px(bannerBandDu(s_bannerVisible)), UiBoard::px(toastBandDu(s_toastLines)));
}

void UiFrame::setOpHeightProvider(UiOpHeightFn fn, void *user)
{
    s_opHeightFn = fn;
    s_opHeightUser = user;
    applyLayout(true);
}

void UiFrame::requestLayout()
{
    /* 只重算，不打断正在进行的条件区动画。
       显式请求一律通知页面：即使骨架几何没变，页面内容（指令数 / 日志条数 / 状态句行数）
       也可能已经变了，页面需要一次完整重排。 */
    applyLayout(true);
}

void UiFrame::pageFrame(UiPageFrame *out)
{
    if (out != nullptr) {
        *out = s_frame;
    }
}

void UiFrame::onFrameChanged(UiFrameChangedCb cb, void *user)
{
    s_cb = cb;
    s_cbUser = user;
}

UiZone UiFrame::zoneAt(int32_t x, int32_t y)
{
    if (s_root == nullptr) {
        return UiZone::Statusbar;
    }

    const int32_t lx = x - s_vx;
    const int32_t ly = y - s_vy;
    /* 视口外（模拟板型时四周的留白）一律吞掉 */
    if (lx < 0 || lx >= s_vw || ly < 0 || ly >= s_vh) {
        return UiZone::Statusbar;
    }
    if (ly < s_statusbarEnd) {
        return UiZone::Statusbar;
    }
    if (ly < s_indicatorEnd) {
        return UiZone::Indicator;
    }
    if (ly < s_bannerEnd) {
        return UiZone::Banner;
    }
    if (ly < s_toastEnd) {
        return UiZone::Toast;
    }
    if (ly < s_contentEnd) {
        return UiZone::Content;
    }
    return UiZone::SafeBottom;
}

lv_obj_t *UiFrame::chromeRoot()
{
    return s_chrome;
}

lv_obj_t *UiFrame::statusbarRoot()
{
    return s_statusbar;
}

lv_obj_t *UiFrame::indicatorRoot()
{
    return s_indicator;
}

lv_obj_t *UiFrame::root()
{
    return s_root;
}

void UiFrame::destroy()
{
    lv_anim_delete(&s_bannerH, bannerStep);
    lv_anim_delete(&s_toastH, toastStep);

    if (s_root != nullptr) {
        lv_obj_delete(s_root);
    }
    s_root = nullptr;
    s_chrome = nullptr;
    s_statusbar = nullptr;
    s_indicator = nullptr;
    s_banner = nullptr;
    s_toast = nullptr;
    s_content = nullptr;
    s_bannerH = 0;
    s_toastH = 0;
    /* 条件区状态随骨架一起作废，否则重建后会留出一条没有内容的空带 */
    s_bannerVisible = false;
    s_toastLines = 0;
}

lv_obj_t *UiFrame::contentRoot()
{
    return s_content;
}

lv_obj_t *UiFrame::bannerRoot()
{
    return s_banner;
}

lv_obj_t *UiFrame::toastRoot()
{
    return s_toast;
}

void UiFrame::layout()
{
    if (s_root == nullptr) {
        return;
    }

    /* 条件区直接落到目标高度（初始化、视口重建、页面请求重排时走这里） */
    lv_anim_delete(&s_bannerH, bannerStep);
    lv_anim_delete(&s_toastH, toastStep);
    s_bannerH = UiBoard::px(bannerBandDu(s_bannerVisible));
    s_toastH = UiBoard::px(toastBandDu(s_toastLines));
    applyLayout(true);
}

void UiFrame::animateBands(int32_t bannerTarget, int32_t toastTarget)
{
    if (s_root == nullptr) {
        return;
    }

    const int32_t duration = ui::motion(tok::Motion::DurationStandard);

    if (s_bannerH != bannerTarget) {
        lv_anim_delete(&s_bannerH, bannerStep);
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, &s_bannerH);
        lv_anim_set_exec_cb(&anim, bannerStep);
        lv_anim_set_values(&anim, s_bannerH, bannerTarget);
        lv_anim_set_duration(&anim, duration);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
        lv_anim_start(&anim);
    }

    if (s_toastH != toastTarget) {
        lv_anim_delete(&s_toastH, toastStep);
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, &s_toastH);
        lv_anim_set_exec_cb(&anim, toastStep);
        lv_anim_set_values(&anim, s_toastH, toastTarget);
        lv_anim_set_duration(&anim, duration);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
        lv_anim_start(&anim);
    }
}

void UiFrame::bannerStep(void *var, int32_t value)
{
    (void)var;
    s_bannerH = value;
    /* 动画帧：几何真的变了才通知页面，避免每帧让三个页面全量重排 */
    applyLayout(false);
}

void UiFrame::toastStep(void *var, int32_t value)
{
    (void)var;
    s_toastH = value;
    applyLayout(false);
}

void UiFrame::reapplyTheme()
{
    if (s_root == nullptr) {
        return;
    }
    UiTheme::applyBg(s_root, tok::Color::BgBase);
}

void UiFrame::applyLayout(bool forceNotify)
{
    if (s_root == nullptr) {
        return;
    }

    int32_t vx = 0;
    int32_t vy = 0;
    int32_t vw = 0;
    int32_t vh = 0;
    UiBoard::viewport(&vx, &vy, &vw, &vh);

    const bool portrait = UiBoard::isPortrait();
    const int32_t statusbarH =
        UiBoard::px(ui::size(portrait ? tok::Size::StatusBarPortrait : tok::Size::StatusBarLandscape));
    /* 页数 <= 3 用点状指示器（20du），4 页切分段形态（32du） */
    const int32_t indicatorH =
        UiBoard::px(ui::size(s_pageCount <= 3 ? tok::Size::PageIndicatorBandDots : tok::Size::PageIndicatorBandSegmented));
    const int32_t safeBottom =
        UiBoard::px(ui::size(portrait ? tok::Size::SafeBottomPortrait : tok::Size::SafeBottomLandscape));
    const int32_t inset = UiBoard::px(ui::size(tok::Size::ContentInset));

    lv_obj_set_pos(s_root, vx, vy);
    lv_obj_set_size(s_root, vw, vh);

    const int32_t chromeH = statusbarH + indicatorH + s_bannerH + s_toastH;
    lv_obj_set_pos(s_chrome, 0, 0);
    lv_obj_set_size(s_chrome, vw, chromeH);

    int32_t y = 0;
    lv_obj_set_pos(s_statusbar, 0, y);
    lv_obj_set_size(s_statusbar, vw, statusbarH);
    y += statusbarH;

    lv_obj_set_pos(s_indicator, 0, y);
    lv_obj_set_size(s_indicator, vw, indicatorH);
    y += indicatorH;

    lv_obj_set_pos(s_banner, 0, y);
    lv_obj_set_size(s_banner, vw, s_bannerH);
    y += s_bannerH;

    lv_obj_set_pos(s_toast, 0, y);
    lv_obj_set_size(s_toast, vw, s_toastH);
    y += s_toastH;

    const int32_t contentH = vh - chromeH - safeBottom;
    lv_obj_set_pos(s_content, 0, chromeH);
    lv_obj_set_size(s_content, vw, contentH);

    /* 信息区高度（du）= 内容区高 − 操作区高 − 区间距；填充档位只认信息区高度（S2 §4.4 / §4.5） */
    const int32_t contentDu = UiBoard::du(contentH);
    const int32_t opDu = s_opHeightFn != nullptr ? s_opHeightFn(s_opHeightUser) : 0;
    int32_t infoDu = contentDu - opDu - ui::size(tok::Size::LayoutSectionGap);
    if (infoDu < 0) {
        /* 操作区比内容区还高（视口模拟小屏 / 未来 opHeight 变大）：夹到 0，
           否则页面会拿到负高度，布局算出的尺寸非法 */
        ESP_LOGW(TAG, "信息区高度为负（内容 %d du − 底部 %d du − 间距），已夹到 0", contentDu, opDu);
        infoDu = 0;
    }

    UiPageFrame next = s_frame;
    next.x = 0;
    next.y = static_cast<int16_t>(chromeH);
    next.w = static_cast<int16_t>(vw);
    next.h = static_cast<int16_t>(contentH);
    next.insetLeft = static_cast<int16_t>(inset);
    next.insetRight = static_cast<int16_t>(inset);
    next.opHeightDu = static_cast<int16_t>(opDu);
    next.infoHeightDu = static_cast<int16_t>(infoDu);
    next.radiusDu = static_cast<int16_t>(UiBoard::profile().radiusDu);
    next.duX100 = UiBoard::duX100();
    next.orientation = UiBoard::profile().orientation;
    next.fillLevel = ui::fillLevel(infoDu);

    s_vx = vx;
    s_vy = vy;
    s_vw = vw;
    s_vh = vh;
    s_statusbarEnd = statusbarH;
    s_indicatorEnd = statusbarH + indicatorH;
    s_bannerEnd = s_indicatorEnd + s_bannerH;
    s_toastEnd = s_bannerEnd + s_toastH;
    s_contentEnd = chromeH + contentH;

    /* 几何没变就不通知页面：requestLayout() 常常在状态没变时被调用，
       每次都让三个页面全量 refresh + layout 纯属浪费 */
    const bool unchanged = next.x == s_frame.x && next.y == s_frame.y && next.w == s_frame.w &&
                           next.h == s_frame.h && next.insetLeft == s_frame.insetLeft &&
                           next.insetRight == s_frame.insetRight && next.opHeightDu == s_frame.opHeightDu &&
                           next.infoHeightDu == s_frame.infoHeightDu && next.radiusDu == s_frame.radiusDu &&
                           next.duX100 == s_frame.duX100 && next.orientation == s_frame.orientation &&
                           next.fillLevel == s_frame.fillLevel;
    s_frame = next;

    if ((forceNotify || !unchanged) && s_cb != nullptr) {
        s_cb(s_frame, s_cbUser);
    }
}

void UiFrame::checkCornerSafety()
{
    const int32_t radius = UiBoard::profile().radiusDu;
    if (radius <= 0) {
        return;
    }

    /* 状态栏内容垂直居中于 40du，内容顶边 y = (40 − 图标 16) / 2 = 12du；
     * 圆角在该高度的内缩 = r − √(r² − (r − y)²)，内边距必须不小于它（S2 §2.4） */
    const int32_t barDu = ui::size(UiBoard::isPortrait() ? tok::Size::StatusBarPortrait : tok::Size::StatusBarLandscape);
    const int32_t topY = (barDu - ui::size(tok::Size::StatusBarIcon)) / 2;
    const int32_t inset = ui::size(tok::Size::StatusBarInset);

    if (topY >= radius) {
        return;
    }

    const float dy = static_cast<float>(radius - topY);
    const float need = static_cast<float>(radius) - std::sqrt(static_cast<float>(radius * radius) - dy * dy);
    if (static_cast<float>(inset) < need) {
        ESP_LOGE(TAG, "状态栏圆角避让不成立：内边距 %d du < 需要 %.1f du（圆角 %d du）", inset,
                 static_cast<double>(need), radius);
        return;
    }
    ESP_LOGI(TAG, "状态栏圆角避让成立：内边距 %d du >= 需要 %.1f du", inset, static_cast<double>(need));
}
