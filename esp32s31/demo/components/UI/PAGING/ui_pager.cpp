#include "ui_pager.hpp"

#include <cstdio>

#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_gesture.hpp"
#include "ui_page.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

namespace {
constexpr const char *TAG = "UI_PAGER";
constexpr std::size_t kMaxNameChars = 4;

lv_obj_t *makePlain(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
    return obj;
}

int32_t absDiff(int32_t a, int32_t b)
{
    return a > b ? a - b : b - a;
}

float clamp01(float v)
{
    return v < 0.0F ? 0.0F : (v > 1.0F ? 1.0F : v);
}

/* 页名最多 4 字，超出用省略号；按 UTF-8 码点计数，一个汉字算一个字 */
void fitTitle(const char *title, char *out, std::size_t outSize)
{
    std::size_t charStart[kMaxNameChars + 1] = {};
    std::size_t count = 0;
    for (std::size_t i = 0; title[i] != '\0'; ++i) {
        if ((static_cast<unsigned char>(title[i]) & 0xC0U) == 0x80U) {
            continue;
        }
        if (count < kMaxNameChars + 1) {
            charStart[count] = i;
        }
        ++count;
    }

    if (count <= kMaxNameChars) {
        std::snprintf(out, outSize, "%s", title);
        return;
    }
    std::snprintf(out, outSize, "%.*s…", static_cast<int>(charStart[kMaxNameChars - 1]), title);
}
}  // namespace

lv_obj_t *UiPager::s_indicatorBand = nullptr;
lv_obj_t *UiPager::s_contentRoot = nullptr;
lv_obj_t *UiPager::s_pages[UiPager::kMaxPages] = {};
lv_obj_t *UiPager::s_dots[UiPager::kMaxPages] = {};
lv_obj_t *UiPager::s_name = nullptr;
uint8_t UiPager::s_count = 0;
uint8_t UiPager::s_active = 0;
uint8_t UiPager::s_lastNameIndex = 0xFF;

int32_t UiPager::s_width = 0;
int32_t UiPager::s_height = 0;
int32_t UiPager::s_offset = 0;
bool UiPager::s_dragging = false;
bool UiPager::s_animating = false;

float UiPager::s_animFrom = 0.0F;
float UiPager::s_animTo = 0.0F;
int32_t UiPager::s_animFromOffset = 0;
int32_t UiPager::s_animToOffset = 0;

int32_t UiPager::s_indWidthPermille = 0;
int32_t UiPager::s_indColorPermille = 0;

uint8_t UiPager::s_pendingFrom = 0;
uint8_t UiPager::s_pendingTo = 0;

bool (*UiPager::s_veto)(void *user) = nullptr;
void *UiPager::s_vetoUser = nullptr;

void UiPager::setNavVeto(bool (*veto)(void *user), void *user)
{
    s_veto = veto;
    s_vetoUser = user;
}

void UiPager::init(lv_obj_t *indicatorBand, lv_obj_t *contentRoot)
{    s_indicatorBand = indicatorBand;
    s_contentRoot = contentRoot;
    s_active = 0;
    s_offset = 0;
    s_dragging = false;
    s_animating = false;
    s_name = nullptr;
    s_lastNameIndex = 0xFF;

    UiPageFrame frame{};
    UiFrame::pageFrame(&frame);
    s_width = frame.w;
    s_height = frame.h;

    UiNavCallbacks nav;
    nav.canBegin = navCanBegin;
    nav.begin = navBegin;
    nav.move = navMove;
    nav.end = navEnd;
    UiGesture::setNavCallbacks(nav);

    UiFrame::onFrameChanged(onFrameChanged, nullptr);

    buildPages();
    buildIndicator();
}

void UiPager::destroy()
{
    UiGesture::setNavCallbacks(UiNavCallbacks{});

    lv_anim_delete(nullptr, animExec);
    lv_anim_delete(&s_indWidthPermille, indicatorWidthStep);
    lv_anim_delete(&s_indColorPermille, indicatorColorStep);

    for (uint8_t i = 0; i < kMaxPages; ++i) {
        s_pages[i] = nullptr;
        s_dots[i] = nullptr;
    }
    s_name = nullptr;
    s_lastNameIndex = 0xFF;
    s_indicatorBand = nullptr;
    s_contentRoot = nullptr;
    s_count = 0;
    s_dragging = false;
    s_animating = false;
}

