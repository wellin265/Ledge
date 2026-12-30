/*
 * 双 ZTS6672 数字 MEMS 麦克风设备驱动
 * 硬件：两只麦克风用硬件 SELECT 分别占据左/右时隙，DATA 并接 MyI2s::DIN(GPIO6)。
 * 输入：I2S 32-bit slot，ZTS6672 24-bit 音频数据位于高位；输出取高 16bit 作为 PCM。
 * 注意：不把“逻辑左/右声道”直接当成屏幕方向，业务层可用 swap_channels 校准。
 */
#include "dual_mic.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "my_i2s.hpp"

DualMic::DualMic(MyI2s &i2s, const DualMicConfig &cfg) : m_i2s(i2s), m_cfg(cfg)
{
}

esp_err_t DualMic::init()
{
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_i2s.initialized(), ESP_ERR_INVALID_STATE, TAG, "I2S 总线尚未初始化");
    ESP_RETURN_ON_FALSE(m_cfg.block_frames > 0 && m_cfg.block_frames <= 256,
                        ESP_ERR_INVALID_ARG, TAG, "block_frames 必须在 1..256");
    m_inited = true;
    ESP_LOGI(TAG, "双 ZTS6672 就绪: %uHz, L/R 32bit slot → 16bit PCM%s",
             static_cast<unsigned>(m_i2s.sampleRate()), m_cfg.swap_channels ? ", 软件交换左右" : "");
    return ESP_OK;
}

uint32_t DualMic::sampleRate() const
{
    return m_i2s.sampleRate();
}

esp_err_t DualMic::readBlock(int16_t *stereo_int16, size_t frames, size_t *frames_read, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(m_inited, ESP_ERR_INVALID_STATE, TAG, "麦克风尚未初始化");
    ESP_RETURN_ON_FALSE(stereo_int16 != nullptr && frames > 0 && frames <= m_cfg.block_frames &&
                        frames_read != nullptr, ESP_ERR_INVALID_ARG, TAG, "参数非法");
    int32_t raw[256 * 2];
    size_t got = 0;
    const esp_err_t ret = m_i2s.readRaw(raw, frames, &got, timeout_ms);
    *frames_read = got;
    for (size_t i = 0; i < got; ++i) {
        int16_t left = static_cast<int16_t>(raw[i * 2] >> 16);
        int16_t right = static_cast<int16_t>(raw[i * 2 + 1] >> 16);
        if (m_cfg.swap_channels) {
            const int16_t tmp = left;
            left = right;
            right = tmp;
        }
        stereo_int16[i * 2] = left;
        stereo_int16[i * 2 + 1] = right;
    }
    return ret;
}
