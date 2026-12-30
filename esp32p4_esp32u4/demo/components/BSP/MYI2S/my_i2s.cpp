/*
 * I2S 标准模式总线封装（ESP-IDF 6.1 新版 i2s_std 驱动）
 * 一个 MyI2s 对象只管理一个 TX 或一个 RX 通道，避免半双工句柄混用。
 */
#include "my_i2s.hpp"

#include "esp_check.h"
#include "esp_log.h"

MyI2s::MyI2s(const I2sBusConfig &cfg) : m_cfg(cfg)
{
}

MyI2s::~MyI2s()
{
    (void)deinit();
}

esp_err_t MyI2s::init()
{
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_cfg.bclk_io != GPIO_NUM_NC && m_cfg.ws_io != GPIO_NUM_NC, ESP_ERR_INVALID_ARG,
                        TAG, "BCLK/WS 引脚未配置");
    if (m_cfg.is_tx) {
        ESP_RETURN_ON_FALSE(m_cfg.dout_io != GPIO_NUM_NC, ESP_ERR_INVALID_ARG, TAG, "TX 通道未配置 dout_io");
    } else {
        ESP_RETURN_ON_FALSE(m_cfg.din_io != GPIO_NUM_NC, ESP_ERR_INVALID_ARG, TAG, "RX 通道未配置 din_io");
    }
    ESP_RETURN_ON_FALSE(m_cfg.sample_rate >= 8000 && m_cfg.sample_rate <= 192000,
                        ESP_ERR_INVALID_ARG, TAG, "采样率非法");

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(m_cfg.port, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = m_cfg.dma_desc_num;
    chan_cfg.dma_frame_num = m_cfg.dma_frame_num;
    chan_cfg.auto_clear = m_cfg.auto_clear;

    if (m_cfg.is_tx) {
        ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, &m_chan, nullptr), TAG, "创建 I2S TX 通道失败");
    } else {
        ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, nullptr, &m_chan), TAG, "创建 I2S RX 通道失败");
    }

    i2s_std_config_t std_cfg = {};
    if (m_cfg.msb_justified) {
        std_cfg.slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(m_cfg.slot_bits, m_cfg.slot_mode);
    } else {
        std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(m_cfg.slot_bits, m_cfg.slot_mode);
    }
    std_cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(m_cfg.sample_rate);
    std_cfg.gpio_cfg.mclk = (m_cfg.mclk_io != GPIO_NUM_NC) ? m_cfg.mclk_io : I2S_GPIO_UNUSED;
    std_cfg.gpio_cfg.bclk = m_cfg.bclk_io;
    std_cfg.gpio_cfg.ws = m_cfg.ws_io;
    std_cfg.gpio_cfg.dout = m_cfg.is_tx ? m_cfg.dout_io : I2S_GPIO_UNUSED;
    std_cfg.gpio_cfg.din = m_cfg.is_tx ? I2S_GPIO_UNUSED : m_cfg.din_io;

    esp_err_t ret = i2s_channel_init_std_mode(m_chan, &std_cfg);
    if (ret != ESP_OK) {
        (void)i2s_del_channel(m_chan);
        m_chan = nullptr;
        ESP_LOGE(TAG, "i2s_channel_init_std_mode 失败: %s", esp_err_to_name(ret));
        return ret;
    }
    m_inited = true;
    ESP_LOGI(TAG, "I2S%d %s 通道配置完成: %uHz, slot=%dbit, %s, BCLK=%d WS=%d %s=%d MCLK=%d",
             static_cast<int>(m_cfg.port), m_cfg.is_tx ? "TX" : "RX",
             static_cast<unsigned>(m_cfg.sample_rate), static_cast<int>(m_cfg.slot_bits),
             m_cfg.msb_justified ? "MSB" : "Philips",
             static_cast<int>(m_cfg.bclk_io), static_cast<int>(m_cfg.ws_io),
             m_cfg.is_tx ? "DOUT" : "DIN",
             static_cast<int>(m_cfg.is_tx ? m_cfg.dout_io : m_cfg.din_io),
             static_cast<int>(m_cfg.mclk_io));
    return ESP_OK;
}