void UiPager::buildPages()
{
    if (s_contentRoot == nullptr) {
        return;
    }

    s_count = UiPageRegistry::count();
    if (s_count > kMaxPages) {
        s_count = kMaxPages;
    }

    for (uint8_t i = 0; i < s_count; ++i) {
        const UiPageContract *contract = UiPageRegistry::at(i);
        if (contract == nullptr) {
            continue;
        }
        lv_obj_t *page = makePlain(s_contentRoot);
        lv_obj_set_size(page, s_width, s_height);
        s_pages[i] = page;

        contract->build(page, contract->user);

        UiPageFrame frame{};
        UiFrame::pageFrame(&frame);
        if (contract->onFrame != nullptr) {
            contract->onFrame(frame, contract->user);
        }
    }

    applyOffset();
}

void UiPager::buildIndicator()
{
    if (s_indicatorBand == nullptr) {
        return;
    }

    /* 4 页切分段形态：上行当前页名，下行指示点，行间距 6du */
    const bool segmented = s_count >= 4;
    lv_obj_t *host = s_indicatorBand;
    if (segmented) {
        lv_obj_t *column = makePlain(s_indicatorBand);
        lv_obj_set_size(column, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_center(column);
        lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(column, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(column, UiBoard::px(ui::size(tok::Size::PageIndicatorSegmentedNameGap)),
                                 LV_PART_MAIN);

        s_name = lv_label_create(column);
        lv_obj_set_style_pad_all(s_name, 0, LV_PART_MAIN);
        lv_obj_set_style_text_font(s_name, UiFont::get(tok::Type::Label), LV_PART_MAIN);
        lv_obj_set_style_text_align(s_name, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        UiTheme::applyTextColor(s_name, tok::Color::TextPrimary);
        const int32_t spacingPx = tok::kTypeLabelLetterSpacingX10 * UiBoard::duX1000() / 10;
        int32_t letterPx = (spacingPx + 500) / 1000;
        if (letterPx > tok::kTypeLabelLetterSpacingMaxPx) {
            letterPx = tok::kTypeLabelLetterSpacingMaxPx;
        }
        lv_obj_set_style_text_letter_space(s_name, letterPx, LV_PART_MAIN);

        host = column;
    }

    lv_obj_t *row = makePlain(host);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    if (!segmented) {
        lv_obj_center(row);
    }
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, UiBoard::px(ui::size(tok::Size::PageIndicatorGap)), LV_PART_MAIN);

    const int32_t dotPx = UiBoard::px(ui::size(tok::Size::PageIndicatorDot));
    for (uint8_t i = 0; i < s_count; ++i) {
        lv_obj_t *dot = makePlain(row);
        lv_obj_set_size(dot, dotPx, dotPx);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, LV_PART_MAIN);
        s_dots[i] = dot;
    }

    s_indWidthPermille = static_cast<int32_t>(s_active) * 1000;
    s_indColorPermille = s_indWidthPermille;
    updateIndicator(static_cast<float>(s_active), static_cast<float>(s_active));
}

void UiPager::applyName(float progress)
{
    if (s_name == nullptr) {
        return;
    }

    int32_t index = static_cast<int32_t>(progress + 0.5F);
    if (index < 0) {
        index = 0;
    }
    if (index > static_cast<int32_t>(s_count) - 1) {
        index = static_cast<int32_t>(s_count) - 1;
    }
    if (static_cast<uint8_t>(index) == s_lastNameIndex) {
        return;
    }
    s_lastNameIndex = static_cast<uint8_t>(index);

    const UiPageContract *contract = UiPageRegistry::at(static_cast<uint8_t>(index));
    char text[32];
    fitTitle(contract != nullptr && contract->title != nullptr ? contract->title : "", text, sizeof(text));
    lv_label_set_text(s_name, text);
}

void UiPager::updateIndicator(float widthProgress, float colorProgress)
{
    const int32_t dotPx = UiBoard::px(ui::size(tok::Size::PageIndicatorDot));
    const int32_t activePx = UiBoard::px(ui::size(tok::Size::PageIndicatorActiveWidth));

    for (uint8_t i = 0; i < s_count; ++i) {
        if (s_dots[i] == nullptr) {
            continue;
        }
        const float tWidth = clamp01(1.0F - absDiff(static_cast<int32_t>(widthProgress * 1000.0F), i * 1000) / 1000.0F);
        const float tColor = clamp01(1.0F - absDiff(static_cast<int32_t>(colorProgress * 1000.0F), i * 1000) / 1000.0F);

        const int32_t width = dotPx + static_cast<int32_t>(static_cast<float>(activePx - dotPx) * tWidth);
        lv_obj_set_width(s_dots[i], width);
        lv_obj_set_style_bg_color(s_dots[i],
                                  lv_color_mix(UiTheme::color(tok::Color::TextTertiary),
                                               UiTheme::color(tok::Color::TextPrimary),
                                               static_cast<uint8_t>(tColor * 255.0F)),
                                  LV_PART_MAIN);
    }

    applyName(colorProgress);
}

void UiPager::applyOffset()
{
    for (uint8_t i = 0; i < s_count; ++i) {
        if (s_pages[i] != nullptr) {
            lv_obj_set_pos(s_pages[i], i * s_width + s_offset, 0);
        }
    }
}

void UiPager::setActive(uint8_t index, bool animate)
{
    if (index >= s_count || index == s_active) {
        return;
    }

    const int32_t target = -static_cast<int32_t>(index) * s_width;
    if (!animate) {
        const uint8_t from = s_active;
        s_active = index;
        s_offset = target;
        applyOffset();
        s_indWidthPermille = static_cast<int32_t>(index) * 1000;
        s_indColorPermille = s_indWidthPermille;
        updateIndicator(static_cast<float>(index), static_cast<float>(index));
        fireLifecycle(from, index);
        /* 活动页变了：操作区高度与填充档位要按新页契约重算 */
        UiFrame::requestLayout();
        return;
    }

    animateTo(target, index);
}

uint8_t UiPager::active()
{
    return s_active;
}

uint8_t UiPager::count()
{
    return s_count;
}

void UiPager::reapplyTheme()
{
    if (s_name != nullptr) {
        UiTheme::applyTextColor(s_name, tok::Color::TextPrimary);
    }
    /* 指示点颜色按当前进度重算：颜色是 mix 出来的，必须重新取令牌 */
    updateIndicator(static_cast<float>(s_indWidthPermille) / 1000.0F,
                    static_cast<float>(s_indColorPermille) / 1000.0F);
}

void UiPager::notifyThemeChanged()
{
    for (uint8_t i = 0; i < s_count; ++i) {
        const UiPageContract *contract = UiPageRegistry::at(i);
        if (contract != nullptr && contract->onThemeChanged != nullptr) {
            contract->onThemeChanged(contract->user);
        }
    }
}

bool UiPager::navCanBegin(void *user)
{
    (void)user;
    if (s_veto != nullptr && !s_veto(s_vetoUser)) {
        return false;
    }
    return !s_animating && s_count >= 2;
}

void UiPager::navBegin(void *user)
{
    (void)user;
    s_dragging = true;
}

void UiPager::navMove(int32_t dx, void *user)
{
    (void)user;

    if (s_width <= 0) {
        return;
    }

    int32_t delta = dx;
    const bool atEdge = (s_active == 0 && dx > 0) || (s_active + 1 >= s_count && dx < 0);
    if (atEdge) {
        delta = dx * ui::threshold(tok::Threshold::GestureEdgeDampingPermille) / 1000;
    }

    /* s_offset 是页面带的绝对偏移：静止时等于 -active * width，跟手时再叠加手指位移。
       直接写 delta 会让整条页面带瞬间跳到第 0 页。 */
    s_offset = -static_cast<int32_t>(s_active) * s_width + delta;
    applyOffset();

    const float progress = static_cast<float>(s_active) - static_cast<float>(delta) / static_cast<float>(s_width);
    s_indWidthPermille = static_cast<int32_t>(progress * 1000.0F);
    s_indColorPermille = s_indWidthPermille;
    updateIndicator(progress, progress);
}

void UiPager::navEnd(int32_t dx, int32_t velocityDuPerSec, void *user)
{
    (void)user;

    if (!s_dragging) {
        return;
    }
    s_dragging = false;

    const int32_t commitPx = s_width * ui::threshold(tok::Threshold::GestureCommitPermille) / 1000;
    const bool commit = absDiff(dx, 0) >= commitPx ||
                        absDiff(velocityDuPerSec, 0) >= ui::threshold(tok::Threshold::GestureCommitVelocity);

    int32_t target = static_cast<int32_t>(s_active);
    if (commit) {
        target += dx < 0 ? 1 : -1;
    }
    if (target < 0) {
        target = 0;
    }
    if (target > static_cast<int32_t>(s_count) - 1) {
        target = static_cast<int32_t>(s_count) - 1;
    }

    animateTo(-target * s_width, static_cast<uint8_t>(target));
}

void UiPager::onFrameChanged(const UiPageFrame &frame, void *user)
{
    (void)user;

    s_width = frame.w;
    s_height = frame.h;
    if (!s_animating) {
        s_offset = -static_cast<int32_t>(s_active) * s_width;
    }

    for (uint8_t i = 0; i < s_count; ++i) {
        if (s_pages[i] == nullptr) {
            continue;
        }
        lv_obj_set_size(s_pages[i], s_width, s_height);
        if (!s_animating) {
            lv_obj_set_pos(s_pages[i], i * s_width + s_offset, 0);
        }

        const UiPageContract *contract = UiPageRegistry::at(i);
        if (contract != nullptr && contract->onFrame != nullptr) {
            contract->onFrame(frame, contract->user);
        }
    }
}

void UiPager::animateTo(int32_t targetOffset, uint8_t targetIndex)
{
    if (s_width <= 0) {
        return;
    }

    /* 上一次切页动画没跑完就又来一次（例如滑动动画期间触发 setActive）时，
       两条动画会同时写 s_offset 互相打架，先把旧的撤掉 */
    lv_anim_delete(nullptr, animExec);

    s_animating = true;
    s_animFromOffset = s_offset;
    s_animToOffset = targetOffset;
    /* 进度一律从绝对偏移反推：拖拽中与静止时的 s_offset 遵循同一套约定 */
    s_animFrom = -static_cast<float>(s_offset) / static_cast<float>(s_width);
    s_animTo = static_cast<float>(targetIndex);
    s_pendingFrom = s_active;
    s_pendingTo = targetIndex;
    s_active = targetIndex;

    animateIndicator(s_animFrom, s_animTo);

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_exec_cb(&anim, animExec);
    lv_anim_set_values(&anim, s_offset, targetOffset);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationSpring));
    lv_anim_set_path_cb(&anim, lv_anim_path_overshoot);
    lv_anim_set_ready_cb(&anim, animReady);
    lv_anim_start(&anim);
}

