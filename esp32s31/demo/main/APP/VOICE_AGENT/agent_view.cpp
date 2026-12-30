/*
 * 第一页 LVGL 9.4 视图：只负责对象/样式与显示更新。
 * 事件回调运行在 LVGL 任务上下文，只投递 UiAction，不执行阻塞逻辑。
 */
#include "agent_view.hpp"

#include <cstdio>
#include <cstring>

#include "agent_fonts.hpp"
#include "esp_log.h"

namespace {

constexpr const char *TAG = "AGENT_VIEW";

constexpr uint32_t kColBg = 0x000000;
constexpr uint32_t kColCard = 0x1C1C1E;
constexpr uint32_t kColCardBorder = 0x2C2C2E;
constexpr uint32_t kColText = 0xFFFFFF;
constexpr uint32_t kColDetail = 0xD1D1D6;
constexpr uint32_t kColSecondary = 0xAEAEB2;
constexpr uint32_t kColButton = 0x2C2C2E;
constexpr uint32_t kColButtonPressed = 0x3D3D41;
constexpr uint32_t kColButtonBorder = 0x3A3A3E;
constexpr uint32_t kColBarTrack = 0x2C2C2E;
constexpr uint32_t kColBarFill = 0x30D158;
constexpr uint32_t kColTalkIdle = 0x0974DF;
constexpr uint32_t kColDotRing = 0x2A2A2E;

AgentView *s_view = nullptr;

const lv_font_t *pickFont(AgentFont role)
{
    const lv_font_t *font = agentFont(role);
    return font != nullptr ? font : &lv_font_montserrat_14;
}

lv_obj_t *createLabel(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, const char *text,
                      const lv_font_t *font, uint32_t color, lv_text_align_t align = LV_TEXT_ALIGN_LEFT)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_text_align(label, align, LV_PART_MAIN);
    lv_label_set_text(label, text);
    return label;
}

void resetBox(lv_obj_t *obj)
{
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_outline_width(obj, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(obj, 0, LV_PART_MAIN);
}

lv_obj_t *createQuickButton(lv_obj_t *parent, int32_t x, int32_t y, const char *text, UiAction action)
{
    lv_obj_t *btn = lv_obj_create(parent);
    resetBox(btn);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, 66, 48);
    lv_obj_set_style_bg_color(btn, lv_color_hex(kColButton), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn, lv_color_hex(kColButtonPressed), LV_STATE_PRESSED);
    lv_obj_set_style_radius(btn, 14, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(kColButtonBorder), LV_PART_MAIN);
    lv_obj_set_style_border_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(btn, AgentView::onQuickEvent, LV_EVENT_CLICKED,
                        reinterpret_cast<void *>(static_cast<intptr_t>(action)));

    lv_obj_t *label = createLabel(btn, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT, text,
                                  pickFont(AgentFont::SemiBold14), kColText, LV_TEXT_ALIGN_CENTER);
    lv_obj_center(label);
    return btn;
}

bool updateLabelText(lv_obj_t *label, char *cache, size_t cache_size, const char *text)
{
    if (label == nullptr || text == nullptr) {
        return false;
    }
    char normalized[160];
    strlcpy(normalized, text, cache_size);
    if (std::strcmp(cache, normalized) == 0) {
        return false;
    }
    strlcpy(cache, normalized, cache_size);
    lv_label_set_text(label, normalized);
    return true;
}

} // namespace

void AgentView::enqueue(UiAction action)
{
    if (m_actions != nullptr) {
        (void)xQueueSend(m_actions, &action, 0);
    }
}

void AgentView::onTalkEvent(lv_event_t *e)
{
    if (s_view == nullptr) {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_view->enqueue(UiAction::TalkPress);
    } else if (code == LV_EVENT_RELEASED) {
        s_view->enqueue(UiAction::TalkRelease);
    }
}

void AgentView::onQuickEvent(lv_event_t *e)
{
    if (s_view == nullptr) {
        return;
    }
    const auto action = static_cast<UiAction>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    s_view->enqueue(action);
}

