# MYLDO — 通用 LDO 电源通道驱动

## 硬件连接
- ESP32-P4 共 4 路可调 LDO（chan_id 1~4 对应 ESP_LDO_V01~ESP_LDO_V04）。
- 板级电源树：AXP2101（PMIC，输入 USB / BAT）的 DCDC1 默认 3.3V 供 ESP32-P4 与 ESP32-U4，ALDO1 1.8V 供 audio 芯片，ALDO3 3.3V 供 SD card 与 MIC；ESP32-P4 内部四路 LDO 固定分配为 **V01=3.3V→VDD_FLASHIO、V02=1.8V→VDD_PSRAM、V03=2.5V→MIPI 域专用、V04=1.8V→VDDIO_6 域（audio 芯片通信 IO）**，严禁搞错通道或电压。
- ESP_LDO_V04 须在访问 VDDIO_6 域引脚前最先使能；本驱动默认即配置 `chan_id=4 / voltage_mv=1800`。

## 用法示例
```cpp
LdoChannelConfig cfg;
cfg.chan_id = 4;
cfg.voltage_mv = 1800;
static MyLdo ldo_vddio6(cfg);
ESP_ERROR_CHECK(ldo_vddio6.init());
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `chan_id` | 4 | LDO 通道号，1~4 对应 VO1~VO4 |
| `voltage_mv` | 1800 | 输出电压（mV） |
| `voltage_stable_delay_us` | 200 | 使能后等待电压稳定的延时（us） |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 校验参数并申请/使能通道，幂等 |
