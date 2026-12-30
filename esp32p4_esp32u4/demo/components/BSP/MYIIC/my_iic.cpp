/*
 * I2C 总线驱动：使用 IDF6 新版 i2c_master，业务层注入引脚与速率
 */
#include "my_iic.hpp"

#include "esp_check.h"
#include "esp_log.h"

static constexpr const char *TAG = "MYIIC";

MyIic::MyIic(const I2cBusConfig &cfg) : m_cfg(cfg)
{
}

MyIic::~MyIic()
{
    /* 步骤 1: 释放总线句柄，挂载在其上的设备由设备驱动自行移除 */
    if (m_bus != nullptr) {
        i2c_del_master_bus(m_bus);
        m_bus = nullptr;
    }
}

esp_err_t MyIic::init()
{
    /* 步骤 1: 幂等检查 */
    if (m_bus != nullptr) {
        return ESP_OK;
    }

    /* 步骤 2: 校验板级必填项 */
    if (m_cfg.scl_io == GPIO_NUM_NC || m_cfg.sda_io == GPIO_NUM_NC) {
        ESP_LOGE(TAG, "SCL/SDA 未配置，业务层必须传入实际引脚");
        return ESP_ERR_INVALID_ARG;
    }

    /* 步骤 3: 创建总线 */
    i2c_master_bus_config_t bus_config = {};
    bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_config.i2c_port = m_cfg.port;
    bus_config.scl_io_num = m_cfg.scl_io;
    bus_config.sda_io_num = m_cfg.sda_io;
    bus_config.glitch_ignore_cnt = m_cfg.glitch_ignore_cnt;
    bus_config.flags.enable_internal_pullup = m_cfg.internal_pullup;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &m_bus));

    ESP_LOGI(TAG, "I2C%d 总线初始化完成 (SCL=%d, SDA=%d)", m_cfg.port, m_cfg.scl_io, m_cfg.sda_io);
    return ESP_OK;
}

esp_err_t MyIic::addDevice(uint16_t addr, i2c_master_dev_handle_t *out_dev, uint32_t scl_hz)
{
    if (m_bus == nullptr) {
        ESP_LOGE(TAG, "总线尚未初始化");
        return ESP_ERR_INVALID_STATE;
    }
    if (out_dev == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }

    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr;
    dev_cfg.scl_speed_hz = (scl_hz > 0) ? scl_hz : m_cfg.clk_hz;
    return i2c_master_bus_add_device(m_bus, &dev_cfg, out_dev);
}
