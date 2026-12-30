#pragma once

#include "esp_err.h"
#include "esp_ldo_regulator.h"

/**
 * @brief 通用 LDO 通道配置，chan_id 按 ESP32-P4 数据手册（1~4 对应 VO1~VO4）
 */
struct LdoChannelConfig {
    int chan_id = 4;                      /* 默认 ESP_LDO_V04（VDDIO_6 域） */
    int voltage_mv = 1800;                /* 默认 1.8V，供 audio 芯片 IO */
    uint32_t voltage_stable_delay_us = 200; /* 使能后等待电压稳定的延时 */
};

/**
 * @brief 自封装通用 LDO 电源通道，句柄只在本对象内部管理
 */
class MyLdo {
public:
    explicit MyLdo(const LdoChannelConfig &cfg = {});
    ~MyLdo();
    MyLdo(const MyLdo &) = delete;
    MyLdo &operator=(const MyLdo &) = delete;

    esp_err_t init();

private:
    LdoChannelConfig m_cfg;
    esp_ldo_channel_handle_t m_chan = nullptr;
};
