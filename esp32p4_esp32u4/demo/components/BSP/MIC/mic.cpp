/*
 * ZTS6672 标准 I2S 数字麦克风实现
 * 参考本地 s31 工程 MIC 驱动：ZTS6672 输出 24bit I2S 数据，32bit slot 中取高 16bit 转 int16 PCM。
 */
#include "mic.hpp"

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

Mic::Mic(MyI2s &i2s, const MicConfig &cfg) : m_i2s(i2s), m_cfg(cfg)
{
}

Mic::~Mic()
{
    if (m_raw_buf != nullptr) {
        heap_caps_free(m_raw_buf);
        m_raw_buf = nullptr;
    }
    m_inited = false;
}

esp_err_t Mic::init()
{
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_cfg.block_frames > 0 && m_cfg.block_frames <= 1024, ESP_ERR_INVALID_ARG, TAG,
                        "block_frames 需在 1~1024");
    ESP_RETURN_ON_FALSE(m_i2s.initialized(), ESP_ERR_INVALID_STATE, TAG, "MyI2s RX 总线尚未 init");

    const size_t samples_per_block = static_cast<size_t>(m_cfg.block_frames) * m_i2s.channels();
    m_raw_buf = static_cast<int32_t *>(heap_caps_malloc(samples_per_block * sizeof(int32_t),
                                                      MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL));
    ESP_RETURN_ON_FALSE(m_raw_buf != nullptr, ESP_ERR_NO_MEM, TAG, "MIC 原始缓冲分配失败");

    esp_err_t ret = m_i2s.start();
    if (ret != ESP_OK) {
        heap_caps_free(m_raw_buf);
        m_raw_buf = nullptr;
        return ret;
    }
    m_inited = true;
    ESP_LOGI(TAG, "ZTS6672 MIC 就绪: %uHz, %s 输出, 取 slot 高 16bit",
             static_cast<unsigned>(sampleRate()), m_cfg.stereo_out ? "立体声" : (m_cfg.left_channel ? "单声道(L)" : "单声道(R)"));
    return ESP_OK;
}

esp_err_t Mic::readBlock(int16_t *pcm, size_t *frames_read, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(m_inited && m_raw_buf != nullptr, ESP_ERR_INVALID_STATE, TAG, "MIC 未初始化");
    ESP_RETURN_ON_FALSE(pcm != nullptr && frames_read != nullptr, ESP_ERR_INVALID_ARG, TAG, "参数为空");

    size_t got_frames = 0;
    const esp_err_t ret = m_i2s.readRaw(m_raw_buf, m_cfg.block_frames, &got_frames, timeout_ms);
    if (ret != ESP_OK && got_frames == 0) {
        *frames_read = 0;
        return ret;
    }

    const uint8_t ch = m_i2s.channels();
    const uint8_t shift = m_cfg.slot_shift_right;
    if (m_cfg.stereo_out && ch == 2) {
        for (size_t i = 0; i < got_frames; ++i) {
            pcm[i * 2] = static_cast<int16_t>((static_cast<uint32_t>(m_raw_buf[i * 2]) >> shift) & 0xFFFFU);
            pcm[i * 2 + 1] = static_cast<int16_t>((static_cast<uint32_t>(m_raw_buf[i * 2 + 1]) >> shift) & 0xFFFFU);
        }
    } else {
        const uint8_t slot_idx = (ch == 2 && !m_cfg.left_channel) ? 1 : 0;
        for (size_t i = 0; i < got_frames; ++i) {
            const int32_t raw = m_raw_buf[i * ch + slot_idx];
            pcm[i] = static_cast<int16_t>((static_cast<uint32_t>(raw) >> shift) & 0xFFFFU);
        }
    }
    *frames_read = got_frames;
    return ESP_OK;
}
