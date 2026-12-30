/*
 * QSPI 总线驱动：只负责 spi_bus_initialize / spi_bus_free
 * 面板 IO（设备）由 LCD 驱动在已初始化的总线上挂载，驱动内部不建总线
 * 硬件：3.48 寸 172x640 TFT 的 QSPI 四线数据，引脚由业务层传入
 */
#include "my_spi.hpp"

#include "esp_check.h"
#include "esp_log.h"

MySpi::MySpi(const SpiBusConfig &cfg) : m_cfg(cfg)
{
}

MySpi::~MySpi()
{
    /* 步骤 1: 析构时释放总线 */
    if (m_inited) {
        deinit();
    }
}

esp_err_t MySpi::init()
{
    /* 步骤 1: 幂等检查 */
    if (m_inited) {
        return ESP_OK;
    }

    /* 步骤 2: 校验板级必填项 */
    if (m_cfg.sclk_io == GPIO_NUM_NC || m_cfg.data0_io == GPIO_NUM_NC ||
        m_cfg.data1_io == GPIO_NUM_NC || m_cfg.data2_io == GPIO_NUM_NC ||
        m_cfg.data3_io == GPIO_NUM_NC) {
        ESP_LOGE(TAG, "QSPI CLK/D0~D3 未配置，业务层必须传入实际引脚");
        return ESP_ERR_INVALID_ARG;
    }
    if (m_cfg.max_transfer_bytes == 0) {
        ESP_LOGE(TAG, "max_transfer_bytes 未配置，无法保证刷屏缓冲可一次传输");
        return ESP_ERR_INVALID_ARG;
    }

    /* 步骤 3: 创建四线 SPI 总线（DMA 由驱动按运行时缓冲能力分配） */
    spi_bus_config_t bus_cfg = {};
    bus_cfg.sclk_io_num = m_cfg.sclk_io;
    bus_cfg.data0_io_num = m_cfg.data0_io;
    bus_cfg.data1_io_num = m_cfg.data1_io;
    bus_cfg.data2_io_num = m_cfg.data2_io;
    bus_cfg.data3_io_num = m_cfg.data3_io;
    bus_cfg.max_transfer_sz = m_cfg.max_transfer_bytes;
    ESP_ERROR_CHECK(spi_bus_initialize(m_cfg.host, &bus_cfg, m_cfg.dma_chan));
    m_inited = true;

    ESP_LOGI(TAG, "QSPI 总线初始化完成 (host=%d, CLK=%d, D0~D3=%d/%d/%d/%d, max_tx=%u)",
             static_cast<int>(m_cfg.host), static_cast<int>(m_cfg.sclk_io),
             static_cast<int>(m_cfg.data0_io), static_cast<int>(m_cfg.data1_io),
             static_cast<int>(m_cfg.data2_io), static_cast<int>(m_cfg.data3_io),
             static_cast<unsigned>(m_cfg.max_transfer_bytes));
    return ESP_OK;
}

esp_err_t MySpi::deinit()
{
    if (!m_inited) {
        return ESP_OK;
    }
    const esp_err_t ret = spi_bus_free(m_cfg.host);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "释放 QSPI 总线失败: %s", esp_err_to_name(ret));
        return ret;
    }
    m_inited = false;
    return ESP_OK;
}
