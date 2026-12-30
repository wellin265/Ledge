# MIC — ZTS6672 数字麦克风（标准 I2S）驱动

## 硬件连接

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| I2S_CLK | GPIO22 | ZTS6672 SCLK/BCLK（由 P4 I2S0 RX 主机输出） |
| I2S_WS | GPIO20 | ZTS6672 WS/LRCLK |
| I2S_DIN | GPIO21 | 麦克风数据输入（P4 DIN） |
| MIC VDD | AXP2101 ALDO3 = 3.3V | `Axp2101` 驱动确认开启后再初始化 |
| SELECT（声道选择） | 硬件绑定 | 接 GND 一般选左时隙、接 VDD 选右时隙；若实测取错声道改 `left_channel` |

本麦克风为 **标准 I2S 输出**（非 PDM），有效位在 32bit slot 高位，默认右移 16bit 取高 16bit 输出 `int16_t` PCM。
声道模式：驱动默认 `stereo_out=false`（单声道，按 `left_channel` 选一个时隙）；**本板 `PERIPH_DEMO` 显式设 `stereo_out=true`**，同时输出交错 L/R 以便统计确认 ZTS6672 的实际输出时隙。

> 原理图 `mic` 页画有**两颗 ZTS6672**（位号 `U4` 标“左声道”、位号 `U8` 标“右声道”，共享 I2S 三根信号线与 ALDO3，各自 SELECT 电阻配置声道）。当前测试板实板测得信号在左时隙 L、右时隙 R 全 0，说明右时隙对应麦克风在该测试板上未输出数据（装配/焊接/SELECT 状态待硬件确认），并非单麦芯片绑定在左时隙的结论。修复或确认右麦后可直接沿用 `stereo_out=true` 同时观察两路。

## 用法示例

```cpp
I2sBusConfig bcfg = {};
bcfg.port = I2S_NUM_0; bcfg.is_tx = false;
bcfg.bclk_io = GPIO_NUM_22; bcfg.ws_io = GPIO_NUM_20; bcfg.din_io = GPIO_NUM_21;
bcfg.sample_rate = 16000; bcfg.slot_bits = I2S_DATA_BIT_WIDTH_32BIT;
static MyI2s mic_bus(bcfg);
MicConfig mcfg = {}; mcfg.stereo_out = true; /* true 时交错输出 L,R */
static Mic mic(mic_bus, mcfg);
ESP_ERROR_CHECK(mic_bus.init());
ESP_ERROR_CHECK(mic.init()); /* 内部自动 start I2S RX */
/* 容量须 >= block_frames * (stereo_out ? 2 : 1) 个 int16，防止栈溢出 */
int16_t pcm[256 * 2] = {};
size_t frames = 0;
ESP_ERROR_CHECK(mic.readBlock(pcm, &frames, 100)); /* 返回后 frames 为帧数，交错样本数为 2*frames */
```

## 配置字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `block_frames` | `256` | 单次最大读取帧数（1~1024），缓冲在 `init()` 一次性分配 |
| `stereo_out` | `false` | false 单声道输出；true 交错 L/R 输出（仅当底层总线为立体声 slot） |
| `left_channel` | `true` | 单声道模式取左时隙还是右时隙 |
| `slot_shift_right` | `16` | 32bit 时隙右移位数（取高 16bit 为 PCM） |

## 方法

| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 分配原始缓冲并启动 I2S RX（幂等） |
| `esp_err_t readBlock(pcm, &frames, timeout_ms)` | 读取一块 PCM，`frames` 返回帧数 |
| `maxBlockFrames()` / `sampleRate()` / `inited()` | 查询配置与状态 |
