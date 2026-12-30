#pragma once

#include <cstddef>
#include <cstdint>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_err.h"

/**
 * @brief I2S 标准接收总线配置
 *
 * 双 ZTS6672 共用 BCLK/WS，DATA 并在同一根线上，以左右时隙组成一帧立体声。
 * 引脚默认 NC，由业务层传入；典型值 BCLK=GPIO7、WS=GPIO5、DIN=GPIO6。
 */
struct I2sBusConfig {
    gpio_num_t bclk_io = GPIO_NUM_NC;
    gpio_num_t ws_io = GPIO_NUM_NC;
    gpio_num_t din_io = GPIO_NUM_NC;
    uint32_t sample_rate = 16000;
    bool msb_justified = false;          /* false=Philips I2S；true=MSB/左对齐 */
    uint32_t dma_desc_num = 4;
    uint32_t dma_frame_num = 256;
};

/**
 * @brief I2S RX 主机总线封装（32-bit slot、立体声）
 */
class MyI2s {
public:
    explicit MyI2s(const I2sBusConfig &cfg = {});
    ~MyI2s();
    MyI2s(const MyI2s &) = delete;
    MyI2s &operator=(const MyI2s &) = delete;

    esp_err_t init();
    esp_err_t deinit();
    esp_err_t readRaw(int32_t *samples, size_t frames, size_t *frames_read, uint32_t timeout_ms);
    bool initialized() const { return m_inited; }
    i2s_chan_handle_t handle() const { return m_rx; }
    uint32_t sampleRate() const { return m_cfg.sample_rate; }

private:
    I2sBusConfig m_cfg;
    i2s_chan_handle_t m_rx = nullptr;
    bool m_inited = false;
    static constexpr const char *TAG = "MYI2S";
};
