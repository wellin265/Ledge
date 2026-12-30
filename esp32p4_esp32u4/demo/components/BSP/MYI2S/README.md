# MYI2S — I2S 标准模式总线封装

## 硬件连接

引脚全部通过 `I2sBusConfig` 由业务层传入，驱动默认 `GPIO_NUM_NC`，不写死板级引脚。

- CS43131 TX 实例：`port=I2S_NUM_1`、`is_tx=true`、`BCLK=53, WS=52, DOUT=49`、`mclk_io=GPIO_NUM_NC`（CS43131 MCLK 由板上晶振提供）。
- ZTS6672 MIC RX 实例：`port=I2S_NUM_0`、`is_tx=false`、`BCLK=22, WS=20, DIN=21`、`mclk_io=GPIO_NUM_NC`。

## 用法示例

```cpp
I2sBusConfig cfg = {};
cfg.port = I2S_NUM_1; cfg.is_tx = true;
cfg.bclk_io = GPIO_NUM_53; cfg.ws_io = GPIO_NUM_52; cfg.dout_io = GPIO_NUM_49;
cfg.sample_rate = 48000;
static MyI2s i2s_tx(cfg);
ESP_ERROR_CHECK(i2s_tx.init());   /* 只配置不启动 */
ESP_ERROR_CHECK(i2s_tx.start());  /* 需要输出时钟时启动 */
```

## 配置字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `port` | `I2S_NUM_0` | I2S 控制器编号，业务层显式指定避免冲突 |
| `is_tx` | `false` | true 创建 TX 通道，false 创建 RX 通道 |
| `bclk_io/ws_io` | `GPIO_NUM_NC` | 位时钟与帧时钟脚（必填） |
| `dout_io` / `din_io` | `GPIO_NUM_NC` | TX 填 `dout_io`、RX 填 `din_io` |
| `mclk_io` | `GPIO_NUM_NC` | NC 表示不占用 MCLK 引脚 |
| `sample_rate` | `16000` | 采样率（8k~192kHz） |
| `slot_bits` / `slot_mode` | `32BIT` / `STEREO` | 时隙位宽与声道模式 |
| `msb_justified` | `false` | false=Philips I2S，true=MSB 左对齐 |
| `dma_desc_num` / `dma_frame_num` | `4` / `256` | DMA 描述符数与单描述符帧数 |

## 方法

| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` / `deinit()` | 创建并初始化标准模式通道（不启动）/ 释放通道（幂等） |
| `esp_err_t start()` / `stop()` | 使能 / 关闭通道时钟与 DMA（均幂等） |
| `esp_err_t setSampleRate(hz)` | 运行状态安全切换采样率并保持原启停状态 |
| `readRaw` / `writeRaw` | 按帧读写交错 32-bit 时隙数据，`channels()` 返回每帧样本数 |
| `handle()` / `running()` / `sampleRate()` | 只读状态查询 |
