# LCD — CO6300 262x928 MIPI AMOLED 驱动

## 硬件连接
- 总线：MIPI DSI 1 lane，DBI 走命令，DPI 走像素；由 `MyDsi` 注入。
- VCI_EN：业务层传入，本工程为 GPIO27（外部 10K 上拉，时序为低 60ms → 高 50ms）；RST 为 NC（本板模组 `LCD_RST` 只经 R33 10K 上拉到 3.3V、未接 P4 GPIO）。
- **关于 NC 复位**：vendor 驱动在 `reset_io=NC` 时，`reset()` 中的硬复位跳过、`0x01` 软件复位语句也被注释掉，实际**只做约 120ms 延时**，依赖模组上电 POR 与后续初始化序列（本板实测可正常点亮并读回 ID `33 12 00`）。
- RGB565 / RGB888 初始化序列按 `bits_per_pixel` 自动选择。

## 用法示例
```cpp
LcdConfig cfg;
cfg.vci_en_io = GPIO_NUM_27;
static Lcd lcd(dsi, cfg);
ESP_ERROR_CHECK(lcd.powerOn());  /* 必须先于 dsi.init() */
ESP_ERROR_CHECK(dsi.init());
ESP_ERROR_CHECK(lcd.init());
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `vci_en_io` | `GPIO_NUM_NC` | VCI 电源使能引脚，业务层必填 |
| `reset_io` | `GPIO_NUM_NC` | 复位引脚；NC 时 vendor 仅延时约 120ms（不发硬复位或软复位命令） |
| `width` / `height` | 262 / 928 | 分辨率 |
| `bits_per_pixel` | 24 | 16 或 24 |
| `color_format` | `LCD_COLOR_FMT_RGB888` | DPI 输入格式 |
| `rgb_order` | `LCD_RGB_ELEMENT_ORDER_RGB` | RGB 元素顺序，RGB565 时应为 BGR |
| `dpi_clock_mhz` | 16 | DPI 像素时钟 |
| `hsync_*` / `vsync_*` | 示例时序 | 消隐与同步脉冲 |
| `num_fbs` | 1 | DPI frame buffer 数量 |
| `virtual_channel` | 0 | 虚拟通道号 |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t powerOn()` | VCI_EN 上电时序，必须在 DSI 总线初始化前调用 |
| `esp_err_t init()` | 建 panel 并初始化，幂等；read ID 超时只告警不致命 |
| `esp_lcd_panel_handle_t panel()` | 获取 panel 句柄，供 LVGL port 使用 |
| `esp_err_t setBrightness(uint8_t percent)` | 运行时调节亮度（0~100%，走 0x51 寄存器） |
| `esp_err_t panelInitError() const` | 获取 `esp_lcd_panel_init()` 的真实返回码（`init()` 内已降级不抛出），用于判断面板初始化阶段是否报错；最终是否点亮仍需目视确认 |
