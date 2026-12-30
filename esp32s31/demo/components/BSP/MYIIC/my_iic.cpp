/*
 * I2C 主总线驱动（IDF6 i2c_master）
 * 硬件：SDA=GPIO0 / SCL=GPIO1，与触摸、AXP2101、OV3660 SCCB 共用；
 *       驱动只管理总线，不写死板级引脚；各设备按需选择速率与超时。
 * 坑：AXP2101 只保证 100kHz；总线锁使用递归互斥量，允许外层 lock 包住多步事务。
 */
#include "my_iic.hpp"

#include "esp_check.h"
#include "esp_log.h"

static constexpr const char *TAG = "MYIIC";

MyIicDevice::MyIicDevice(MyIic &bus, i2c_master_dev_handle_t dev, uint32_t timeout_ms)
    : m_bus(bus), m_dev(dev), m_timeout_ms(timeout_ms)
{
}

MyIicDevice::~MyIicDevice()
{
    if (m_dev != nullptr) {
        m_bus.lock();
        (void)i2c_master_bus_rm_device(m_dev);
        m_bus.unlock();
        m_dev = nullptr;
    }
}

esp_err_t MyIicDevice::writeReg(uint8_t reg, uint8_t value)
{
    return writeRegs(reg, &value, 1);
}

esp_err_t MyIicDevice::writeRegs(uint8_t reg, const uint8_t *data, size_t len)
{
    if (data == nullptr || len == 0 || m_dev == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t buf[1 + 16];
    if (len + 1 > sizeof(buf)) {
        return ESP_ERR_INVALID_SIZE;
    }
    buf[0] = reg;
    for (size_t i = 0; i < len; ++i) {
        buf[1 + i] = data[i];
    }
    m_bus.lock();
    const esp_err_t err = i2c_master_transmit(m_dev, buf, len + 1, m_timeout_ms);
    m_bus.unlock();
    return err;
}

esp_err_t MyIicDevice::readReg(uint8_t reg, uint8_t *value)
{
    return readRegs(reg, value, 1);
}

esp_err_t MyIicDevice::readRegs(uint8_t reg, uint8_t *data, size_t len)
{
    if (data == nullptr || len == 0 || m_dev == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    m_bus.lock();
    const esp_err_t err = i2c_master_transmit_receive(m_dev, &reg, 1, data, len, m_timeout_ms);
    m_bus.unlock();
    return err;
}

esp_err_t MyIicDevice::transmit(const uint8_t *data, size_t len)
{
    if (data == nullptr || len == 0 || m_dev == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    m_bus.lock();
    const esp_err_t err = i2c_master_transmit(m_dev, data, len, m_timeout_ms);
    m_bus.unlock();
    return err;
}

esp_err_t MyIicDevice::transmitReceive(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_len)
{
    if (tx == nullptr || rx == nullptr || tx_len == 0 || rx_len == 0 || m_dev == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    m_bus.lock();
    const esp_err_t err = i2c_master_transmit_receive(m_dev, tx, tx_len, rx, rx_len, m_timeout_ms);
    m_bus.unlock();
    return err;
}

MyIic::MyIic(const I2cBusConfig &cfg) : m_cfg(cfg)
{
}

MyIic::~MyIic()
{
    if (m_bus != nullptr) {
        (void)i2c_del_master_bus(m_bus);
        m_bus = nullptr;
    }
    if (m_lock != nullptr) {
        vSemaphoreDelete(m_lock);
        m_lock = nullptr;
    }
}

esp_err_t MyIic::init()
{
    /* 步骤 1: 幂等与引脚校验 */
    if (m_inited) {
        return ESP_OK;
    }
    if (m_cfg.scl_io == GPIO_NUM_NC || m_cfg.sda_io == GPIO_NUM_NC) {
        ESP_LOGE(TAG, "SCL/SDA 未配置，业务层必须传入实际引脚");
        return ESP_ERR_INVALID_ARG;
    }
    if (m_lock == nullptr) {
        m_lock = xSemaphoreCreateRecursiveMutex();
        if (m_lock == nullptr) {
            return ESP_ERR_NO_MEM;
        }
    }

    /* 步骤 2: 创建主总线 */
    i2c_master_bus_config_t bus_cfg = {};
    bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_cfg.i2c_port = m_cfg.port;
    bus_cfg.scl_io_num = m_cfg.scl_io;
    bus_cfg.sda_io_num = m_cfg.sda_io;
    bus_cfg.glitch_ignore_cnt = m_cfg.glitch_ignore_cnt;
    bus_cfg.flags.enable_internal_pullup = m_cfg.internal_pullup;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &m_bus), TAG, "new master bus");

    m_inited = true;
    ESP_LOGI(TAG, "I2C%d 总线初始化完成 (SCL=%d, SDA=%d)", static_cast<int>(m_cfg.port),
             static_cast<int>(m_cfg.scl_io), static_cast<int>(m_cfg.sda_io));
    return ESP_OK;
}

esp_err_t MyIic::addDevice(uint16_t addr, i2c_master_dev_handle_t *out_dev)
{
    if (out_dev == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_FALSE(m_inited, ESP_ERR_INVALID_STATE, TAG, "总线尚未初始化");
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr;
    dev_cfg.scl_speed_hz = m_cfg.clk_hz;
    return i2c_master_bus_add_device(m_bus, &dev_cfg, out_dev);
}

esp_err_t MyIic::addDevice(uint8_t addr7, uint32_t scl_hz, MyIicDevice **out, uint32_t timeout_ms)
{
    if (out == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = nullptr;
    ESP_RETURN_ON_FALSE(m_inited, ESP_ERR_INVALID_STATE, TAG, "总线尚未初始化");

    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr7;
    dev_cfg.scl_speed_hz = scl_hz;
    i2c_master_dev_handle_t handle = nullptr;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(m_bus, &dev_cfg, &handle), TAG,
                        "添加 I2C 设备 0x%02X 失败", addr7);

    MyIicDevice *dev = new MyIicDevice(*this, handle, timeout_ms);
    if (dev == nullptr) {
        (void)i2c_master_bus_rm_device(handle);
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "设备 0x%02X 已添加 @%u Hz", addr7, static_cast<unsigned>(scl_hz));
    *out = dev;
    return ESP_OK;
}

esp_err_t MyIic::probe(uint8_t addr7, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(m_inited, ESP_ERR_INVALID_STATE, TAG, "总线尚未初始化");
    lock();
    const esp_err_t err = i2c_master_probe(m_bus, addr7, timeout_ms);
    unlock();
    return err;
}

esp_err_t MyIic::reset()
{
    ESP_RETURN_ON_FALSE(m_inited, ESP_ERR_INVALID_STATE, TAG, "总线尚未初始化");
    lock();
    const esp_err_t err = i2c_master_bus_reset(m_bus);
    unlock();
    return err;
}

void MyIic::lock()
{
    if (m_lock != nullptr) {
        xSemaphoreTakeRecursive(m_lock, portMAX_DELAY);
    }
}

void MyIic::unlock()
{
    if (m_lock != nullptr) {
        xSemaphoreGiveRecursive(m_lock);
    }
}
