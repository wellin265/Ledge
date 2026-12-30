/*
 * AXP2101 电源管理精简驱动
 * 硬件：挂在触摸/摄像头共用的 I2C 总线上，7-bit 地址 0x34，仅保证 100kHz；
 *       ALDO4 输出接 microSD 卡 3.3V，BLDO2=2.8V、DLDO2=1.5V 接 OV3660；
 *       芯片中断脚经 GPIO45 输入，本测试不处理中断。
 *
 * 寄存器（AXP2101 Datasheet / XPowersLib）：
 *   IC_TYPE(0x03) = 0x4A；
 *   LDO ON/OFF0 (0x90): bit5=BLDO2, bit3=ALDO4；
 *   LDO ON/OFF1 (0x91): bit0=DLDO2；
 *   电压寄存器 [4:0]：0.5V + code*0.1V，保留 bit7:5；
 *     ALDO4=0x95（3.3V -> code 28）、BLDO2=0x97（2.8V -> code 23）、
 *     DLDO2=0x9A（1.5V -> code 10）。
 * 坑：上电初期读 ID 可能失败，需要总线复位并延时重试；写电源寄存器只改目标位，
 *     不能整字节覆盖其他 LDO 的状态。
 */
#include "axp2101.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static constexpr uint8_t REG_IC_TYPE = 0x03;
static constexpr uint8_t REG_LDO_ONOFF0 = 0x90;
static constexpr uint8_t REG_LDO_ONOFF1 = 0x91;
static constexpr uint8_t REG_ALDO4_VOLTAGE = 0x95;
static constexpr uint8_t REG_BLDO2_VOLTAGE = 0x97;
static constexpr uint8_t REG_DLDO2_VOLTAGE = 0x9A;
static constexpr uint8_t CHIP_ID_AXP2101 = 0x4A;
static constexpr uint8_t ALDO4_ENABLE_BIT = 3;
static constexpr uint8_t BLDO2_ENABLE_BIT = 5;
static constexpr uint8_t DLDO2_ENABLE_BIT = 0;
static constexpr uint16_t LDO_MIN_MV = 500;
static constexpr uint16_t ALDO4_BLDO2_MAX_MV = 3500;
static constexpr uint16_t DLDO2_MAX_MV = 3400;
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
        delete m_dev;
        m_dev = nullptr;
    }
    m_inited = false;
}

esp_err_t Axp2101::readReg(uint8_t reg, uint8_t *value)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    return m_dev->readReg(reg, value);
}

esp_err_t Axp2101::writeReg(uint8_t reg, uint8_t value)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    return m_dev->writeReg(reg, value);
}

esp_err_t Axp2101::init()
{
    /* 步骤 1: 幂等与总线检查 */
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_iic.inited(), ESP_ERR_INVALID_STATE, TAG, "I2C 总线尚未初始化");

    /* 步骤 2: 注册设备句柄 */
    if (m_dev == nullptr) {
        ESP_RETURN_ON_ERROR(m_iic.addDevice(m_cfg.addr, m_cfg.scl_hz, &m_dev, m_cfg.timeout_ms),
                            TAG, "添加 AXP2101 失败");
    }

    /* 步骤 3: 校验芯片 ID，上电初期允许总线复位重试 */
    uint8_t chip_id = 0;
    esp_err_t err = ESP_FAIL;
    for (uint8_t i = 0; i < m_cfg.id_retries; ++i) {
        err = readReg(REG_IC_TYPE, &chip_id);
        if (err == ESP_OK) {
            break;
        }
        ESP_LOGW(TAG, "读芯片 ID 重试 %u/%u: %s", static_cast<unsigned>(i + 1),
                 static_cast<unsigned>(m_cfg.id_retries), esp_err_to_name(err));
        (void)m_iic.reset();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    ESP_RETURN_ON_ERROR(err, TAG, "读 AXP2101 芯片 ID 失败");
    if (chip_id != CHIP_ID_AXP2101) {
        ESP_LOGE(TAG, "芯片 ID=0x%02X，期望 0x%02X", chip_id, CHIP_ID_AXP2101);
        return ESP_ERR_NOT_FOUND;
    }
    m_chip_id = chip_id;

    /* 步骤 4: 打开外设电源轨：microSD ALDO4 + OV3660 BLDO2/DLDO2 */
    ESP_RETURN_ON_ERROR(enableAldo4(m_cfg.aldo4_mv), TAG, "打开 ALDO4 失败");
    esp_err_t rail_err = enableBldo2(m_cfg.bldo2_mv);
    if (rail_err != ESP_OK) {
        ESP_LOGW(TAG, "BLDO2 配置失败，继续启动: %s", esp_err_to_name(rail_err));
    }
    rail_err = enableDldo2(m_cfg.dldo2_mv);
    if (rail_err != ESP_OK) {
        ESP_LOGW(TAG, "DLDO2 配置失败，继续启动: %s", esp_err_to_name(rail_err));
    }
    m_inited = true;
    ESP_LOGI(TAG, "AXP2101 就绪 (IC=0x%02X, ALDO4=%umV)", m_chip_id,
             static_cast<unsigned>(m_cfg.aldo4_mv));
    return ESP_OK;
}

