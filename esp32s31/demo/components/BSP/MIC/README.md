# MIC — 双 ZTS6672 数字麦克风

## 硬件连接

两只 ZTS6672 分别配置为左、右声道，DATA 并在 GPIO6，共用 BCLK=GPIO7、WS=GPIO5。I2S 主机为 ESP32-S31；采样率默认 16kHz。

## 用法示例

```cpp
static MyI2s g_i2s(makeI2sConfig());
static DualMic g_mic(g_i2s);
ESP_ERROR_CHECK(g_i2s.init());
ESP_ERROR_CHECK(g_mic.init());
int16_t pcm[256 * 2];
size_t frames = 0;
g_mic.readBlock(pcm, 256, &frames, 100);
```

## 配置字段

| 字段 | 默认值 | 说明 |
|---|---|---|
| `block_frames` | `256` | 单次最大读取帧数，1–256 |
| `swap_channels` | `false` | 如果逻辑左右与物理摆放相反，可软件交换 |

## 方法

| 方法 | 说明 |
|---|---|
| `esp_err_t init()` | 检查注入的 MyI2s 并进入就绪状态，幂等 |
| `esp_err_t readBlock(int16_t *, size_t, size_t *, uint32_t)` | 读交错 L/R 16bit PCM；输出 `L,R,L,R...` |
| `uint32_t sampleRate()` | 读取底层采样率 |
| `uint16_t maxBlockFrames()` | 获取最大块帧数 |

## 已知说明

- ZTS6672 为 24bit 数字 I2S 输出，本驱动取 32bit slot 的高 16bit 转为 PCM。
- 默认 Philips I2S；若实物为左对齐格式，可在 `MyI2s` 配置中设 `msb_justified=true`。
- 逻辑左右和实际物理位置方向需上机确认，可用 `swap_channels` 校准。
