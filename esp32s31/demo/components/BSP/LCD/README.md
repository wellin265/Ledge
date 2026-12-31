# LCD — AXS15231B 3.48" 172x640 QSPI TFT 驱动

## 硬件连接
- 面板走 QSPI 四线接口，总线由 `MySpi` 注入；CS / RST / BL 由业务层传入。
- 3.48 寸屏示例接线：CS = GPIO10，RST = GPIO17，BL = GPIO16（高电平点亮，支持 LEDC PWM 调光）；
  时钟与 D0~D3 在 `MySpi` 的 `SpiBusConfig` 中配置（GPIO12 / 11 / 13 / 14 / 9，当前 50MHz）。
- `bits_per_pixel` 支持 16（RGB565）/ 18（RGB666，原版驱动能力），每像素 2 / 3 字节；
  QSPI 命令固定 32bit（opcode 在最高字节），参数 8bit；本屏 QSPI 实测仅 16（RGB565）可用。
- 驱动使用官方 `espressif/esp_lcd_axs15231b 2.1.x`（库本体未打补丁，但 `Lcd::init()` 不调用官方 `panel_init()` 的顺序）；`s_init_cmds` 内嵌 **29 条**睡眠态厂家寄存器配置命令，`0x11(SLPOUT)`、`0x3A(COLMOD)`、`0x36(MADCTL)`、`0x29(DISPON)` 由 `init()` 按自定义时序单独下发。

## 用法示例
```cpp
LcdConfig cfg;
cfg.cs_io = GPIO_NUM_10;
cfg.reset_io = GPIO_NUM_17;
cfg.backlight_io = GPIO_NUM_16;
cfg.pclk_hz = 50 * 1000 * 1000;
static Lcd lcd(spi, cfg);
ESP_ERROR_CHECK(lcd.init());            /* 内部：背光置灭/硬复位 → 睡眠态厂家序列 → SLPOUT/COLMOD/MADCTL → 预刷黑帧 → DISPON */
ESP_ERROR_CHECK(lcd.setBacklight(true));  /* 单独用驱动时可手动点亮；lcd_lvgl 流程则在 LVGL 端口就绪后设为 50% */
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
| `esp_err_t init()` | 创建 panel IO 与 panel，充分硬复位+SWRESET → 睡眠态下发厂家序列 → SLPOUT/COLMOD/MADCTL → 预刷黑帧 → DISPON，配置背光熄灭态，幂等 |
| `esp_err_t setBacklight(bool on)` | 背光开关，等价 `setBrightness(on ? 100 : 0)`；须在 `init()` 之后调用 |
| `esp_err_t setBrightness(uint8_t percent)` | 背光亮度 0..100%：PWM 模式按占空比调光，GPIO 模式 0 灭、其余亮 |
| `esp_lcd_panel_io_handle_t io()` | 面板 IO 句柄，供自检/调试使用（当前 LVGL 由 `esp_lvgl_port` 默认回调接管 DMA 完成通知，外部请勿重复注册覆盖） |
| `esp_lcd_panel_handle_t panel()` | 面板句柄，供整屏 `esp_lcd_panel_draw_bitmap` 使用 |

## 已知坑（实测结论）
- **QSPI 只能整屏顺序刷新**：官方驱动在 QSPI 下只发 CASET、跳过 RASET，`y_start!=0` 走 RAMWRC 续写，
  任意局部窗口写会错位花屏（曾尝试用补发 RASET+RAMWR 的本地补丁验证，同样花屏，已放弃）。
  业务层主流程（LVGL）使用 **PSRAM 整屏缓冲**（172×640×2B = 220,160B，`buff_spiram=true` + panel IO `psram_dma_direct`）；
  `main/APP/LCD_TEST/lcd_test.cpp` 自检程序则用内部 DMA RAM 单缓冲，每帧从 `(0,0)` 整屏发送并等 `on_color_trans_done` 回调完成后才改写缓冲。
- **帧缓冲必须是面板大端 RGB565**：当前 LVGL 主流程通过颜色格式 `LV_COLOR_FORMAT_RGB565_SWAPPED` 让软件渲染**直接输出大端像素**，flush 无需再手动交换字节；
  `lcd_test.cpp` 自检程序也直接生成大端像素。早期曾用「LVGL 小端渲染 → 发送前整屏 swap → DMA 完成后再 swap 回小端」的自定义 flush，
  以及「只交换当前脏区再整屏发送」的错误写法（导致未脏区域异色、文字发虚），均已废弃不再使用。
- **整屏双缓冲放不下内部 SRAM**：两块 215KB 缓冲共 440KB，超过开机全部内部堆（约 434KB）。
- **本屏 QSPI 仅输出 RGB565**：写 `COLMOD=0x77`（RGB888，3 字节/像素）实测显示异常，已回退。
- **QSPI 时钟**：30MHz、50MHz 验证正常（当前 50MHz）；60MHz 花屏。此前 30/40MHz 的“显示异常”是 flush 字节序逻辑导致，与频率无关。
- 本版厂商驱动 `esp_lcd_panel_disp_on_off(panel, bool off)` 参数语义反向（`true` = 关屏），驱动不调用该接口。
  `Lcd::init()` 预刷黑帧后直接下发 `0x29`（DISPON，200ms）常开显示（本屏实测 `0x28` 后再 `0x29` 或中途 LEDC 0% 调光切换会导致不显示，勿用）；
  开机过渡通过将 LVGL 默认屏幕背景设为纯黑来遮白屏，背光在 `g_display.init()` 后一次性设 50% 点亮。
- `init()` 会把背光引脚先拉灭，`app_main()` 入口也会第一时间拉低 `LCD_RST`（GPIO17）保持复位并关背光，
  避免 MCU 启动窗口期电源未稳/总线毛刺进入面板。初始化不再调用官方 `esp_lcd_panel_init()`（它会先发 SLPOUT
  再发厂家序列），改为严格先 `0xBB` 厂家序列再 `0x11` SLPOUT，解决冷上电必花屏、软复位正常的时序问题。
- **LVGL 整屏适配**：当前主界面（`lcd_lvgl()` → `UI_APP` 三页框架）通过 `main/APP/VOICE_AGENT/display_lvgl.cpp` 使用 LVGL **FULL 全屏刷新模式（`full_refresh=true, direct_mode=false`）** 与 PSRAM 整屏缓冲，颜色格式 `LV_COLOR_FORMAT_RGB565_SWAPPED`（顶层 CMake 定义 `LV_DRAW_SW_SUPPORT_RGB565_SWAPPED=1`），LVGL 直接渲染面板大端像素并复用 `esp_lvgl_port` 默认 flush 与 DMA 完成回调。QSPI 时钟为 **50MHz**（保持原工程配置；DIRECT 非全刷下未重绘区域会残留 PSRAM 随机数据导致局部花屏，已弃用）。