void UiPager::animateIndicator(float from, float to)
{
    const int32_t fromPermille = static_cast<int32_t>(from * 1000.0F);
    const int32_t toPermille = static_cast<int32_t>(to * 1000.0F);

    /* 胶囊变形 300ms standard，颜色 250ms fade（S2 §5.4） */
    lv_anim_delete(&s_indWidthPermille, indicatorWidthStep);
    lv_anim_t widthAnim;
    lv_anim_init(&widthAnim);
    lv_anim_set_var(&widthAnim, &s_indWidthPermille);
    lv_anim_set_exec_cb(&widthAnim, indicatorWidthStep);
    lv_anim_set_values(&widthAnim, fromPermille, toPermille);
    lv_anim_set_duration(&widthAnim, ui::motion(tok::Motion::DurationStandard));
    lv_anim_set_path_cb(&widthAnim, lv_anim_path_ease_out);
    lv_anim_start(&widthAnim);

    lv_anim_delete(&s_indColorPermille, indicatorColorStep);
    lv_anim_t colorAnim;
    lv_anim_init(&colorAnim);
    lv_anim_set_var(&colorAnim, &s_indColorPermille);
    lv_anim_set_exec_cb(&colorAnim, indicatorColorStep);
    lv_anim_set_values(&colorAnim, fromPermille, toPermille);
    lv_anim_set_duration(&colorAnim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&colorAnim, lv_anim_path_ease_out);
    lv_anim_start(&colorAnim);
}