esp_err_t MyI2s::start()
{
    ESP_RETURN_ON_FALSE(m_inited && m_chan != nullptr, ESP_ERR_INVALID_STATE, TAG, "通道尚未 init");
    if (m_running) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(i2s_channel_enable(m_chan), TAG, "i2s_channel_enable 失败");
    m_running = true;
    return ESP_OK;
}

esp_err_t MyI2s::stop()
{
    if (!m_inited || m_chan == nullptr || !m_running) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(i2s_channel_disable(m_chan), TAG, "i2s_channel_disable 失败");
    m_running = false;
    return ESP_OK;
}

esp_err_t MyI2s::setSampleRate(uint32_t rate_hz)
{
    ESP_RETURN_ON_FALSE(m_inited && m_chan != nullptr, ESP_ERR_INVALID_STATE, TAG, "通道尚未 init");
    if (m_cfg.sample_rate == rate_hz) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(rate_hz >= 8000 && rate_hz <= 192000, ESP_ERR_INVALID_ARG, TAG, "采样率非法");

    const bool was_running = m_running;
    if (was_running) {
        ESP_RETURN_ON_ERROR(i2s_channel_disable(m_chan), TAG, "改采样率前 disable 失败");
        m_running = false;
    }
    i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate_hz);
    esp_err_t ret = i2s_channel_reconfig_std_clock(m_chan, &clk_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "reconfig_std_clock 失败: %s", esp_err_to_name(ret));
        return ret;
    }
    m_cfg.sample_rate = rate_hz;
    if (was_running) {
        ESP_RETURN_ON_ERROR(i2s_channel_enable(m_chan), TAG, "改采样率后 enable 失败");
        m_running = true;
    }
    return ESP_OK;
}

esp_err_t MyI2s::readRaw(int32_t *samples, size_t max_frames, size_t *frames_read, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(m_inited && m_chan != nullptr && !m_cfg.is_tx, ESP_ERR_INVALID_STATE, TAG, "非 RX 或未初始化");
    ESP_RETURN_ON_FALSE(samples != nullptr && frames_read != nullptr && max_frames > 0,
                        ESP_ERR_INVALID_ARG, TAG, "参数非法");
    *frames_read = 0;
    size_t bytes_read = 0;
    const size_t bytes_want = max_frames * static_cast<size_t>(channels()) * sizeof(int32_t);
    const esp_err_t ret = i2s_channel_read(m_chan, samples, bytes_want, &bytes_read, timeout_ms);
    *frames_read = bytes_read / (static_cast<size_t>(channels()) * sizeof(int32_t));
    return ret;
}

esp_err_t MyI2s::writeRaw(const int32_t *samples, size_t frames, size_t *frames_written, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(m_inited && m_chan != nullptr && m_cfg.is_tx, ESP_ERR_INVALID_STATE, TAG, "非 TX 或未初始化");
    ESP_RETURN_ON_FALSE(samples != nullptr && frames_written != nullptr && frames > 0,
                        ESP_ERR_INVALID_ARG, TAG, "参数非法");
    *frames_written = 0;
    size_t bytes_written = 0;
    const size_t bytes_want = frames * static_cast<size_t>(channels()) * sizeof(int32_t);
    const esp_err_t ret = i2s_channel_write(m_chan, samples, bytes_want, &bytes_written, timeout_ms);
    *frames_written = bytes_written / (static_cast<size_t>(channels()) * sizeof(int32_t));
    return ret;
}

esp_err_t MyI2s::deinit()
{
    if (!m_inited || m_chan == nullptr) {
        return ESP_OK;
    }
    if (m_running) {
        (void)i2s_channel_disable(m_chan);
        m_running = false;
    }
    const esp_err_t ret = i2s_del_channel(m_chan);
    m_chan = nullptr;
    m_inited = false;
    return ret;
}
