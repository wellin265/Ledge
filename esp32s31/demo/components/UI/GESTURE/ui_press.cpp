#include "ui_press.hpp"

#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

namespace {
constexpr const char *TAG = "UI_PRESS";
constexpr uint8_t kMaxEntries = 64;
constexpr int32_t kTextDimPermille = 500;

struct Entry {
    lv_obj_t *obj = nullptr;
    UiPressStyle style = UiPressStyle::Scale;
    int32_t value = 0;
    bool enabled = false;
};

Entry s_entries[kMaxEntries] = {};

Entry *findEntry(lv_obj_t *obj)
{
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            return &s_entries[i];
        }
    }
    return nullptr;
}

Entry *allocEntry(lv_obj_t *obj)
{
    Entry *entry = findEntry(obj);
    if (entry != nullptr) {
        return entry;
    }
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == nullptr) {
            s_entries[i].obj = obj;
            return &s_entries[i];
        }
    }
    return nullptr;
}

int32_t restValue(UiPressStyle style)
{
    switch (style) {
    case UiPressStyle::Scale:
    case UiPressStyle::ScaleCard:
        return 1000;
    case UiPressStyle::SoftBg:
        return 0;
    case UiPressStyle::TextDim:
        return 255;
    }
    return 1000;
}

int32_t pressedValue(UiPressStyle style)
{
    switch (style) {
    case UiPressStyle::Scale:
        return ui::motion(tok::Motion::PressScalePermille);
    case UiPressStyle::ScaleCard:
        return ui::motion(tok::Motion::PressScaleCardPermille);
    case UiPressStyle::SoftBg:
        return UiTheme::opa(tok::Color::AccentSoft);
    case UiPressStyle::TextDim:
        return 255 * kTextDimPermille / 1000;
    }
    return 1000;
}

void applyValue(Entry *entry, int32_t value)
{
    switch (entry->style) {
    case UiPressStyle::Scale:
    case UiPressStyle::ScaleCard:
        /* LVGL 的 transform_scale 以 LV_SCALE_NONE(256) 为 1.0，这里统一从千分比换算 */
        lv_obj_set_style_transform_scale_x(entry->obj, LV_SCALE_NONE * value / 1000, LV_PART_MAIN);
        lv_obj_set_style_transform_scale_y(entry->obj, LV_SCALE_NONE * value / 1000, LV_PART_MAIN);
        break;
    case UiPressStyle::SoftBg:
        lv_obj_set_style_bg_opa(entry->obj, static_cast<lv_opa_t>(value), LV_PART_MAIN);
        break;
    case UiPressStyle::TextDim:
        lv_obj_set_style_text_opa(entry->obj, static_cast<lv_opa_t>(value), LV_PART_MAIN);
        break;
    }
}

void step(void *var, int32_t value)
{
    Entry *entry = static_cast<Entry *>(var);
    if (entry->obj == nullptr) {
        return;
    }
    entry->value = value;
    applyValue(entry, value);
}

void animateTo(Entry *entry, int32_t to)
{
    lv_anim_delete(entry, step);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, entry);
    lv_anim_set_exec_cb(&anim, step);
    lv_anim_set_values(&anim, entry->value, to);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationPress));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

void onPressed(lv_event_t *e)
{
    Entry *entry = findEntry(static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e)));
    if (entry == nullptr || !entry->enabled) {
        return;
    }
    if (entry->style == UiPressStyle::SoftBg) {
        /* 按下时才取色：深浅色切换后不依赖 attach 时的旧值 */
        UiTheme::applyBg(entry->obj, tok::Color::AccentSoft);
    }
    animateTo(entry, pressedValue(entry->style));
}

void onReleased(lv_event_t *e)
{
    Entry *entry = findEntry(static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e)));
    if (entry != nullptr && entry->enabled) {
        animateTo(entry, restValue(entry->style));
    }
}

void onDeleted(lv_event_t *e)
{
    Entry *entry = findEntry(static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e)));
    if (entry != nullptr) {
        lv_anim_delete(entry, step);
        *entry = Entry{};
    }
}
}  // namespace

void UiPress::attach(lv_obj_t *obj, UiPressStyle style)
{
    if (obj == nullptr) {
        return;
    }

    Entry *entry = allocEntry(obj);
    if (entry == nullptr) {
        ESP_LOGW(TAG, "按压反馈表已满（上限 %u），本次 attach 被放弃", static_cast<unsigned>(kMaxEntries));
        return;
    }
    if (!entry->enabled) {
        lv_obj_add_event_cb(obj, onPressed, LV_EVENT_PRESSED, nullptr);
        lv_obj_add_event_cb(obj, onReleased, LV_EVENT_RELEASED, nullptr);
        /* 拖动开始时唯一的回弹时机：LVGL 进滚动态不发 PRESS_LOST，由 UiGesture 在方向锁定时补发 */
        lv_obj_add_event_cb(obj, onReleased, LV_EVENT_PRESS_LOST, nullptr);
        lv_obj_add_event_cb(obj, onDeleted, LV_EVENT_DELETE, nullptr);
    }

    entry->style = style;
    entry->enabled = true;
    entry->value = restValue(style);

    switch (style) {
    case UiPressStyle::Scale:
    case UiPressStyle::ScaleCard:
        /* LVGL 的 transform pivot 默认在左上角，必须显式指到中心 */
        lv_obj_set_style_transform_pivot_x(obj, LV_PCT(50), LV_PART_MAIN);
        lv_obj_set_style_transform_pivot_y(obj, LV_PCT(50), LV_PART_MAIN);
        break;
    case UiPressStyle::SoftBg:
        UiTheme::applyBg(obj, tok::Color::AccentSoft);
        lv_obj_set_style_radius(obj, UiBoard::px(ui::size(tok::Size::RadiusControl)), LV_PART_MAIN);
        break;
    case UiPressStyle::TextDim:
        break;
    }
    applyValue(entry, entry->value);
}

void UiPress::detach(lv_obj_t *obj)
{
    Entry *entry = findEntry(obj);
    if (entry == nullptr || !entry->enabled) {
        return;
    }
    entry->enabled = false;
    animateTo(entry, restValue(entry->style));
}

void UiPress::release(lv_obj_t *obj)
{
    Entry *entry = findEntry(obj);
    if (entry != nullptr && entry->enabled) {
        animateTo(entry, restValue(entry->style));
    }
}

uint8_t UiPress::attachedCount()
{
    uint8_t count = 0;
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj != nullptr && s_entries[i].enabled) {
            ++count;
        }
    }
    return count;
}

uint8_t UiPress::capacity()
{
    return kMaxEntries;
}
