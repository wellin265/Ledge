/*
 * 通用 LDO 通道驱动：业务层注入通道号与电压，句柄只在本对象内部管理
 * 本工程：ESP_LDO_V04 (chan_id=4) 输出 1.8V，给 VDDIO_6 域（audio 芯片通信）供电
 * 注意：LDO1 被 SPI Flash、LDO2 被 PSRAM、LDO3 被 MIPI PHY 占用，不要重复申请
 */
#include "my_ldo.hpp"

#include "esp_check.h"
#include "esp_log.h"

static constexpr const char *TAG = "MYLDO";

MyLdo::MyLdo(const LdoChannelConfig &cfg) : m_cfg(cfg)
{
}

MyLdo::~MyLdo()
{
    /* 步骤 1: 释放 LDO 通道句柄 */
    if (m_chan != nullptr) {
        esp_ldo_release_channel(m_chan);
        m_chan = nullptr;
    }
}

esp_err_t MyLdo::init()
{
    /* 步骤 1: 幂等检查 */
    if (m_chan != nullptr) {
        return ESP_OK;
    }

    /* 步骤 2: 校验通道号（ESP32-P4 仅 1~4） */
    if (m_cfg.chan_id < 1 || m_cfg.chan_id > 4 || m_cfg.voltage_mv <= 0) {
        ESP_LOGE(TAG, "LDO 参数非法 (chan=%d, voltage=%d mV)", m_cfg.chan_id, m_cfg.voltage_mv);
        return ESP_ERR_INVALID_ARG;
    }

    /* 步骤 3: 申请并使能通道 */
    esp_ldo_channel_config_t ldo_cfg = {};
    ldo_cfg.chan_id = m_cfg.chan_id;
    ldo_cfg.voltage_mv = m_cfg.voltage_mv;
    ldo_cfg.voltage_stable_delay_us = m_cfg.voltage_stable_delay_us;
    ESP_ERROR_CHECK(esp_ldo_acquire_channel(&ldo_cfg, &m_chan));

    ESP_LOGI(TAG, "ESP_LDO_V%02d 初始化完成 (%d mV)", m_cfg.chan_id, m_cfg.voltage_mv);
    return ESP_OK;
}
