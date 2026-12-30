# CS43131 — Cirrus Logic DAC 驱动（晶振 MCLK + ASP slave）

## 硬件连接

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| DAC_RST_1V8 | GPIO54 | 硬复位，低有效，驱动配置输出 |
| AUDIO_SCL_1V8 / AUDIO_SDA_1V8 | GPIO50 / GPIO51 | 独立音频 I2C（`MyIic` 注入，默认 100kHz），7-bit 地址 `0x30~0x33` 自适应探测 |
| DAC_BCK_1V8 / DAC_LRCK_1V8 / DAC_SDIN_1V8 | GPIO53 / GPIO52 / GPIO49 | ASP 音频串口，CS43131 默认作 **slave**（`0x40018=0x0C`），BCLK/LRCK 由 P4 I2S TX 输出 |
| MCLK（XTI/MCLK 与 XTO） | 板上晶振 `X5`（丝印 **24.576MHz**） | 支持 `22579200` 或 `24576000` Hz（须与 `xtal_bias_reg` 匹配）；本板默认 24.576MHz 配 **48kHz** 采样率；**不占用 P4 MCLK 引脚** |
| HP_DETECT（pin 22） | 耳机座 `PJ-381A-5A` 经 R44(0Ω) | 本板耳机座机械开关使**未插耳机时该脚为低电平**，因此必须 `hp_detect_invert=true` |
| 供电 | AXP2101 ALDO1=1.8V（`DAC_1V8`）+ `ESP_LDO_V04=1.8V`（`VDDIO_6`） | 调用前必须先使能 `ESP_LDO_V04` 并确认 ALDO1；原理图 audio 页另有 `TPS7A2033PDBVR` 稳压出的 `3V3_DAC` 网络供模拟部分，复刻时按原理图核对 `VA/VD/VP/VL` 网络名 |

## 关键设计（参考本地手册 DS1155F2 与已验证工程）

1. **I2C 帧格式**：`MAP[23:16], MAP[15:8], MAP[7:0], control=0x00`（写 5 字节，读先发 4 字节再收 1 字节），**不能**用单字节寄存器地址。
2. **晶振启动流程**：`init()` 写 `0x20052` 晶振偏流（`xtal_bias_reg`）→ 清 `0x20000` bit3 `PDN_XTAL` → 轮询 `0xF0000` 的 `XTAL_READY_INT(bit4)`（同时检测 `XTAL_ERROR_INT(bit3)`，最长 `tXTAL_pup` 6.5ms，默认超时 20ms）→ 写 `0x10006` 切 `MCLK_SRC_SEL=00` 直接 XTAL → 延时 >150µs。
3. **采样率与晶振匹配（已支持芯片内置小数 PLL）**：支持 `32/44.1/48/88.2/96/176.4/192kHz` 七档（`Cs43131::isSampleRateSupported()`）。32/48k 家族要求 `mclk_freq_hz=24576000` 直用 XTAL；44.1k 家族在 `mclk_freq_hz=22579200` 时直接 XTAL（原行为不变），在本板 **24.576MHz 晶振** 下则自动调用内部小数分频 PLL（DS1155F2 Table 4-4：PREDIV=8、OUT_DIV=10、DIV_INT=0x49、FRAC=0x800000、CAL_RATIO=118）合成 **22.5792MHz PLL_OUT**，就绪后写 `0x10006=0x05`（`MCLK_SRC_SEL=01`、`MCLK_INT=1`）切到 PLL，切换回 32/48k 或 `stop()` 时在 RCO/直晶振时钟下安全停 PLL。
4. `prepare()` 切 RCO 过渡改参数，完成后**只清 `PDN_ASP`（不动 `PDN_XTAL` 位）**再给接口上电，最后切回 XTAL 时钟。
5. `stop()` 按手册软静音 → 关 `PDN_HP` → 等 `PDN_DONE` → 关 `PDN_ASP` → 切 RCO，保留晶振振荡供下次快速启动。
6. 若实际为有源晶振/数字时钟直送 `XTI` 单脚（无 XTO 回路），把 `xtal_is_crystal=false`，驱动不会清 `PDN_XTAL`。

## 用法示例

本板参考接线（完整流程同 `main/APP/PERIPH_DEMO/periph_demo.cpp` 的 `runDacToneTest()`）：

