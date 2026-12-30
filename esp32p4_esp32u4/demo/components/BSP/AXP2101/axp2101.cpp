/*
 * AXP2101 PMIC 驱动（寄存器依据 AXP2101 Datasheet 与本地已验证参考实现）
 *   IC_TYPE(0x03)=0x4A；STATUS1(0x00) bit5=VBUS good / bit3=电池存在；
 *   STATUS2(0x01) [7:5]=充放电方向(1=充电)、[2:0]=充电阶段；电量百分比(0xA4)；
 *   LDO ON/OFF0(0x90): bit0=ALDO1、bit2=ALDO3；电压码 [4:0]: 0.5V + code*0.1V；
 *   ALDO1 电压寄存器 0x92，ALDO3 电压寄存器 0x94；IRQ 状态 0x48~0x4A（RW1C）。
 * 严禁写 DCDC 控制寄存器 0x80~0x85（DCDC1 是 P4/U4 的 3.3V 主供电）。
 */
#include "axp2101.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static constexpr uint8_t REG_STATUS1 = 0x00;
static constexpr uint8_t REG_STATUS2 = 0x01;
static constexpr uint8_t REG_IC_TYPE = 0x03;
static constexpr uint8_t REG_MODULE_ENABLE = 0x18;
static constexpr uint8_t REG_IRQ_STATUS0 = 0x48;
static constexpr uint8_t REG_LDO_ONOFF0 = 0x90;
static constexpr uint8_t REG_ALDO1_VOLTAGE = 0x92;
static constexpr uint8_t REG_ALDO3_VOLTAGE = 0x94;
static constexpr uint8_t REG_BATTERY_PERCENT = 0xA4;

static constexpr uint8_t CHIP_ID_AXP2101 = 0x4A;
static constexpr uint8_t STATUS_VBUS_GOOD = (1U << 5);
static constexpr uint8_t STATUS_BAT_PRESENT = (1U << 3);
static constexpr uint8_t GAUGE_ENABLE = (1U << 3);
static constexpr uint8_t ALDO1_ENABLE_BIT = 0;
static constexpr uint8_t ALDO3_ENABLE_BIT = 2;
static constexpr uint16_t LDO_MIN_MV = 500;
static constexpr uint16_t LDO_MAX_MV = 3500;
static constexpr uint16_t LDO_STEP_MV = 100;

Axp2101::Axp2101(MyIic &iic, const Axp2101Config &cfg) : m_iic(iic), m_cfg(cfg)
{
}

Axp2101::~Axp2101()
{
    deinit();
}

void Axp2101::deinit()
{
    if (m_dev != nullptr) {
        (void)i2c_master_bus_rm_device(m_dev);
        m_dev = nullptr;
    }
    m_inited = false;
}

esp_err_t Axp2101::readReg(uint8_t reg, uint8_t *value)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr && value != nullptr, ESP_ERR_INVALID_ARG, TAG, "参数或句柄为空");
    return i2c_master_transmit_receive(m_dev, &reg, 1, value, 1, static_cast<int>(m_cfg.timeout_ms));
}

esp_err_t Axp2101::writeReg(uint8_t reg, uint8_t value)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    const uint8_t data[2] = {reg, value};
    return i2c_master_transmit(m_dev, data, sizeof(data), static_cast<int>(m_cfg.timeout_ms));
}

