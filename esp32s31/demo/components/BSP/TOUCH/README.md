# TOUCH — AXS15231B 触摸驱动（I2C）

## 硬件连接
- 触摸控制器与屏同芯片（AXS15231B），I2C 地址 0x3B，总线由 `MyIic` 注入。
- 3.48 寸屏示例接线：SCL = GPIO1，SDA = GPIO0（400kHz），INT = GPIO15，RST 与 LCD_RST 共脚。
- 共脚时 `TouchConfig::rst_io` 保持 `GPIO_NUM_NC`，由 LCD 先复位保证。

## 用法示例
```cpp
TouchConfig cfg;
cfg.int_io = GPIO_NUM_15;
cfg.x_max = 640;   /* 原始 X=长边，swap_xy 后对应 172 宽竖屏 */
cfg.y_max = 172;
cfg.swap_xy = true;
cfg.mirror_x = true;
static Touch touch(i2c, cfg);
ESP_ERROR_CHECK(touch.init());
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `rst_io` | `GPIO_NUM_NC` | 触摸复位引脚；与 LCD_RST 共脚时保持 NC |
| `int_io` | `GPIO_NUM_NC` | 触摸中断引脚 |
| `x_max` / `y_max` | 640 / 172 | 交换前的触摸原始坐标系范围 |
| `i2c_clk_hz` | 400000 | I2C 速率 |
| `swap_xy` | true | 交换 X/Y 对齐竖屏显示 |
| `mirror_x` / `mirror_y` | true / false | 镜像方向（按厂家示例） |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 创建触摸 I2C 面板 IO 与 AXS15231B 触摸驱动，幂等 |
| `esp_lcd_touch_handle_t handle()` | 触摸句柄，供 `lvgl_port_add_touch` 使用 |

## 已知坑
- `x_max` / `y_max` 是**交换前**的原始坐标系（X=长边 640、Y=短边 172），不是显示分辨率。
- 坐标方向不对时只调 `TouchConfig` 的四个方向字段，不要改屏驱动。
