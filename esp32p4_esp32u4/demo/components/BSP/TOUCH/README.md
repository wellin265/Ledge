# TOUCH — CST3530 电容触摸驱动

## 硬件连接（本板）
- I2C：与 AXP2101 共用 `MyIic` 总线（I2C0），`SCL=GPIO28`、`SDA=GPIO29`（板上 R18/R26 **4.7K 上拉到 3.3V VCC**），7-bit 地址 **`0x58`**，总线默认 400kHz。
- `INT`：`GPIO26`（板级连接器网络 `TP_INT`，**板上无外部上拉**；驱动配置为普通输入，不启用 ISR 回调）。
- `RST`：`GPIO_NUM_NC`（模组 `TP_RST` 只经 R34 **10K 上拉到 VCC**，**未接任何 P4 GPIO**）。

## 用法示例
```cpp
TouchConfig cfg;
cfg.int_io = GPIO_NUM_26; /* rst_io 保持 NC */
static Touch touch(i2c, cfg);
ESP_ERROR_CHECK(touch.init());
/* 读取（通常放在你自己的任务循环中，如每 20~50ms 一次） */
if (esp_lcd_touch_read_data(touch.handle()) == ESP_OK) {
    uint16_t x[1] = {}, y[1] = {};
    uint8_t cnt = 0;
    bool pressed = esp_lcd_touch_get_coordinates(touch.handle(), x, y, nullptr, &cnt, 1);
}
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `rst_io` | `GPIO_NUM_NC` | 复位引脚；本板未接 P4，保持 NC |
| `int_io` | `GPIO_NUM_NC` | 中断引脚，本板 GPIO26 |
| `x_max` / `y_max` | 262 / 928 | 坐标范围 |
| `address` | `0x58` | I2C 设备地址 |
| `swap_xy` / `mirror_x` / `mirror_y` | `false` | 坐标变换 |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 挂载 I2C 设备并创建触摸驱动，幂等（**不做 I2C 在线校验**，见下方注意事项） |
| `esp_lcd_touch_handle_t handle()` | 获取触摸句柄，供 `esp_lcd_touch_*` 或 UI/LVGL 调用 |

## 注意事项与已知状态
1. **`init()` 成功不代表触摸芯片在线**：因为 `rst_io=NC`，底层 `reset()` 直接返回，不做硬复位；驱动挂载 I2C 句柄也不会触发通信。因此即使 `0x58` NACK，也会打印 `CST3530 初始化完成`。
2. **底层 I2C 容错策略（`esp_lcd_touch_cst3530.c`）**：`read_data()` 读取 `0xD0070000`（64 字节）若 I2C 失败，**返回 `ESP_OK` 并保留上一次 `points` 数据**（设计上为避免 1 帧抖动报 Press Lost，但也意味着芯片掉线时旧坐标可能卡住）；`get_xy()` 每次读取后会把 `points` 清零。清报告命令 `DATA_CLEAR_REG(0xD00002AB)` 当前只发 4 字节地址不带数据字节。
3. **当前实板状态（2026-12-28 记录）**：
   - LCD（CO6300）修复焊接后已正常点亮，DBI 读回 `LCD ID: 33 12 00`，`BOARD_UI` 正常显示；
   - 但 CST3530 在实板 I2C 扫描中 **NACK（`ESP_ERR_INVALID_RESPONSE`）**，同总线 PMIC `0x34` 正常 ACK，`TP_INT(GPIO26)` 恒低，`VCI_EN` 断电 500ms 重启模组亦无效；
   - 结论：**非软件引脚/速率/地址问题**，正在排查模组侧硬件（U10 第 22 脚 `TP_RST` 是否被拉低、第 18 脚 `TP_VCC` 在 FPC 金手指侧是否有 3.3V、26/28 脚 SDA/SCL 压接导通、排线交叉替换）。
