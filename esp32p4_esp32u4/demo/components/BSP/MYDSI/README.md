# MYDSI — MIPI DSI 总线驱动

## 硬件连接
- 使用 ESP32-P4 内置 MIPI DSI 控制器，1 lane。
- MIPI 域由 **ESP_LDO_V03 单独供电**，驱动默认 `phy_ldo_chan=3`、`phy_ldo_voltage_mv=2500`（IDF 要求 MIPI DPHY 的 LDO 输出 2.5V）。完整板级电源树见根目录 README「电源树」一节，严禁改通道或电压。

## 用法示例
```cpp
static MyDsi dsi;
ESP_ERROR_CHECK(dsi.init());
// 将 dsi.bus() / dsi.io() 注入 Lcd 驱动
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `bus_id` | 0 | DSI 控制器编号 |
| `num_data_lanes` | 1 | 数据通道数 |
| `lane_bit_rate_mbps` | 360 | 通道速率默认值（偏 RGB565 示例）；本板业务层 `lcd_touch_demo.cpp` 的 `makeDsiConfig()` 覆盖为 **480Mbps** 跑 RGB888 |
| `phy_ldo_chan` | 3 | PHY 供电 LDO 通道 |
| `phy_ldo_voltage_mv` | 2500 | PHY 供电电压 |
| `virtual_channel` | 0 | 虚拟通道号 |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 初始化 LDO/DSI/DBI IO，幂等 |
| `esp_lcd_dsi_bus_handle_t bus()` | 获取 DSI 总线句柄 |
| `esp_lcd_panel_io_handle_t io()` | 获取 DBI 命令 IO 句柄 |
