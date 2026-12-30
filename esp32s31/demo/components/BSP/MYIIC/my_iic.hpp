#pragma once

#include <cstddef>
#include <cstdint>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "hal/gpio_types.h"

/**
 * @brief I2C 主总线配置，板级引脚默认 NC，由业务层传入
 *
 * 触摸、AXP2101、OV3660 SCCB 共用该总线。每个从设备可使用独立速率，
 * 因此 AXP2101 可保持 100kHz，而触摸仍使用 400kHz。
 */
struct I2cBusConfig {
    gpio_num_t scl_io = GPIO_NUM_NC;
    gpio_num_t sda_io = GPIO_NUM_NC;
    uint32_t clk_hz = 400 * 1000;  /* 兼容旧接口的设备默认速率 */
    i2c_port_num_t port = I2C_NUM_0;
    uint8_t glitch_ignore_cnt = 7;
    bool internal_pullup = true;
};

class MyIic;

/**
 * @brief 绑定到 MyIic 的从设备，提供带寄存器地址的读写并串行化总线访问
 */
class MyIicDevice {
public:
    MyIicDevice(MyIic &bus, i2c_master_dev_handle_t dev, uint32_t timeout_ms);
    ~MyIicDevice();
    MyIicDevice(const MyIicDevice &) = delete;
    MyIicDevice &operator=(const MyIicDevice &) = delete;

    esp_err_t writeReg(uint8_t reg, uint8_t value);
    esp_err_t writeRegs(uint8_t reg, const uint8_t *data, size_t len);
    esp_err_t readReg(uint8_t reg, uint8_t *value);
    esp_err_t readRegs(uint8_t reg, uint8_t *data, size_t len);
    esp_err_t transmit(const uint8_t *data, size_t len);
    esp_err_t transmitReceive(const uint8_t *tx, size_t tx_len, uint8_t *rx, size_t rx_len);

    i2c_master_dev_handle_t handle() const { return m_dev; }

private:
    MyIic &m_bus;
    i2c_master_dev_handle_t m_dev = nullptr;
    uint32_t m_timeout_ms = 50;
};

/**
 * @brief I2C 主总线封装；句柄与总线锁只在对象内部管理
 */
class MyIic {
public:
    explicit MyIic(const I2cBusConfig &cfg = {});
    ~MyIic();
    MyIic(const MyIic &) = delete;
    MyIic &operator=(const MyIic &) = delete;

    /* 幂等；启用内部上拉，失败返回对应 esp_err_t */
    esp_err_t init();
    /* 兼容旧接口：返回原始设备句柄，调用方负责删除 */
    esp_err_t addDevice(uint16_t addr, i2c_master_dev_handle_t *out_dev);
    /* 新接口：带独立速率/超时的寄存器设备，返回对象由调用方 delete */
    esp_err_t addDevice(uint8_t addr7, uint32_t scl_hz, MyIicDevice **out, uint32_t timeout_ms = 50);
    esp_err_t probe(uint8_t addr7, uint32_t timeout_ms = 20);
    esp_err_t reset();
    void lock();
    void unlock();

    i2c_master_bus_handle_t handle() const { return m_bus; }
    bool inited() const { return m_inited; }

private:
    I2cBusConfig m_cfg;
    i2c_master_bus_handle_t m_bus = nullptr;
    SemaphoreHandle_t m_lock = nullptr;
    bool m_inited = false;
};
