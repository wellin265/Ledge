# AXP2101 — microSD ALDO4 / 摄像头 BLDO2+DLDO2 供电

## 硬件连接

- AXP2101 挂在 SDA=GPIO0 / SCL=GPIO1 的共享 I2C 总线上，7-bit 地址 `0x34`，驱动按 100kHz 访问。
- `ALDO4` 输出 3.3V 给 microSD；`BLDO2` 输出 2.8V、`DLDO2` 输出 1.5V 给 OV3660；其他电源轨、充电参数和电量计不由本驱动修改。
- `PMIC_IRQ=GPIO45` 未在本测试程序中使用。

## 用法示例

```cpp
static MyIic g_i2c(makeI2cConfig());
static Axp2101 g_pmic(g_i2c, {.aldo4_mv = 3300});
ESP_ERROR_CHECK(g_i2c.init());
ESP_ERROR_CHECK(g_pmic.init());
```

## 配置字段

| 字段 | 默认值 | 说明 |
|---|---|---|
| `addr` | `0x34` | AXP2101 7-bit I2C 地址 |
| `scl_hz` | `100000` | I2C 速率，AXP2101 保证值 |
| `timeout_ms` | `200` | 单次事务超时 |
| `aldo4_mv` | `3300` | ALDO4 电压，500–3500mV，100mV 步进 |
| `bldo2_mv` | `2800` | BLDO2 摄像头电压，500–3500mV，100mV 步进 |
| `dldo2_mv` | `1500` | DLDO2 摄像头电压，500–3400mV，100mV 步进 |
| `id_retries` | `5` | 上电 ID 读取重试次数 |

## 方法

| 方法 | 说明 |
|---|---|
| `esp_err_t init()` | 注册设备、校验 `IC_TYPE=0x4A`、配置并使能 ALDO4/BLDO2/DLDO2，幂等 |
| `void deinit()` | 注销设备句柄，不关闭电源轨 |
| `esp_err_t enableAldo4(uint16_t mv)` | 写 `0x95` 并置位 `0x90` bit3，回读校验 |
| `esp_err_t setAldo4Enabled(bool enable)` | 单独开关 ALDO4 |
| `esp_err_t readAldo4(bool *enabled, uint16_t *mv)` | 回读开关与电压 |
| `esp_err_t enableBldo2(uint16_t mv)` | 写 `0x97` 并置位 `0x90` bit5，回读校验 |
| `esp_err_t enableDldo2(uint16_t mv)` | 写 `0x9A` 并置位 `0x91` bit0，回读校验 |

## 已知注意点

- 上电初期 `IC_TYPE` 可能短暂读失败，驱动会复位 I2C 总线、延时后重试。
- `0x90`/`0x91` 同时控制其他 LDO，驱动采用读-改-写，不能整字节覆盖。
- BLDO2/DLDO2 配置失败只告警、不阻塞 ALDO4 与 SD 启动，日志会给出对应寄存器回读值。
