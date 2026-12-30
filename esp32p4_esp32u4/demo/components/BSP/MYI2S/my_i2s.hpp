#pragma once

#include <cstddef>
#include <cstdint>

#include "driver/i2s_std.h"
#include "driver/i2s_types.h"
#include "driver/gpio.h"
#include "esp_err.h"

/**
 * @brief I2S 标准模式总线配置（每个 MyI2s 对象管理一条独立通道）
 *
 * 本板分配：
 *   CS43131 TX：port=I2S_NUM_1, is_tx=true, BCLK=53, WS=52, DOUT=49, MCLK=NC（板上晶振供 MCLK）；
 *   ZTS6672 MIC RX：port=I2S_NUM_0, is_tx=false, BCLK/CLK=22, WS=20, DIN=21。
 */
struct I2sBusConfig {
    int port = I2S_NUM_0;                      /* I2S 控制器编号（I2S_NUM_0/1/2，业务层显式指定避免冲突） */
    bool is_tx = false;                        /* true=TX 通道，false=RX 通道 */
    gpio_num_t bclk_io = GPIO_NUM_NC;
    gpio_num_t ws_io = GPIO_NUM_NC;
    gpio_num_t dout_io = GPIO_NUM_NC;          /* TX 必填 */
    gpio_num_t din_io = GPIO_NUM_NC;           /* RX 必填 */
    gpio_num_t mclk_io = GPIO_NUM_NC;          /* NC 表示不输出/不接 MCLK */
    uint32_t sample_rate = 16000;
    i2s_data_bit_width_t slot_bits = I2S_DATA_BIT_WIDTH_32BIT;
    i2s_slot_mode_t slot_mode = I2S_SLOT_MODE_STEREO;
    bool msb_justified = false;                /* false=Philips I2S；true=MSB 左对齐 */
    uint32_t dma_desc_num = 4;
    uint32_t dma_frame_num = 256;
    bool auto_clear = true;
};

/**
 * @brief I2S 标准模式总线封装（句柄只在总线对象内部管理）
 */
class MyI2s {
public:
    explicit MyI2s(const I2sBusConfig &cfg = {});
    ~MyI2s();
    MyI2s(const MyI2s &) = delete;
    MyI2s &operator=(const MyI2s &) = delete;

    /* 创建并配置 I2S 标准模式通道（幂等；创建后默认关闭，需调 start() 启动） */
    esp_err_t init();
    esp_err_t start();
    esp_err_t stop();
    esp_err_t deinit();
    /* 改采样率（通道需处于停止或自动安全切换）：内部先 disable → reconfig → 保持原状态 */
    esp_err_t setSampleRate(uint32_t rate_hz);

    /* 读写交错样本（单位：帧；每帧样本数 = channels()），调用方 buffer 容量须对应足够 */
    esp_err_t readRaw(int32_t *samples, size_t max_frames, size_t *frames_read, uint32_t timeout_ms);
    esp_err_t writeRaw(const int32_t *samples, size_t frames, size_t *frames_written, uint32_t timeout_ms);

    bool initialized() const { return m_inited; }
    bool running() const { return m_running; }
    uint8_t channels() const { return (m_cfg.slot_mode == I2S_SLOT_MODE_STEREO) ? 2 : 1; }
    uint32_t sampleRate() const { return m_cfg.sample_rate; }
    i2s_chan_handle_t handle() const { return m_chan; }

private:
    I2sBusConfig m_cfg;
    i2s_chan_handle_t m_chan = nullptr;
    bool m_inited = false;
    bool m_running = false;
    static constexpr const char *TAG = "MYI2S";
};