```cpp
I2cBusConfig acfg = {};
acfg.port = I2C_NUM_1; acfg.scl_io = GPIO_NUM_50; acfg.sda_io = GPIO_NUM_51; acfg.clk_hz = 100000;
static MyIic audio_i2c(acfg);

I2sBusConfig bcfg = {};
bcfg.port = I2S_NUM_1; bcfg.is_tx = true;
bcfg.bclk_io = GPIO_NUM_53; bcfg.ws_io = GPIO_NUM_52; bcfg.dout_io = GPIO_NUM_49;
bcfg.mclk_io = GPIO_NUM_NC; bcfg.sample_rate = 48000;
bcfg.slot_bits = I2S_DATA_BIT_WIDTH_32BIT; bcfg.slot_mode = I2S_SLOT_MODE_STEREO;
static MyI2s i2s_tx(bcfg);

Cs43131Config ccfg = {}; /* 默认即为 24.576MHz + xtal_bias_reg=0x06 + hp_detect_invert=true */
ccfg.rst_io = GPIO_NUM_54;
static Cs43131 dac(audio_i2c, ccfg);

ESP_ERROR_CHECK(audio_i2c.init());
ESP_ERROR_CHECK(dac.init());
ESP_ERROR_CHECK(i2s_tx.init()); /* 提前创建通道但不启动 */

/* 播放顺序：prepare -> 启动 I2S TX 时钟 -> 预填静音 -> dac.start() -> 写 PCM */
const uint32_t fs = 48000;
ESP_ERROR_CHECK(dac.prepare(fs));
ESP_ERROR_CHECK(i2s_tx.setSampleRate(fs));
ESP_ERROR_CHECK(i2s_tx.start());
int32_t silent[128 * 2] = {};
size_t written = 0;
(void)i2s_tx.writeRaw(silent, 128, &written, 100); /* 预填 128 帧静音让 BCLK/LRCK 稳定 */
ESP_ERROR_CHECK(dac.start());
ESP_ERROR_CHECK(dac.setVolume(40, false));
/* 写 PCM：Cs43131 本身不碰 I2S，由调用方把 16bit PCM 左移 16 位填入 int32_t 立体声数组后经 i2s_tx.writeRaw 写出 */
```

## 配置字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `rst_io` | `GPIO_NUM_NC` | DAC_RST 引脚（必填） |
| `scl_hz` / `timeout_ms` | `100000` / `100` | I2C 速率与超时 |
| `mclk_freq_hz` | `24576000` | 板上晶振频率（22579200 或 24576000；本板原理图 X5 为 24.576MHz） |
| `xtal_is_crystal` | `true` | true 为无源晶振（XTI-XTO），false 为外部时钟直送 XTI |
| `xtal_bias_reg` | `0x06` | `0x20052` 晶振驱动偏流码（固定默认值，**不随 `mclk_freq_hz` 自动变**：24.576M 用 `0x06`；若改 `22579200` 需同步设为 `0x04`） |
| `xtal_ready_timeout_ms` | `20` | 等晶振就绪超时 |
| `asp_master` | `false` | CS43131 ASP 主从选择，false=slave |
| `enable_hp_detect` / `hp_detect_invert` | `true` / `true` | 耳机检测开关与极性；本板须 `INV=1`（`0xD0000=0xE4`），此时 `0xD0001` bit6=0/bit5=1 表示未插，实测验证 |
| `default_volume_percent` | `50` | 启动音量百分比 |

## 方法

| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` / `deinit()` | 复位、探测 ID、起振晶振并初始化检测与音量（幂等）；析构自动关功放并释放句柄 |
| `esp_err_t prepare(rate)` | 配置采样率、32-bit Philips ASP slave 格式与 pop-free 参数 |
| `esp_err_t start()` / `stop()` | 开启耳放软解静音 / 软静音并关闭耳放（`start` 前须先让 I2S TX 出时钟） |
| `esp_err_t setVolume(percent, mute)` | 设置 0~100% 音量（0~-60dB）或静音 |
| `readDiagnostics` | 读取 `0xF0000` / `0xF0001`（ASP 溢出、错误、无 LRCK 等）与耳机插入状态（读后清中断位） |
| `headphonePresent(bool*)` | 只读 `0xD0001` 耳机插入状态，不清中断位，供 UI 周期轮询 |
