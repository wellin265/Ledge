# MYSPI — QSPI 主机总线驱动

## 硬件连接
- QSPI 四线总线：CLK、D0~D3 由业务层在 `SpiBusConfig` 中传入，默认 `GPIO_NUM_NC`。
- 3.48 寸屏示例接线：CLK = GPIO12，D0~D3 = GPIO11 / GPIO13 / GPIO14 / GPIO9，host = `SPI2_HOST`。
- CS 属于面板 IO 配置，由 `Lcd` 驱动传入，不在总线配置中。

## 用法示例
```cpp
SpiBusConfig cfg;
cfg.sclk_io = GPIO_NUM_12;
cfg.data0_io = GPIO_NUM_11;
cfg.data1_io = GPIO_NUM_13;
cfg.data2_io = GPIO_NUM_14;
cfg.data3_io = GPIO_NUM_9;
cfg.max_transfer_bytes = 172 * 640 * sizeof(uint16_t); /* 整屏单次传输 220,160B */
static MySpi spi(cfg);
ESP_ERROR_CHECK(spi.init());
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `host` | `SPI2_HOST` | 使用的 SPI 主机 |
| `sclk_io` | `GPIO_NUM_NC` | 时钟线，业务层必填 |
| `data0_io` ~ `data3_io` | `GPIO_NUM_NC` | 四线数据，业务层必填 |
| `max_transfer_bytes` | 0 | 单次事务最大字节数，须不小于刷屏缓冲 |
| `dma_chan` | `SPI_DMA_CH_AUTO` | DMA 通道 |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 校验引脚并调用 `spi_bus_initialize`，幂等 |
| `esp_err_t deinit()` | 释放总线，幂等 |
| `spi_host_device_t host()` | 获取主机编号，供面板 IO 挂载 |
| `bool initialized()` | 总线是否已初始化 |
