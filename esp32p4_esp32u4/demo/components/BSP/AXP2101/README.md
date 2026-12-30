# AXP2101 — 电源管理芯片（PMIC）驱动

## 硬件连接

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| PMIC I2C SCL / SDA | GPIO28 / GPIO29 | 与触摸 CST3530 共用 `MyIic` 总线；触摸 400kHz，本驱动设备固定 100kHz |
| PMIC_IRQ | GPIO23（业务层传入） | 中断输出，低有效，驱动配内部上拉输入 |
| 7-bit 地址 | `0x34` | `IC_TYPE(0x03)=0x4A` |

电源树约束：DCDC1（3.3V，P4+U4）**驱动绝不写入**；ALDO1 固定 1.8V 给 audio（CS43131），ALDO3 固定 3.3V 给 SD 卡与 MIC。`0x27/0x22`（PWRON 长按硬件关机时间）**保持默认不修改**，本板长按 4s 硬件关机由 PMIC 自主完成。

## 用法示例

```cpp
MyIic *touch_bus = lcd_touch_shared_i2c(); /* GPIO28/29 共享总线，已初始化 */
Axp2101Config cfg = {};
cfg.irq_io = GPIO_NUM_23;
static Axp2101 pmic(*touch_bus, cfg);
ESP_ERROR_CHECK(pmic.init());
Axp2101Status st = {};
pmic.readStatus(&st);
```

## 配置字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `addr` | `0x34` | 7-bit I2C 地址 |
| `scl_hz` | `100000` | 器件 SCL 频率（独立于总线默认速率） |
| `timeout_ms` | `100` | I2C 事务超时 |
| `aldo1_mv` / `aldo3_mv` | `1800` / `3300` | 两路外设电源目标电压（500~3500mV、100mV 步进） |
| `enable_aldo1` / `enable_aldo3` | `true` | `init()` 是否确认开启对应电源轨 |
| `enable_gauge` | `true` | 使能电量计（0x18 bit3） |
| `irq_io` | `GPIO_NUM_NC` | PMIC_IRQ 输入脚，NC 则不配置 |
| `id_retries` | `5` | 上电初期读 ID 重试次数 |

## 方法

| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` / `void deinit()` | 初始化校验并开启 ALDO1/ALDO3（幂等）；deinit 只移除 I2C 句柄不关电源 |
| `esp_err_t setAldo1(mv)` / `setAldo3(mv)` | 设置电压并使能（写电压→回读→置 0x90 对应位→回读） |
| `esp_err_t readStatus(out)` | 读取 ID、电池/VBUS/充电状态、电量百分比和 ALDO1/ALDO3 使能与电压回读 |
| `esp_err_t readReg/writeReg` | 单字节寄存器读写 |
| `bool irqPending()` / `readIrqStatus` / `ackIrqStatus` | IRQ 电平判断与 0x48~0x4A 状态 RW1C 处理 |
