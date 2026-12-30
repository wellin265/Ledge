#pragma once

#include <cstdint>

#include "agent_model.hpp"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "lvgl.h"

class AgentView {
public:
    esp_err_t init(QueueHandle_t actions);
    esp_err_t setStateText(const char *text);
    esp_err_t setStateDot(uint32_t rgb888);
    esp_err_t setDetail(const char *text);
    esp_err_t setLinkText(const char *text);
    esp_err_t setTimer(uint32_t seconds);
    esp_err_t setMeterTitle(const char *text);
    esp_err_t setMeterValue(const char *text);
    esp_err_t setMeterPercent(int percent);
    esp_err_t setRecordState(const char *text);
    esp_err_t setTalkButton(const char *label, uint32_t rgb888);
    esp_err_t setHint(const char *text);

    static void onTalkEvent(lv_event_t *e);
    static void onQuickEvent(lv_event_t *e);

private:
    QueueHandle_t m_actions = nullptr;
    lv_obj_t *m_state_dot = nullptr;
    lv_obj_t *m_state_text = nullptr;
    lv_obj_t *m_detail = nullptr;
    lv_obj_t *m_link = nullptr;
    lv_obj_t *m_timer = nullptr;
    lv_obj_t *m_meter_title = nullptr;
    lv_obj_t *m_meter_value = nullptr;
    lv_obj_t *m_bar = nullptr;
    lv_obj_t *m_record_state = nullptr;
    lv_obj_t *m_talk_btn = nullptr;
    lv_obj_t *m_talk_label = nullptr;
    lv_obj_t *m_hint = nullptr;

    char m_state_cache[32] = {};
    uint32_t m_dot_color = 0;
    char m_detail_cache[160] = {};
    char m_link_cache[32] = {};
    char m_timer_cache[16] = {};
    char m_meter_title_cache[32] = {};
    char m_meter_value_cache[24] = {};
    int32_t m_meter_percent = -1;
    char m_record_state_cache[32] = {};
    char m_talk_label_cache[16] = {};
    uint32_t m_talk_color = 0;
    char m_hint_cache[64] = {};

    void enqueue(UiAction action);
};