esp_err_t Axp2101::enableLdo(uint8_t onoff_reg, uint8_t enable_bit, uint8_t voltage_reg,
                             uint16_t mv, uint16_t min_mv, uint16_t max_mv, const char *name)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    ESP_RETURN_ON_FALSE(mv >= min_mv && mv <= max_mv && ((mv - min_mv) % LDO_STEP_MV) == 0,
                        ESP_ERR_INVALID_ARG, TAG, "%s 电压非法: %umV", name, static_cast<unsigned>(mv));

    /* 步骤 1: 先写电压码，保留寄存器高位 */
    const uint8_t code = static_cast<uint8_t>((mv - min_mv) / LDO_STEP_MV);
    uint8_t voltage = 0;
    ESP_RETURN_ON_ERROR(readReg(voltage_reg, &voltage), TAG, "%s 读电压", name);
    voltage = static_cast<uint8_t>((voltage & 0xE0U) | (code & 0x1FU));
    ESP_RETURN_ON_ERROR(writeReg(voltage_reg, voltage), TAG, "%s 写电压", name);
    ESP_RETURN_ON_ERROR(readReg(voltage_reg, &voltage), TAG, "%s 回读电压", name);
    if ((voltage & 0x1FU) != code) {
        ESP_LOGE(TAG, "%s 电压回读不匹配: 0x%02X", name, voltage);
        return ESP_ERR_INVALID_RESPONSE;
    }

    /* 步骤 2: 只置位目标使能位，保留同寄存器其他 LDO 状态 */
    uint8_t onoff = 0;
    ESP_RETURN_ON_ERROR(readReg(onoff_reg, &onoff), TAG, "%s 读使能", name);
    onoff = static_cast<uint8_t>(onoff | (1U << enable_bit));
    ESP_RETURN_ON_ERROR(writeReg(onoff_reg, onoff), TAG, "%s 使能", name);
    ESP_RETURN_ON_ERROR(readReg(onoff_reg, &onoff), TAG, "%s 回读使能", name);
    if ((onoff & (1U << enable_bit)) == 0) {
        ESP_LOGE(TAG, "%s 使能回读失败: 0x%02X", name, onoff);
        return ESP_ERR_INVALID_RESPONSE;
    }
    ESP_LOGI(TAG, "%s 已打开: %umV, REG 0x%02X=0x%02X", name,
             static_cast<unsigned>(mv), onoff_reg, onoff);
    return ESP_OK;
}

esp_err_t Axp2101::enableAldo4(uint16_t mv)
{
    return enableLdo(REG_LDO_ONOFF0, ALDO4_ENABLE_BIT, REG_ALDO4_VOLTAGE,
                     mv, LDO_MIN_MV, ALDO4_BLDO2_MAX_MV, "ALDO4");
}

esp_err_t Axp2101::enableBldo2(uint16_t mv)
{
    return enableLdo(REG_LDO_ONOFF0, BLDO2_ENABLE_BIT, REG_BLDO2_VOLTAGE,
                     mv, LDO_MIN_MV, ALDO4_BLDO2_MAX_MV, "BLDO2");
}

esp_err_t Axp2101::enableDldo2(uint16_t mv)
{
    return enableLdo(REG_LDO_ONOFF1, DLDO2_ENABLE_BIT, REG_DLDO2_VOLTAGE,
                     mv, LDO_MIN_MV, DLDO2_MAX_MV, "DLDO2");
}

esp_err_t Axp2101::setAldo4Enabled(bool enable)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    uint8_t onoff = 0;
    ESP_RETURN_ON_ERROR(readReg(REG_LDO_ONOFF0, &onoff), TAG, "读 LDO 使能");
    if (enable) {
        onoff = static_cast<uint8_t>(onoff | (1U << ALDO4_ENABLE_BIT));
    } else {
        onoff = static_cast<uint8_t>(onoff & ~(1U << ALDO4_ENABLE_BIT));
    }
    return writeReg(REG_LDO_ONOFF0, onoff);
}

esp_err_t Axp2101::readAldo4(bool *enabled, uint16_t *mv)
{
    ESP_RETURN_ON_FALSE(m_dev != nullptr, ESP_ERR_INVALID_STATE, TAG, "设备未注册");
    ESP_RETURN_ON_FALSE(enabled != nullptr && mv != nullptr, ESP_ERR_INVALID_ARG, TAG, "空指针");
    uint8_t onoff = 0;
    uint8_t voltage = 0;
    ESP_RETURN_ON_ERROR(readReg(REG_LDO_ONOFF0, &onoff), TAG, "读 LDO 使能");
    ESP_RETURN_ON_ERROR(readReg(REG_ALDO4_VOLTAGE, &voltage), TAG, "读 ALDO4 电压");
    *enabled = (onoff & (1U << ALDO4_ENABLE_BIT)) != 0;
    *mv = static_cast<uint16_t>(LDO_MIN_MV + (voltage & 0x1FU) * LDO_STEP_MV);
    return ESP_OK;
}