esp_err_t AgentView::init(QueueHandle_t actions)
{
    if (actions == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    m_actions = actions;
    s_view = this;

    if (!agentFontsInit()) {
        ESP_LOGW(TAG, "部分中文字体加载失败，界面可能缺字");
    }

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(kColBg), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_all(scr, 0, LV_PART_MAIN);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);

    createLabel(scr, 16, 16, 140, 24, "语音助手", pickFont(AgentFont::SemiBold16), kColText);

    lv_obj_t *card = lv_obj_create(scr);
    resetBox(card);
    lv_obj_set_pos(card, 16, 46);
    lv_obj_set_size(card, 140, 156);
    lv_obj_set_style_bg_color(card, lv_color_hex(kColCard), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(card, 22, LV_PART_MAIN);
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(kColCardBorder), LV_PART_MAIN);
    lv_obj_set_style_border_opa(card, LV_OPA_COVER, LV_PART_MAIN);

    createLabel(scr, 28, 58, 116, 16, "电脑端状态", pickFont(AgentFont::Medium12), kColSecondary);

    lv_obj_t *dot_ring = lv_obj_create(scr);
    resetBox(dot_ring);
    lv_obj_set_pos(dot_ring, 25, 82);
    lv_obj_set_size(dot_ring, 16, 16);
    lv_obj_set_style_bg_color(dot_ring, lv_color_hex(kColDotRing), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(dot_ring, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(dot_ring, 8, LV_PART_MAIN);

    m_state_dot = lv_obj_create(scr);
    resetBox(m_state_dot);
    lv_obj_set_pos(m_state_dot, 28, 85);
    lv_obj_set_size(m_state_dot, 10, 10);
    lv_obj_set_style_bg_color(m_state_dot, lv_color_hex(kColSecondary), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(m_state_dot, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(m_state_dot, 5, LV_PART_MAIN);

    m_state_text = createLabel(scr, 42, 76, 102, 28, "就绪", pickFont(AgentFont::SemiBold22), kColText);

    m_detail = createLabel(scr, 28, 108, 116, 48, "按住说话，说出你的请求。",
                           pickFont(AgentFont::Body12Full), kColDetail);
    lv_label_set_long_mode(m_detail, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_line_space(m_detail, 2, LV_PART_MAIN);

    m_link = createLabel(scr, 28, 168, 84, 16, "电脑在线", pickFont(AgentFont::Body12Full), kColSecondary);
    m_timer = createLabel(scr, 112, 168, 32, 16, "00:00", pickFont(AgentFont::Body12Full),
                          kColSecondary, LV_TEXT_ALIGN_RIGHT);

    m_meter_title = createLabel(scr, 16, 216, 96, 16, "麦克风电平", pickFont(AgentFont::Medium12),
                                kColSecondary);
    m_meter_value = createLabel(scr, 112, 216, 44, 16, "-60 dB", pickFont(AgentFont::Body12Full),
                                kColDetail, LV_TEXT_ALIGN_RIGHT);

    m_bar = lv_bar_create(scr);
    lv_obj_remove_style_all(m_bar);
    lv_obj_set_pos(m_bar, 16, 238);
    lv_obj_set_size(m_bar, 140, 10);
    lv_bar_set_range(m_bar, 0, 100);
    lv_bar_set_value(m_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(m_bar, lv_color_hex(kColBarTrack), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(m_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(m_bar, 5, LV_PART_MAIN);
    lv_obj_set_style_bg_color(m_bar, lv_color_hex(kColBarFill), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(m_bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(m_bar, 5, LV_PART_INDICATOR);
    lv_obj_set_style_pad_all(m_bar, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(m_bar, 0, LV_PART_INDICATOR);

    createLabel(scr, 16, 264, 140, 16, "快捷指令", pickFont(AgentFont::Medium12), kColSecondary);

    createQuickButton(scr, 16, 284, "YES", UiAction::Yes);
    createQuickButton(scr, 90, 284, "NO", UiAction::No);
    createQuickButton(scr, 16, 340, "PAUSE", UiAction::Pause);
    createQuickButton(scr, 90, 340, "SKIP", UiAction::Skip);

    m_record_state = createLabel(scr, 16, 408, 140, 20, "按住录音", pickFont(AgentFont::Medium14),
                                 kColDetail, LV_TEXT_ALIGN_CENTER);

    m_talk_btn = lv_obj_create(scr);
    resetBox(m_talk_btn);
    lv_obj_set_pos(m_talk_btn, 16, 436);
    lv_obj_set_size(m_talk_btn, 140, 140);
    lv_obj_set_style_bg_color(m_talk_btn, lv_color_hex(kColTalkIdle), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(m_talk_btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(m_talk_btn, 70, LV_PART_MAIN);
    lv_obj_set_style_border_width(m_talk_btn, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(m_talk_btn, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_border_opa(m_talk_btn, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(m_talk_btn, 10, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(m_talk_btn, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(m_talk_btn, LV_OPA_30, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(m_talk_btn, 4, LV_PART_MAIN);
    lv_obj_add_flag(m_talk_btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(m_talk_btn, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(m_talk_btn, AgentView::onTalkEvent, LV_EVENT_ALL, nullptr);

    m_talk_label = createLabel(m_talk_btn, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT, "按住说话",
                               pickFont(AgentFont::SemiBold22), kColText, LV_TEXT_ALIGN_CENTER);
    lv_obj_center(m_talk_label);

    m_hint = createLabel(scr, 16, 586, 140, 16, "按住开始录音", pickFont(AgentFont::Body12Full),
                         kColSecondary, LV_TEXT_ALIGN_CENTER);

    return ESP_OK;
}

esp_err_t AgentView::setStateText(const char *text)
{
    if (m_state_text == nullptr || text == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    (void)updateLabelText(m_state_text, m_state_cache, sizeof(m_state_cache), text);
    return ESP_OK;
}

esp_err_t AgentView::setStateDot(uint32_t rgb888)
{
    if (m_state_dot == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    if (rgb888 != m_dot_color) {
        lv_obj_set_style_bg_color(m_state_dot, lv_color_hex(rgb888), LV_PART_MAIN);
        m_dot_color = rgb888;
    }
    return ESP_OK;
}

esp_err_t AgentView::setDetail(const char *text)
{
    if (m_detail == nullptr || text == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    (void)updateLabelText(m_detail, m_detail_cache, sizeof(m_detail_cache), text);
    return ESP_OK;
}

esp_err_t AgentView::setLinkText(const char *text)
{
    if (m_link == nullptr || text == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    (void)updateLabelText(m_link, m_link_cache, sizeof(m_link_cache), text);
    return ESP_OK;
}

esp_err_t AgentView::setTimer(uint32_t seconds)
{
    if (m_timer == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    char text[16];
    const uint32_t minutes = seconds / 60U;
    const uint32_t secs = seconds % 60U;
    std::snprintf(text, sizeof(text), "%02u:%02u",
                  static_cast<unsigned>(minutes > 99U ? 99U : minutes),
                  static_cast<unsigned>(secs));
    (void)updateLabelText(m_timer, m_timer_cache, sizeof(m_timer_cache), text);
    return ESP_OK;
}

esp_err_t AgentView::setMeterTitle(const char *text)
{
    if (m_meter_title == nullptr || text == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    (void)updateLabelText(m_meter_title, m_meter_title_cache, sizeof(m_meter_title_cache), text);
    return ESP_OK;
}

esp_err_t AgentView::setMeterValue(const char *text)
{
    if (m_meter_value == nullptr || text == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    (void)updateLabelText(m_meter_value, m_meter_value_cache, sizeof(m_meter_value_cache), text);
    return ESP_OK;
}

esp_err_t AgentView::setMeterPercent(int percent)
{
    if (m_bar == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    if (percent != m_meter_percent) {
        lv_bar_set_value(m_bar, percent, LV_ANIM_OFF);
        m_meter_percent = percent;
    }
    return ESP_OK;
}

esp_err_t AgentView::setRecordState(const char *text)
{
    if (m_record_state == nullptr || text == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    (void)updateLabelText(m_record_state, m_record_state_cache, sizeof(m_record_state_cache), text);
    return ESP_OK;
}

esp_err_t AgentView::setTalkButton(const char *label, uint32_t rgb888)
{
    if (m_talk_btn == nullptr || m_talk_label == nullptr || label == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    char normalized[16];
    strlcpy(normalized, label, sizeof(normalized));
    if (std::strcmp(m_talk_label_cache, normalized) != 0) {
        strlcpy(m_talk_label_cache, normalized, sizeof(m_talk_label_cache));
        lv_label_set_text(m_talk_label, normalized);
    }
    if (rgb888 != m_talk_color) {
        lv_obj_set_style_bg_color(m_talk_btn, lv_color_hex(rgb888), LV_PART_MAIN);
        m_talk_color = rgb888;
    }
    return ESP_OK;
}

esp_err_t AgentView::setHint(const char *text)
{
    if (m_hint == nullptr || text == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    (void)updateLabelText(m_hint, m_hint_cache, sizeof(m_hint_cache), text);
    return ESP_OK;
}
