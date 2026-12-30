/*
 * I2S RX 总线驱动（ESP-IDF 6 标准模式）
 * 硬件：双 ZTS6672 DATA 并联，BCLK=GPIO7、WS=GPIO5、DIN=GPIO6；ESP32-S31 作主机。
 * 参数：16kHz、32-bit slot、立体声 Philips I2S（可配置为 MSB 对齐），不启用 MCLK。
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
    /* 步骤 1: 幂等与引脚、参数校验 */
    if (m_inited) {
        return ESP_OK;
    }
    if (m_cfg.bclk_io == GPIO_NUM_NC || m_cfg.ws_io == GPIO_NUM_NC || m_cfg.din_io == GPIO_NUM_NC) {
        ESP_LOGE(TAG, "I2S BCLK/WS/DIN 未配置，业务层必须传入实际引脚");
        return ESP_ERR_INVALID_ARG;
    }
    if (m_cfg.sample_rate < 8000 || m_cfg.sample_rate > 192000 ||
        m_cfg.dma_desc_num < 2 || m_cfg.dma_frame_num < 32) {
        ESP_LOGE(TAG, "I2S 采样率或 DMA 参数非法");
        return ESP_ERR_INVALID_ARG;
    }

    /* 步骤 2: 分配仅 RX 通道 */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = m_cfg.dma_desc_num;
    chan_cfg.dma_frame_num = m_cfg.dma_frame_num;
    chan_cfg.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, nullptr, &m_rx), TAG, "创建 I2S RX 通道失败");

    /* 步骤 3: 标准模式、32bit 立体声 slot；ZTS6672 数据由高位移入 */
    i2s_std_config_t std_cfg = {};
    if (m_cfg.msb_justified) {
        std_cfg.slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    } else {
        std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    }
    std_cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(m_cfg.sample_rate);
    std_cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    std_cfg.gpio_cfg.bclk = m_cfg.bclk_io;
    std_cfg.gpio_cfg.ws = m_cfg.ws_io;
    std_cfg.gpio_cfg.dout = I2S_GPIO_UNUSED;
    std_cfg.gpio_cfg.din = m_cfg.din_io;
    std_cfg.gpio_cfg.invert_flags.mclk_inv = false;
    std_cfg.gpio_cfg.invert_flags.bclk_inv = false;
    std_cfg.gpio_cfg.invert_flags.ws_inv = false;

    esp_err_t ret = i2s_channel_init_std_mode(m_rx, &std_cfg);
    if (ret != ESP_OK) {
        (void)i2s_del_channel(m_rx);
        m_rx = nullptr;
        ESP_LOGE(TAG, "初始化 I2S 标准模式失败: %s", esp_err_to_name(ret));
        return ret;
    }

    /* 步骤 4: 启动接收 */
    ret = i2s_channel_enable(m_rx);
    if (ret != ESP_OK) {
        (void)i2s_del_channel(m_rx);
        m_rx = nullptr;
        ESP_LOGE(TAG, "启动 I2S RX 失败: %s", esp_err_to_name(ret));
        return ret;
    }
    m_inited = true;
    ESP_LOGI(TAG, "I2S RX 就绪: %uHz, 32bit stereo, %s, BCLK=%d WS=%d DIN=%d",
             static_cast<unsigned>(m_cfg.sample_rate), m_cfg.msb_justified ? "MSB" : "Philips",
             static_cast<int>(m_cfg.bclk_io), static_cast<int>(m_cfg.ws_io), static_cast<int>(m_cfg.din_io));
    return ESP_OK;
}

esp_err_t MyI2s::deinit()
{
    if (!m_inited || m_rx == nullptr) {
        return ESP_OK;
    }
    (void)i2s_channel_disable(m_rx);
    const esp_err_t ret = i2s_del_channel(m_rx);
    m_rx = nullptr;
    m_inited = false;
    return ret;
}

esp_err_t MyI2s::readRaw(int32_t *samples, size_t frames, size_t *frames_read, uint32_t timeout_ms)
{
    ESP_RETURN_ON_FALSE(m_inited && m_rx != nullptr, ESP_ERR_INVALID_STATE, TAG, "I2S 尚未初始化");
    ESP_RETURN_ON_FALSE(samples != nullptr && frames > 0 && frames_read != nullptr, ESP_ERR_INVALID_ARG, TAG, "参数非法");
    *frames_read = 0;
    const size_t bytes = frames * 2U * sizeof(int32_t);
    size_t got = 0;
    const esp_err_t ret = i2s_channel_read(m_rx, samples, bytes, &got, timeout_ms);
    *frames_read = got / (2U * sizeof(int32_t));
    return ret;
}
