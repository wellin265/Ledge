#pragma once

#include "driver/spi_master.h"
#include "esp_err.h"
#include "hal/gpio_types.h"

/**
 * @brief QSPI 总线配置，板级引脚默认 NC，由业务层传入
 */
struct SpiBusConfig {
    spi_host_device_t host = SPI2_HOST;         /* 使用的 SPI 主机 */
    gpio_num_t sclk_io = GPIO_NUM_NC;           /* 时钟线 */
    gpio_num_t data0_io = GPIO_NUM_NC;          /* 数据线 D0（单向时为 MOSI） */
    gpio_num_t data1_io = GPIO_NUM_NC;          /* 数据线 D1 */
    gpio_num_t data2_io = GPIO_NUM_NC;          /* 数据线 D2 */
    gpio_num_t data3_io = GPIO_NUM_NC;          /* 数据线 D3 */
    size_t max_transfer_bytes = 0;              /* 单次事务最大字节数，须不小于刷屏缓冲 */
    spi_dma_chan_t dma_chan = SPI_DMA_CH_AUTO;  /* DMA 通道 */
};

/**
 * @brief 自封装 QSPI 主机总线，底层总线只在对象内部创建与释放
 */
class MySpi {
public:
    explicit MySpi(const SpiBusConfig &cfg = {});
    ~MySpi();
    MySpi(const MySpi &) = delete;
    MySpi &operator=(const MySpi &) = delete;

    esp_err_t init();
    esp_err_t deinit();
    spi_host_device_t host() const { return m_cfg.host; }
    bool initialized() const { return m_inited; }

private:
    SpiBusConfig m_cfg;
    bool m_inited = false;
    static constexpr const char *TAG = "MYSPI";
};