esp_err_t Axp2101::configureAldo(uint8_t enable_bit, uint8_t voltage_reg, uint16_t mv, const char *name)
{
    ESP_RETURN_ON_FALSE(mv >= LDO_MIN_MV && mv <= LDO_MAX_MV && ((mv - LDO_MIN_MV) % LDO_STEP_MV) == 0,
                        ESP_ERR_INVALID_ARG, TAG, "%s 电压非法: %umV", name, static_cast<unsigned>(mv));

    /* 步骤 1: 先设置目标电压码（保留 bit7:5），再回读确认 */
    const uint8_t code = static_cast<uint8_t>((mv - LDO_MIN_MV) / LDO_STEP_MV);
    uint8_t vreg = 0;
    ESP_RETURN_ON_ERROR(readReg(voltage_reg, &vreg), TAG, "%s 读电压失败", name);
    ESP_RETURN_ON_ERROR(writeReg(voltage_reg, static_cast<uint8_t>((vreg & 0xE0U) | code)), TAG, "%s 写电压失败", name);
    ESP_RETURN_ON_ERROR(readReg(voltage_reg, &vreg), TAG, "%s 回读电压失败", name);
    if ((vreg & 0x1FU) != code) {
        ESP_LOGE(TAG, "%s 电压回读不一致: 0x%02X", name, vreg);
        return ESP_ERR_INVALID_RESPONSE;
    }

    /* 步骤 2: 读改写 0x90 只置位本通道使能位，绝不动同寄存器其他 LDO */
    uint8_t onoff = 0;
    ESP_RETURN_ON_ERROR(readReg(REG_LDO_ONOFF0, &onoff), TAG, "%s 读使能失败", name);
    ESP_RETURN_ON_ERROR(writeReg(REG_LDO_ONOFF0, static_cast<uint8_t>(onoff | (1U << enable_bit))), TAG, "%s 写使能失败", name);
    ESP_RETURN_ON_ERROR(readReg(REG_LDO_ONOFF0, &onoff), TAG, "%s 回读使能失败", name);
    if ((onoff & (1U << enable_bit)) == 0) {
        ESP_LOGE(TAG, "%s 使能位未生效: 0x%02X", name, onoff);
        return ESP_ERR_INVALID_RESPONSE;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_LOGI(TAG, "%s 已确认开启: %umV (0x90=0x%02X, 0x%02X=0x%02X)", name,
             static_cast<unsigned>(mv), onoff, voltage_reg, vreg);
    return ESP_OK;
}

esp_err_t Axp2101::setAldo1(uint16_t mv)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    return configureAldo(ALDO1_ENABLE_BIT, REG_ALDO1_VOLTAGE, mv, "ALDO1");
}

esp_err_t Axp2101::setAldo3(uint16_t mv)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    return configureAldo(ALDO3_ENABLE_BIT, REG_ALDO3_VOLTAGE, mv, "ALDO3");
}

esp_err_t Axp2101::init()
{
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_iic.inited(), ESP_ERR_INVALID_STATE, TAG, "I2C 总线尚未初始化");

    if (m_cfg.irq_io != GPIO_NUM_NC) {
        gpio_config_t irq_cfg = {};
        irq_cfg.pin_bit_mask = (1ULL << static_cast<int>(m_cfg.irq_io));
        irq_cfg.mode = GPIO_MODE_INPUT;
        irq_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
        irq_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
        irq_cfg.intr_type = GPIO_INTR_DISABLE;
        ESP_RETURN_ON_ERROR(gpio_config(&irq_cfg), TAG, "PMIC_IRQ 引脚配置失败");
    }

    if (m_dev == nullptr) {
        ESP_RETURN_ON_ERROR(m_iic.addDevice(m_cfg.addr, &m_dev, m_cfg.scl_hz), TAG, "添加 AXP2101 到 I2C 总线失败");
    }

    /* 上电初期 PMIC 可能尚未就绪，允许重读 ID */
    uint8_t chip_id = 0;
    esp_err_t err = ESP_FAIL;
    for (uint8_t i = 0; i < m_cfg.id_retries; ++i) {
        err = readReg(REG_IC_TYPE, &chip_id);
        if (err == ESP_OK) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (err != ESP_OK || chip_id != CHIP_ID_AXP2101) {
        ESP_LOGE(TAG, "AXP2101 ID 校验失败: err=%s, id=0x%02X (期望 0x%02X)",
                 esp_err_to_name(err), chip_id, CHIP_ID_AXP2101);
        (void)i2c_master_bus_rm_device(m_dev);
        m_dev = nullptr;
        return (err != ESP_OK) ? err : ESP_ERR_NOT_FOUND;
    }
    m_chip_id = chip_id;

    /* 只配置电源树分配的 ALDO1 / ALDO3，DCDC1 不动 */
    if (m_cfg.enable_aldo1) {
        ESP_RETURN_ON_ERROR(setAldo1(m_cfg.aldo1_mv), TAG, "ALDO1 配置失败");
    }
    if (m_cfg.enable_aldo3) {
        ESP_RETURN_ON_ERROR(setAldo3(m_cfg.aldo3_mv), TAG, "ALDO3 配置失败");
    }

    /* 可选开启电量计（0x18 bit3） */
    if (m_cfg.enable_gauge) {
        uint8_t mod = 0;
        if (readReg(REG_MODULE_ENABLE, &mod) == ESP_OK && (mod & GAUGE_ENABLE) == 0) {
            (void)writeReg(REG_MODULE_ENABLE, static_cast<uint8_t>(mod | GAUGE_ENABLE));
        }
    }

    m_inited = true;
    ESP_LOGI(TAG, "AXP2101 就绪 (ID=0x%02X, 总线速率=%uHz, PWRON 硬件关机配置保持不动)",
             m_chip_id, static_cast<unsigned>(m_cfg.scl_hz));
    return ESP_OK;
}

