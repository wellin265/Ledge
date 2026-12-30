#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "my_i2s.hpp"

/**
 * @brief ZTS6672 数字麦克风配置（标准 I2S 输出，24bit 有效数据位于 32bit slot 高位）
 */
struct MicConfig {
    uint16_t block_frames = 256;    /* 单次 readBlock 读取的最大帧数（1~1024） */
    bool stereo_out = false;        /* false=单声道输出；true=交错 L,R 输出（帧数仍为 frames_read） */
    bool left_channel = true;       /* 单声道模式下选用左时隙(true)还是右时隙(false)，取决于 MIC SELECT 接电平 */
    uint8_t slot_shift_right = 16;  /* 32bit slot 右移位数，16 表示取高 16bit 转成 int16 PCM */
};

/**
 * @brief 数字麦克风设备驱动（PCM 格式整理，I2S RX 通道由 MyI2s 总线对象提供）
 */
class Mic {
public:
    explicit Mic(MyI2s &i2s, const MicConfig &cfg = {});
    ~Mic();
    Mic(const Mic &) = delete;
    Mic &operator=(const Mic &) = delete;

    /* 幂等：分配内部原始时隙缓冲并启动 RX 通道 */
    esp_err_t init();
    /* 读取 PCM：mono 输出长度 *frames_read；stereo_out 交错输出 2*(*frames_read) 个 int16 */
    esp_err_t readBlock(int16_t *pcm, size_t *frames_read, uint32_t timeout_ms);

    bool inited() const { return m_inited; }
    uint16_t maxBlockFrames() const { return m_cfg.block_frames; }
    uint32_t sampleRate() const { return m_i2s.sampleRate(); }

private:
    MyI2s &m_i2s;
    MicConfig m_cfg;
    int32_t *m_raw_buf = nullptr;
    bool m_inited = false;
    static constexpr const char *TAG = "MIC";
};