void UiPager::indicatorWidthStep(void *var, int32_t value)
{
    (void)var;
    s_indWidthPermille = value;
    updateIndicator(static_cast<float>(value) / 1000.0F, static_cast<float>(s_indColorPermille) / 1000.0F);
}

void UiPager::indicatorColorStep(void *var, int32_t value)
{
    (void)var;
    s_indColorPermille = value;
    updateIndicator(static_cast<float>(s_indWidthPermille) / 1000.0F, static_cast<float>(value) / 1000.0F);
}

void UiPager::animExec(void *var, int32_t value)
{
    (void)var;

    s_offset = value;
    applyOffset();
}

void UiPager::animReady(lv_anim_t *anim)
{
    (void)anim;

    s_offset = s_animToOffset;
    s_animating = false;
    applyOffset();

    s_indWidthPermille = static_cast<int32_t>(s_animTo * 1000.0F);
    s_indColorPermille = s_indWidthPermille;
    updateIndicator(s_animTo, s_animTo);

    /* 生命周期在切页动画完成后触发（S2 §5.5） */
    fireLifecycle(s_pendingFrom, s_pendingTo);
    UiFrame::requestLayout();
}

void UiPager::fireLifecycle(uint8_t from, uint8_t to)
{
    if (from == to) {
        return;
    }

    const UiPageContract *fromContract = UiPageRegistry::at(from);
    const UiPageContract *toContract = UiPageRegistry::at(to);
    if (fromContract != nullptr && fromContract->onExit != nullptr) {
        fromContract->onExit(fromContract->user);
    }
    if (toContract != nullptr && toContract->onEnter != nullptr) {
        toContract->onEnter(toContract->user);
    }
}