esp_err_t Axp2101::readStatus(Axp2101Status *out)
{
    ESP_RETURN_ON_FALSE(out != nullptr && m_dev != nullptr, ESP_ERR_INVALID_ARG, TAG, "参数非法或未初始化");
    *out = {};
    uint8_t s1 = 0, s2 = 0, onoff = 0, v1 = 0, v3 = 0;
    ESP_RETURN_ON_ERROR(readReg(REG_IC_TYPE, &out->chip_id), TAG, "读 ID");
    ESP_RETURN_ON_ERROR(readReg(REG_STATUS1, &s1), TAG, "读 STATUS1");
    ESP_RETURN_ON_ERROR(readReg(REG_STATUS2, &s2), TAG, "读 STATUS2");
    out->bat_present = (s1 & STATUS_BAT_PRESENT) != 0;
    out->vbus_present = (s1 & STATUS_VBUS_GOOD) != 0;
    const uint8_t direction = static_cast<uint8_t>((s2 >> 5) & 3U);
    const uint8_t phase = static_cast<uint8_t>(s2 & 7U);
    out->charging = out->bat_present && out->vbus_present && direction == 1 && phase <= 3;
    if (out->bat_present) {
        uint8_t pct = 0;
        if (readReg(REG_BATTERY_PERCENT, &pct) == ESP_OK && pct <= 100) {
            out->battery_pct_valid = true;
            out->battery_pct = pct;
        }
    }

    if (readReg(REG_LDO_ONOFF0, &onoff) == ESP_OK) {
        out->aldo1_enabled = (onoff & (1U << ALDO1_ENABLE_BIT)) != 0;
        out->aldo3_enabled = (onoff & (1U << ALDO3_ENABLE_BIT)) != 0;
    }
    if (readReg(REG_ALDO1_VOLTAGE, &v1) == ESP_OK) {
        out->aldo1_mv = decodeAldoMv(v1);
    }
    if (readReg(REG_ALDO3_VOLTAGE, &v3) == ESP_OK) {
        out->aldo3_mv = decodeAldoMv(v3);
    }
    return ESP_OK;
}

bool Axp2101::irqPending() const
{
    if (m_cfg.irq_io == GPIO_NUM_NC) {
        return false;
    }
    return gpio_get_level(m_cfg.irq_io) == 0;
}

esp_err_t Axp2101::readIrqStatus(uint8_t bank, uint8_t *value)
{
    if (bank >= 3) {
        return ESP_ERR_INVALID_ARG;
    }
    return readReg(static_cast<uint8_t>(REG_IRQ_STATUS0 + bank), value);
}

esp_err_t Axp2101::ackIrqStatus(uint8_t bank, uint8_t bits)
{
    if (bank >= 3) {
        return ESP_ERR_INVALID_ARG;
    }
    /* RW1C：把刚才读出的置位原样写回，新到达的中断位（写0）不会被误清 */
    return writeReg(static_cast<uint8_t>(REG_IRQ_STATUS0 + bank), bits);
}
