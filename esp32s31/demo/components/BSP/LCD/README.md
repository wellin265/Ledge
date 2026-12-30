# LCD — AXS15231B 3.48" 172x640 QSPI TFT 驱动

## 硬件连接
- 面板走 QSPI 四线接口，总线由 `MySpi` 注入；CS / RST / BL 由业务层传入。
- 3.48 寸屏示例接线：CS = GPIO10，RST = GPIO17，BL = GPIO16（高电平点亮，支持 LEDC PWM 调光）；
  时钟与 D0~D3 在 `MySpi` 的 `SpiBusConfig` 中配置（GPIO12 / 11 / 13 / 14 / 9，当前 50MHz）。
- `bits_per_pixel` 支持 16（RGB565）/ 18（RGB666，原版驱动能力），每像素 2 / 3 字节；
  QSPI 命令固定 32bit（opcode 在最高字节），参数 8bit；本屏 QSPI 实测仅 16（RGB565）可用。
- 驱动使用官方 `espressif/esp_lcd_axs15231b 2.1.x`（未打补丁）；初始化序列内嵌厂家 30 条命令。

## 用法示例
```cpp
LcdConfig cfg;
cfg.cs_io = GPIO_NUM_10;
cfg.reset_io = GPIO_NUM_17;
cfg.backlight_io = GPIO_NUM_16;
cfg.pclk_hz = 50 * 1000 * 1000;
static Lcd lcd(spi, cfg);
ESP_ERROR_CHECK(lcd.init());          /* 内部：panel IO → panel → reset → 厂家初始化序列 */
ESP_ERROR_CHECK(lcd.setBacklight(true)); /* 绘制首帧后再点亮 */
```

## 配置字段
| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `cs_io` | `GPIO_NUM_NC` | 片选引脚，业务层必填 |
| `reset_io` | `GPIO_NUM_NC` | 复位引脚，NC 时走驱动软复位 |
| `backlight_io` | `GPIO_NUM_NC` | 背光引脚，NC 时不控制 |
| `width` / `height` | 172 / 640 | 分辨率 |
| `bits_per_pixel` | 16 | 官方驱动支持 16=RGB565、18=RGB666；本屏实测仅 16 |
| `rgb_order` | `LCD_RGB_ELEMENT_ORDER_RGB` | RGB 元素顺序，与厂家示例一致 |
| `pclk_hz` | 30MHz | QSPI 像素时钟；工程业务层当前传 **50MHz**（30/50MHz 验证正常，60MHz 花屏） |
| `spi_mode` | 0 | SPI 模式，厂家示例为 0 |
| `trans_queue_depth` | 10 | 面板 IO 事务队列深度 |
| `backlight_on_level` | 1 | 背光点亮电平 |
| `backlight_pwm` | false | true=LEDC PWM 调光；false=GPIO 开关（工程业务层设为 true） |
| `backlight_pwm_hz` | 20000 | PWM 频率，避开可听频段 |
| `backlight_ledc_timer` / `backlight_ledc_channel` | `LEDC_TIMER_0` / `LEDC_CHANNEL_0` | PWM 占用的 LEDC 资源 |
| `backlight_ledc_bits` | `LEDC_TIMER_10_BIT` | 占空比分辨率（1024 级） |

## 方法
| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 创建 panel IO 与 panel，硬复位并下发 30 条厂家初始化序列，配置背光熄灭态，幂等 |
| `esp_err_t setBacklight(bool on)` | 背光开关，等价 `setBrightness(on ? 100 : 0)`；须在 `init()` 之后调用 |
| `esp_err_t setBrightness(uint8_t percent)` | 背光亮度 0..100%：PWM 模式按占空比调光，GPIO 模式 0 灭、其余亮 |
| `esp_lcd_panel_io_handle_t io()` | 面板 IO 句柄，供 LVGL 显示端口注册 QSPI 传输完成回调 |
| `esp_lcd_panel_handle_t panel()` | 面板句柄，供整屏 `esp_lcd_panel_draw_bitmap` 使用 |

## 已知坑（实测结论）
- **QSPI 只能整屏顺序刷新**：官方驱动在 QSPI 下只发 CASET、跳过 RASET，`y_start!=0` 走 RAMWRC 续写，
  任意局部窗口写会错位花屏（曾尝试用补发 RASET+RAMWR 的本地补丁验证，同样花屏，已放弃）。
  业务层因此使用**整屏单缓冲（172×640×2B = 220,160B，内部 DMA SRAM）**：
  `main/APP/LCD_TEST/lcd_test.cpp` 每帧从 `(0,0)` 整屏发送，并等 `on_color_trans_done` 回调完成后才改写缓冲。
- **帧缓冲必须是面板大端 RGB565**：像素直接按 `[hi, lo]` 字节序生成，无需运行时 swap。
  原 LVGL 版用原生小端渲染、发送前整屏 `lv_draw_sw_rgb565_swap` 换大端、DMA 读完再换回；
  其中「只交换当前脏区再整屏发送」的错法曾导致未脏区域以小端数据上屏（静止时画面异色、文字发虚，
  触摸时大面积重绘又看似正常），本测试程序已改为直接生成大端像素，从根上避免。
- **整屏双缓冲放不下内部 SRAM**：两块 215KB 缓冲共 440KB，超过开机全部内部堆（约 434KB）。
- **本屏 QSPI 仅输出 RGB565**：写 `COLMOD=0x77`（RGB888，3 字节/像素）实测显示异常，已回退。
- **QSPI 时钟**：30MHz、50MHz 验证正常（当前 50MHz）；60MHz 花屏。此前 30/40MHz 的“显示异常”是 flush 字节序逻辑导致，与频率无关。
- 本版厂商驱动 `esp_lcd_panel_disp_on_off(panel, bool off)` 参数语义反向（`true` = 关屏），
  初始化序列末尾已发 `0x11`（Sleep Out，200ms）与 `0x29`（Display On，100ms），驱动不再调用该接口。
- `init()` 会把背光引脚先拉灭，避免复位/初始化期间的花屏被看到。
- **LVGL 整屏适配**：当前主界面（`lcd_lvgl()` → `UI_APP` 三页框架）通过 `main/APP/VOICE_AGENT/display_lvgl.cpp` 使用 LVGL DIRECT 模式与 PSRAM 整屏单缓冲；最后一个脏区完成后整屏换大端，调用原厂 panel 从 `(0,0)` 整屏 DMA 发送并等待完成，再换回小端。GSP 代理已移除。
