# MYI2S — I2S 标准接收总线

## 硬件连接

双 ZTS6672 的 DATA 并在同一根线上，共用 BCLK/WS：`BCLK=GPIO7`、`WS=GPIO5`、`DIN=GPIO6`；ESP32-S31 作为 I2S 主机提供时钟。MCLK 不使用。

## 用法示例

```cpp
I2sBusConfig cfg;
cfg.bclk_io = GPIO_NUM_7;
cfg.ws_io = GPIO_NUM_5;
cfg.din_io = GPIO_NUM_6;
static MyI2s i2s(cfg);
ESP_ERROR_CHECK(i2s.init());
```

## 配置字段

| 字段 | 默认值 | 说明 |
|---|---|---|
| `bclk_io` / `ws_io` / `din_io` | `GPIO_NUM_NC` | 业务层必填 |
| `sample_rate` | `16000` | 8k–192k |
| `msb_justified` | `false` | false=Philips I2S，true=MSB/左对齐 |
| `dma_desc_num` | `4` | DMA 描述符数 |
| `dma_frame_num` | `256` | 每块帧数（每帧 L+R） |

## 方法

| 方法 | 说明 |
|---|---|
| `esp_err_t init()` | 创建并启动 RX 通道，幂等 |
| `esp_err_t deinit()` | 停止并释放通道 |
| `esp_err_t readRaw(int32_t *samples, size_t frames, size_t *frames_read, uint32_t timeout_ms)` | 读取交错的 L/R 32bit 原始样本 |
