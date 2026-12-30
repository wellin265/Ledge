#pragma once

#include <cstdint>

#include "driver/gpio.h"
#include "esp_err.h"
#include "my_iic.hpp"

/**
 * @brief AXP2101 电源管理配置
 *
 * 本板电源树（严禁改错）：
 *   DCDC1 = 3.3V -> ESP32-P4 / ESP32-U4（驱动绝不写 DCDC 使能/电压寄存器）；
 *   ALDO1 = 1.8V -> audio（CS43131）；
 *   ALDO3 = 3.3V -> SD card、MIC。
 */
struct Axp2101Config {
    uint8_t addr = 0x34;                 /* 7-bit I2C 地址 */
    uint32_t scl_hz = 100 * 1000;        /* AXP2101 保证的最高 100kHz（可独立于共总线的 400kHz 触摸） */
    uint32_t timeout_ms = 100;           /* 单次 I2C 事务超时 */
    uint16_t aldo1_mv = 1800;            /* audio 供电，固定 1.8V */
    uint16_t aldo3_mv = 3300;            /* SD + MIC 供电，固定 3.3V */
    bool enable_aldo1 = true;
    bool enable_aldo3 = true;
    bool enable_gauge = true;            /* 使能电量计，便于读取电量百分比 0xA4 */
    gpio_num_t irq_io = GPIO_NUM_NC;     /* PMIC_IRQ，低有效；NC 时不配置中断脚 */
    uint8_t id_retries = 5;              /* 上电初期读 IC_TYPE 的重试次数 */
};

/**
 * @brief AXP2101 状态快照（电量与电源轨回读）
 */
struct Axp2101Status {
    uint8_t chip_id = 0;
    bool bat_present = false;
    bool vbus_present = false;
    bool charging = false;
    bool battery_pct_valid = false;
    uint8_t battery_pct = 0;
    bool aldo1_enabled = false;
    uint16_t aldo1_mv = 0;
    bool aldo3_enabled = false;
    uint16_t aldo3_mv = 0;
};

/**
 * @brief AXP2101 PMIC 驱动：构造注入 MyIic 总线，不自行创建总线
 *
 * 注意：不修改 PWRON 长按关机配置（寄存器 0x27/0x22 保持硬件现状，本板 4s 硬件关机）。
 */
class Axp2101 {
public:
    explicit Axp2101(MyIic &iic, const Axp2101Config &cfg = {});
    ~Axp2101();
    Axp2101(const Axp2101 &) = delete;
    Axp2101 &operator=(const Axp2101 &) = delete;

    /* 幂等：注册 I2C 设备（100kHz）→ 校验 IC_TYPE(0x03)=0x4A → 确认 ALDO1/ALDO3 电压与使能 */
    esp_err_t init();
    /* 注销 I2C 设备句柄，绝不关闭 DCDC1 或外设电源轨 */
    void deinit();

    esp_err_t readReg(uint8_t reg, uint8_t *value);
    esp_err_t writeReg(uint8_t reg, uint8_t value);
    esp_err_t readStatus(Axp2101Status *out);
    esp_err_t setAldo1(uint16_t mv);
    esp_err_t setAldo3(uint16_t mv);

    /* PMIC IRQ（低有效）查询与 RW1C 状态处理：写回 bits 清除对应位，禁止读改写状态寄存器 */
    bool irqPending() const;
    esp_err_t readIrqStatus(uint8_t bank, uint8_t *value);
    esp_err_t ackIrqStatus(uint8_t bank, uint8_t bits);

    uint8_t chipId() const { return m_chip_id; }
    bool inited() const { return m_inited; }

private:
    esp_err_t configureAldo(uint8_t enable_bit, uint8_t voltage_reg, uint16_t mv, const char *name);
    static uint16_t decodeAldoMv(uint8_t reg_val) { return static_cast<uint16_t>(500 + (reg_val & 0x1F) * 100); }

    MyIic &m_iic;
    Axp2101Config m_cfg;
    i2c_master_dev_handle_t m_dev = nullptr;
    uint8_t m_chip_id = 0;
    bool m_inited = false;
    static constexpr const char *TAG = "AXP2101";
};
