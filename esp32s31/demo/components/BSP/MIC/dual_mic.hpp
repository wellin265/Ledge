#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"

class MyI2s;

/**
 * @brief 双 ZTS6672 数字麦克风配置
 *
 * 两只麦克风硬件分别选择 L/R 时隙，共用 I2S DATA；本类只做 PCM 格式整理。
 */
struct DualMicConfig {
    uint16_t block_frames = 256;     /* 单次读取的最大帧数，1..256 */
    bool swap_channels = false;      /* 若左右与物理位置相反可软件交换 */
};

/**
 * @brief 双路数字麦克风设备，注入已初始化的 MyI2s RX 总线
 */
class DualMic {
public:
    explicit DualMic(MyI2s &i2s, const DualMicConfig &cfg = {});
    ~DualMic() = default;
    DualMic(const DualMic &) = delete;
    DualMic &operator=(const DualMic &) = delete;

    esp_err_t init();
    /* 读一块交错立体声 int16 PCM（out[2*i]=L，out[2*i+1]=R）；容量至少 frames*2 */
    esp_err_t readBlock(int16_t *stereo_int16, size_t frames, size_t *frames_read, uint32_t timeout_ms);
    bool initialized() const { return m_inited; }
    uint32_t sampleRate() const;
    uint16_t maxBlockFrames() const { return m_cfg.block_frames; }

private:
    MyI2s &m_i2s;
    DualMicConfig m_cfg;
    bool m_inited = false;
    static constexpr const char *TAG = "MIC";
};
