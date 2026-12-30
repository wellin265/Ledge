#pragma once

#include <cstdint>

#include "esp_err.h"
#include "my_iic.hpp"

/**
 * @brief AXP2101 电源管理配置
 *
 * ALDO4=3.3V 为 microSD 供电；BLDO2=2.8V、DLDO2=1.5V 为 OV3660 供电。
 */
struct Axp2101Config {
    uint8_t addr = 0x34;             /* 7-bit I2C 地址 */
    uint32_t scl_hz = 100 * 1000;    /* AXP2101 保证的最高速率 */
    uint32_t timeout_ms = 200;       /* 单次事务超时 */
    uint16_t aldo4_mv = 3300;        /* ALDO4 目标电压：500..3500mV，100mV/step */
    uint16_t bldo2_mv = 2800;        /* BLDO2 摄像头 2.8V：500..3500mV，100mV/step */
    uint16_t dldo2_mv = 1500;        /* DLDO2 摄像头 1.5V：500..3400mV，100mV/step */
    uint8_t id_retries = 5;          /* 上电初期 IC_TYPE 读取重试次数 */
};

/**
 * @brief AXP2101 精简驱动：校验芯片 ID 并控制 ALDO4/BLDO2/DLDO2
 *
 * 总线由业务层通过 MyIic 注入；对象析构时注销 I2C 设备，不关闭外设电源轨。
 */
class Axp2101 {
public:
    explicit Axp2101(MyIic &iic, const Axp2101Config &cfg = {});
    ~Axp2101();
    Axp2101(const Axp2101 &) = delete;
    Axp2101 &operator=(const Axp2101 &) = delete;

    /* 幂等：注册设备 → 校验 IC_TYPE(0x4A) → 配置并打开 ALDO4/BLDO2/DLDO2 */
    esp_err_t init();
    /* 幂等清理 I2C 设备句柄，不关闭电源轨 */
    void deinit();

    /* 设置 ALDO4 电压并使能；保留其他 LDO 的使能状态 */
    esp_err_t enableAldo4(uint16_t mv = 3300);
    esp_err_t setAldo4Enabled(bool enable);
    /* 回读 ALDO4 实际使能状态和电压码 */
    esp_err_t readAldo4(bool *enabled, uint16_t *mv);

    /* 设置 BLDO2/DLDO2 电压并使能；保留同寄存器其他 LDO 状态 */
    esp_err_t enableBldo2(uint16_t mv = 2800);
    esp_err_t enableDldo2(uint16_t mv = 1500);

    uint8_t chipId() const { return m_chip_id; }
    bool inited() const { return m_inited; }

private:
    esp_err_t readReg(uint8_t reg, uint8_t *value);
    esp_err_t writeReg(uint8_t reg, uint8_t value);
    esp_err_t enableLdo(uint8_t onoff_reg, uint8_t enable_bit, uint8_t voltage_reg,
                        uint16_t mv, uint16_t min_mv, uint16_t max_mv, const char *name);

    MyIic &m_iic;
    Axp2101Config m_cfg;
    MyIicDevice *m_dev = nullptr;
    uint8_t m_chip_id = 0;
    bool m_inited = false;
    static constexpr const char *TAG = "AXP2101";
};
