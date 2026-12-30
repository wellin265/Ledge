#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "hal/gpio_types.h"

/**
 * @brief I2C 总线配置，板级引脚默认 NC，由业务层传入
 */
struct I2cBusConfig {
    gpio_num_t scl_io = GPIO_NUM_NC;
    gpio_num_t sda_io = GPIO_NUM_NC;
    uint32_t clk_hz = 400 * 1000;
    i2c_port_num_t port = I2C_NUM_0;
    uint8_t glitch_ignore_cnt = 7;
    bool internal_pullup = true;
};

/**
 * @brief 自封装 I2C 主总线，总线句柄只在总线对象内部管理
 */
class MyIic {
public:
    explicit MyIic(const I2cBusConfig &cfg = {});
    ~MyIic();
    MyIic(const MyIic &) = delete;
    MyIic &operator=(const MyIic &) = delete;

    esp_err_t init();
    /* scl_hz=0 时使用总线默认速率；不同速率器件可挂在同一条总线上 */
    esp_err_t addDevice(uint16_t addr, i2c_master_dev_handle_t *out_dev, uint32_t scl_hz = 0);
    bool inited() const { return m_bus != nullptr; }
    i2c_master_bus_handle_t handle() const { return m_bus; }

private:
    I2cBusConfig m_cfg;
    i2c_master_bus_handle_t m_bus = nullptr;
};
