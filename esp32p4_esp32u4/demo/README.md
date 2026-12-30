# Ledge 小方条板级工程（ESP32-P4 + ESP32-U4）

基于 ESP-IDF 6.1.1（目标芯片 ESP32-P4，代码风格参考 [`docs/ESP-IDF 项目代码风格指南.md`](docs/ESP-IDF%20项目代码风格指南.md)）的板级驱动与应用工程，当前包含：

- **显示与触摸**：CO6300 262×928 AMOLED（MIPI-DSI）与 CST3530 电容触摸驱动（LCD 已点亮，触摸硬件状态见下方说明）；
- **中文仪表盘 UI（`BOARD_UI`，无 LVGL）**：PSRAM 帧缓冲绘制，实时展示 PMIC、U4 Wi-Fi 扫描、CS43131、SD、按键与 MIC 电平，支持触摸调音量/试听/亮度、音乐播放器页及纯色/彩条/灰阶屏检页；
- **五个外设驱动**：`AXP2101`（PMIC）、`KEY`（PWRON 复用按键，松开触发）、`SD`（Slot0 microSD）、`CS43131`（耳机 DAC）、`MIC`（ZTS6672 数字麦），含全外设测试模块 `PERIPH_DEMO`；
- **SD 音乐播放器与 USB U 盘模式（`PLAYER` / `USB_MSC`）**：支持 MP3 / FLAC / WAV 播放、物理按键多击兜底操作，以及通过 P4 内置 USB OTG 高速 PHY 将 microSD 以 USB MSC 形式共享给电脑（FATFS 与 PC 裸块访问互斥仲裁）；
- **U4 ESSL Wi-Fi 链路（`U4_ESSL_DEMO`）**：默认**只读检查 eFuse、不烧固件**，P4 经 UART 读检查 + 复位启动 U4，通过 ESSL（非 `esp_wifi_remote`/`esp_hosted`）驱动 U4 本地 Wi-Fi 扫描；也可置 `U4_ENABLE_UART_FLASH = true` 经 UART 给 U4 烧 eFuse 与固件（**新芯片首次上板必读下文「U4 eFuse 与固件烧录方法」第 0 节**）。

> **重要命名约定**：本文与代码中的 **U4** 指 **ESP32-U4WDH** 芯片（**经典 ESP32 架构**，IDF target 为 `esp32`，**原理图位号 `U3`**）。注意：**原理图 mic 页位号 `U4` 是一颗 ZTS6672 左声道麦克风**，与 ESP32-U4WDH 无关，对照原理图时请勿混淆。

## 电源树（硬件既定约束，严禁搞错）

板级由 **AXP2101** 作为 PMIC，电源输入为 **USB** 和 **BAT**；ESP32-P4 内部 4 路 GPIO LDO 分别供给 Flash IO、PSRAM、MIPI 域与 VDDIO_6 域。**四个通道的负载与电压按固定分配，不能互换或改电压**。

### AXP2101 输出

| 输出 | 默认状态 / 电压 | 负载 |
| --- | --- | --- |
| DCDC1 | 默认开启，3.3V | ESP32-P4、ESP32-U4 供电 |
| ALDO1 | 1.8V | audio 芯片 |
| ALDO3 | 3.3V | SD card、MIC |

> 原理图 `power` 页还存在 `ALDO4` 网络及“ALDO3、4 默认输出 3.3V”的注释；当前 `Axp2101` 驱动只确认/管理 ALDO1 与 ALDO3，默认不改动 ALDO4 与 DCDC2~4。原理图 `audio` 页还画有一颗 `TPS7A2033PDBVR` 低压差稳压器（输出网络 `3V3_DAC`）以及 `DAC_1V8` 网络，核对音频供电时请注意与 AXP2101 各通道网络名区分。

### ESP32-P4 内部 LDO

| 通道 | 电压 | 负载 | 代码 / 配置位置 |
| --- | --- | --- | --- |
| ESP_LDO_V01 | 3.3V | `VDD_FLASHIO`（SPI Flash IO 供电） | `sdkconfig`: `CONFIG_ESP_LDO_CHAN_SPI_NOR_FLASH_DOMAIN=1` / `CONFIG_ESP_LDO_VOLTAGE_SPI_NOR_FLASH_DOMAIN=3300` |
| ESP_LDO_V02 | 1.8V | `VDD_PSRAM`（PSRAM 供电） | `sdkconfig`: `CONFIG_ESP_LDO_CHAN_PSRAM_DOMAIN=2` / `CONFIG_ESP_LDO_VOLTAGE_PSRAM_DOMAIN=1800` |
| ESP_LDO_V03 | 2.5V | **MIPI 域专用**（MIPI DPHY 供电，IDF 要求 2.5V） | `makeDsiConfig()` / `DsiBusConfig`: `phy_ldo_chan=3, phy_ldo_voltage_mv=2500` |
| **ESP_LDO_V04** | **1.8V** | **`VDDIO_6` 域（与 audio 芯片通信的引脚）** | `makeLdoVddio6Config()` / `LdoChannelConfig`: `chan_id=4, voltage_mv=1800`，须在访问该域引脚前最先使能 |

> 速记：V01 → Flash IO 3.3V，V02 → PSRAM 1.8V，V03 → MIPI 域 2.5V，V04 → VDDIO_6 / audio IO 1.8V。V01/V02 由 IDF 按 `sdkconfig` 保留并自动初始化；V03 由 `MyDsi::init()` 申请；V04 由 `MyLdo::init()` 在业务入口最前面申请。

## 引脚分配（ESP32-P4 侧）

> 本节为板级引脚约束清单，**LCD/Touch、ESP_LDO_V04、AXP2101、KEY、SD 卡、CS43131、数字 MIC 与 U4 ESSL 均已写入代码**。板级引脚集中在 `main/APP/LCD_TOUCH_DEMO/lcd_touch_demo.cpp`、`main/APP/PERIPH_DEMO/periph_demo.cpp`、`main/APP/U4_ESSL_DEMO/u4_essl_demo.cpp` 中传入，BSP 驱动 Config 默认 `GPIO_NUM_NC`。命名约定：带 `U4_` 前缀的是 **ESP32-U4** 侧引脚，不带前缀的均为 **ESP32-P4** 侧引脚。

### 已接入代码的 LCD / Touch 与电源使能

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| VCI_EN | GPIO27 | 屏电源使能（板载 R32 10K 上拉到 VCC）：拉低 60ms → 拉高 50ms，必须在 DSI 初始化前完成 |
| LCD_RST | 未接 P4（NC） | 模组复位脚只经板载 R33 10K 上拉到 VCC，不连 P4；驱动 `reset_io=NC` |
| TP_INT | GPIO26 | 触摸中断网络 `TP_INT`（**板上无外部上拉**；驱动配普通输入、无 ISR） |
| TP_RST | 未接 P4（NC） | 模组触摸复位脚只经板载 R34 10K 上拉到 VCC，不连 P4；驱动 `rst_io=NC` |
| IIC_SCL | GPIO28 | 触摸 I2C 时钟（板载 R18 **4.7K** 上拉到 3.3V VCC） |
| IIC_SDA | GPIO29 | 触摸 I2C 数据（板载 R26 **4.7K** 上拉到 3.3V VCC） |
| MIPI DSI | 专用引脚 | 1 lane、480Mbps、VC0、PHY 由 ESP_LDO_V03 供 2.5V；DPI 262×928 RGB888 16MHz |
| ESP_LDO_V04 | 内部 LDO 通道 4 | 输出 1.8V，供 VDDIO_6 域（audio 芯片通信 IO），须最先使能，严禁配成 3.3V |

接线集中在 `main/APP/LCD_TOUCH_DEMO/lcd_touch_demo.cpp`；BSP 驱动 Config 的板级引脚默认 `GPIO_NUM_NC`，由业务层构造对象时传入。**注意 `RST=NC` 时 vendor 复位函数只做延时（连 `0x01` 软复位也已在 vendor 代码中注释），依赖模组上电 POR**。电源通道与电压以「电源树」一节的硬件约束为准。

### LCD / Touch 当前实板状态（2026-12-28 核实）

- **显示已点亮**：此前黑屏根因确认为**硬件焊接问题**（另核对乐鑫硬件设计指南：`DSI_REXT` 34 脚需外接 **4.02kΩ** 下拉电阻到 GND，改板/返修时需保留确认），修焊后 DBI 读回 **`LCD ID: 33 12 00`**，`BOARD_UI` 正常启动绘制仪表盘。
- **触摸暂不通（硬件侧排查中）**：在完整初始化后做 I2C 全地址扫描，总线上仅有 PMIC `0x34` 正常 ACK，触摸 **`0x58` 持续 NACK（`ESP_ERR_INVALID_RESPONSE`）**，`TP_INT(GPIO26)` 恒为低电平 0，`VCI_EN` 断电 500ms 重上电亦无效。已排除引脚映射、地址、速率与上电时序问题。`Touch::init()` 不做 I2C 探测，其“初始化完成”日志**不代表触摸芯片在线**。建议用万用表测 U10 的 22 脚 `TP_RST` 是否被拉低、18 脚 `TP_VCC` 在 FPC 金手指侧是否有 3.3V、26/28 脚 `TP_SDA/TP_SCL` 是否导通到 GPIO29/28（详见 `components/BSP/TOUCH/README.md`）。

### AXP2101 PMIC 与共用按键 KEY

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| PMIC SCL / SDA | GPIO28 / GPIO29 | 与触摸 CST3530 共用 `MyIic`（I2C0）：触摸 400kHz、PMIC 器件独立 100kHz，7-bit 地址 `0x34`（`BSP/AXP2101`） |
| PMIC_IRQ | GPIO23 | AXP2101 中断输出，低有效，`Axp2101` 配内部上拉输入；提供 RW1C 接口（0x48~0x4A） |
| KEY（共用 PWRON） | GPIO13 | 与 AXP2101 `PWRON` 接同一个物理按键，按下接地（低有效，`BSP/KEY`） |

PMIC 驱动约束：**绝不写 DCDC 寄存器（0x80~0x85）**，只确认/开启 `ALDO1=1.8V`（audio）和 `ALDO3=3.3V`（SD+MIC）并回读；**不改 `0x27/0x22` 的 PWRON 长按硬件关机配置（本板 4s 关机）**。

按键时序约束（`Key` 驱动核心规则）：由于 PMIC 长按 4s 硬件关机，业务动作**绝不在按下时触发**；必须经历按下消抖（30ms）→ 释放消抖（30ms），且按住总时长 < `long_press_guard_ms`（默认 **3500ms**）才产生 `KEY_EVENT_CLICK`；上电若正按住开机，也必须先松开一次建立基线后才接受按键。

### 数字麦克风（ZTS6672，标准 I2S）

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| I2S_WS | GPIO20 | ZTS6672 WS（I2S0 RX，16kHz，Philips 32-bit slot 取高 16bit PCM） |
| I2S_DIN | GPIO21 | 麦克风数据输入 |
| I2S_CLK | GPIO22 | 麦克风位时钟 BCLK（由 P4 输出） |

供电来自 AXP2101 ALDO3=3.3V（须先确认 ALDO3 开启）；标准 I2S 数字麦**不是 PDM**。声道由麦克风 SELECT 硬件电平决定。**注意原理图 `mic` 页画的是两颗 ZTS6672**（位号 `U4` 标注“左声道”、位号 `U8` 标注“右声道”，共享 I2S_WS/CLK/DIN 与 ALDO3，SELECT 分压配置不同）；当前测试板实测仅左时隙有信号、右时隙全 0（见下方实板记录），因此业务层设 `stereo_out=true` 同时统计 L/R 两个时隙以确认实际输出声道与硬件装配情况。

### ESP32-P4 串口（与 ESP32-U4 通信）

| 信号 | P4 引脚 |
| --- | --- |
| P4_RX | GPIO38 |
| P4_TX | GPIO37 |

### SD Card（SD1，4-bit，`BSP/SD`）

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| SD_DET | GPIO45 | 插卡检测，**插卡拉低**（`cd_active_low=true`） |
| SD1_CMD | GPIO44 | SDMMC Slot0 CMD（需外部上拉，驱动同时开内部上拉） |
| SD1_CLK | GPIO43 | SDMMC Slot0 CLK |
| SD1_D3 | GPIO42 | 数据线 3 |
| SD1_D2 | GPIO41 | 数据线 2 |
| SD1_D1 | GPIO40 | 数据线 1 |
| SD1_D0 | GPIO39 | 数据线 0 |

硬件 SDIO1 = IDF `Slot0`（驱动强制 `slot=SDMMC_HOST_SLOT_0`，拒绝占用 U4 的 Slot1），业务层 `makeSdConfig()` 设为 **40MHz**（`SDMMC_FREQ_HIGHSPEED`；`SdCardConfig` 自身默认值是 20MHz）、4-bit FATFS 挂载 `/sdcard`，`format_if_mount_failed=false` 绝不自动格式化；测试任务支持插卡自动挂载、拔卡卸载重试。

> 原理图 `stockpile` 页除了 microSD 卡座 `CARD1`，还画有同接在 `SD1_*` 总线上的贴片存储芯片 `U14 MKDV8GIL-AST`。两者若同时装配且并行挂载在同一 SDMMC Slot0 上会产生总线冲突，复刻/改板时请确认实际装配方案（单选或做好互斥隔离）。

### Audio 芯片 CS43131（1.8V，VDDIO_6 域，`BSP/CS43131`）

> 以下 `*_1V8` 信号位于 `VDDIO_6` 域，访问前必须先使能 `ESP_LDO_V04 = 1.8V`。ALDO1=1.8V 给 audio 模拟/核心供电，由 `Axp2101` 在 DAC 初始化前确认开启。

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| DAC_RST_1V8 | GPIO54 | 硬复位，低有效（`Cs43131` 配置为输出） |
| DAC_BCK_1V8 | GPIO53 | ASP SCLK1，P4 I2S1 TX 输出（CS43131 ASP slave） |
| DAC_LRCK_1V8 | GPIO52 | ASP LRCK1/WS，P4 I2S1 TX 输出 |
| AUDIO_SDA_1V8 | GPIO51 | 独立音频 I2C1 SDA（100kHz），CS43131 地址 `0x30~0x33` 自适应探测 |
| AUDIO_SCL_1V8 | GPIO50 | 独立音频 I2C1 SCL（100kHz） |
| DAC_SDIN_1V8 | GPIO49 | DAC 串行数据输入（P4 I2S1 `DOUT`） |

MCLK 不由 P4 引脚输出，来自 **CS43131 板上晶振（XTI/XTO）**：驱动按手册流程设 `0x20052` 偏流、清 `PDN_XTAL`、等 `XTAL_READY_INT` 后切 `MCLK_SRC_SEL=00` 直接 XTAL。晶振频率在 `periph_demo.cpp` 顶部 `CS43131_MCLK_FREQ_HZ` 配置（默认 **24.576MHz**，已按原理图 `X5` 晶振丝印核对确认，配 `xtal_bias_reg=0x06` 与 **48kHz** 采样率）；若更换为 **22.5792MHz** 晶振，只需把该宏改为 `22579200`，业务层 `makeDacConfig()` 会自动把 `xtal_bias_reg` 设为 `0x04`、采样率自动切到 **44.1kHz**（注：驱动 `Cs43131Config` 自身的 `xtal_bias_reg` 默认常量仍是 `0x06`、不会随频率字段自动变，只有绕开业务层单独使用驱动时才需手动配对）。44.1k 家族音乐文件也可在本板 24.576MHz 晶振下通过 CS43131 内部小数 PLL 播放（见 `components/BSP/CS43131/README.md`）。

**耳机插入检测**：耳机座 `PJ-381A-5A` 的机械开关使**未插耳机时 `HP_DETECT` 引脚处于低电平**，与芯片默认极性相反。必须配置 `hp_detect_invert = true`（驱动默认已为 `true`，写 `0xD0000=0xE4`），此时未插耳机 `0xD0001=0x20`（`bit6 PLUG_DBC=0`），修正前会误报插入 `0x40`。

### ESP32-P4 ↔ ESP32-U4 互联（尤其注意）

> 带 `U4_` 前缀为 U4 侧引脚；不带前缀为 P4 侧引脚。`GPIO3 → U4_EN` 有外置下拉电阻；`GPIO2 → U4_IO0` 为 U4 的 boot 引脚，上电/复位时序需保证 boot 电平正确。

| ESP32-P4 侧 | 原理图网络标号 | ESP32-U4 侧（原理图位号 U3，管脚名/引脚号） | 说明 |
| --- | --- | --- | --- |
| P4_RX (GPIO38) | `U4_TXD`（旁标 `P4_RX`，TP1） | U0TXD / GPIO1 (pin 41) | UART：P4 接收 / U4 发送（控制台 115200） |
| P4_TX (GPIO37) | `U4_RXD`（旁标 `P4_TX`，TP2） | U0RXD / GPIO3 (pin 40) | UART：P4 发送 / U4 接收（下载与控制台共用） |
| GPIO2 | `U4_BOOT`（旁标 `GPIO2`） | GPIO0 (pin 23) | U4 boot strapping，外接 10kΩ 上拉（R7） |
| GPIO3 | `U4_EN`（旁标 `GPIO3`） | CHIP_PU (pin 9) | U4 使能，外接 10kΩ 下拉（R3），运行须保持推挽高电平 |
| GPIO14 | SD2_D2 | MTDI / GPIO12 (pin 18) | SDIO2 DAT2，47kΩ 上拉（R17）到 VCC |
| GPIO15 | SD2_D3 | MTCK / GPIO13 (pin 20) | SDIO2 DAT3，47kΩ 上拉（R16）到 VCC |
| GPIO16 | SD2_CMD | MTDO / GPIO15 (pin 21) | SDIO2 CMD，47kΩ 上拉（R15）到 VCC |
| GPIO17 | SD2_CLK | MTMS / GPIO14 (pin 17) | SDIO2 CLK，无外接上拉 |
| GPIO18 | SD2_D0 | GPIO2 (pin 22) | SDIO2 DAT0，47kΩ 上拉（R13）到 VCC |
| GPIO19 | SD2_D1 | GPIO4 (pin 24) | SDIO2 DAT1，47kΩ 上拉（R12）到 VCC |

> 上表脚号与网络标号已按 `SCH_esp32p4_sch_2026-12-30.pdf` 第 2 页核对：UART 为交叉连接（P4 TX→U4 U0RXD、P4 RX←U4 U0TXD）；注意 U4 的 `GPIO2` 在 **pin 22**、`GPIO0` 在 **pin 23**。`U4_IOx` 命名均指 **U4 芯片自身的 IOx**，不是 P4 的 GPIOx。

关键约束：

- **SDIO2 映射**：硬件 SDIO2 = IDF SDMMC `Slot1`（GPIO 矩阵路由到 P4 GPIO14~19），SD 卡用硬件 SDIO1 = `Slot0`（GPIO39~44），互不冲突。U4 侧 SDIO 从机走经典 ESP32 固定 IOMUX 引脚 `CLK=GPIO14, CMD=GPIO15, D0=GPIO2, D1=GPIO4, D2=GPIO12, D3=GPIO13`（芯片 27~32 脚的 `SD_DATA_*/SD_CMD/SD_CLK` 符号属于内封 flash 域，不是 SDIO 从机接口）。
- **eFuse 固定 3.3V flash**：`U4_IO12` 同时是 MTDI flash 电压 strapping 与 DAT2。必须烧写 `XPD_SDIO_FORCE=1 / XPD_SDIO_REG=1 / XPD_SDIO_TIEH=1` 永久固定 `VDD_SDIO=3.3V`，否则 DAT2 47kΩ 上拉会让 3.3V 内封 flash 选到 1.8V。本机 eFuse 已烧写完成，不可逆。
- **UART 下载模式**：ROM Joint Download Boot 要求复位释放时 `U4_IO0=0` 且 `U4_IO2=0`（`U4_IO0=1` 时 `U4_IO2` 为任意值都是 SPI Boot）。由于 `U4_IO2`（SD2_D0）有 47kΩ 上拉，P4 在烧录前必须将 GPIO18 强驱动为低，烧录结束后释放回 SDIO（本工程在 `initU4SerialPort()` / `bootU4AndReleaseUart()` 中处理）。
- **MTDO / GPIO15 strapping 提醒**：U4 的 MTDO（GPIO15，pin 21）接 `SD2_CMD` 且有 47kΩ 上拉（R15），复位释放时锁存为高，它还兼任 **U4 ROM 启动日志打印开关**与 **SDIO 从机时序 strapping**。请勿去掉 R15 或在复位期间把 `SD2_CMD` 强拉低，否则可能导致 U4 ROM 启动日志被静默、`u4_slave_monitor_task` 看不到 boot log，并可能改变 SDIO 时序。
- **UART1 保持开启**：烧录后 `uart_set_baudrate(UART_NUM_1, 115200)` 切回控制台波特率，由 `u4_slave_monitor_task` 持续转发 U4 日志；`GPIO3(U4_EN)` 必须持续保持推挽高电平，不能 `gpio_reset_pin()` 交回输入（外置下拉 R3 会让 U4 立即进入复位）。同理，P4 未启动、复位或自身烧录期间 U4 都会因 R3 处于复位态，这是正常的硬件保护行为。

> 本地补丁：`components/Middlewares/esp_lcd_co6300/esp_lcd_co6300_mipi.c` 的 `read ID (0x04)` 超时改为告警后继续，避免 vendor `panel_init` 提前返回导致 `0x11/0x29/0x51` 初始化序列未发送而黑屏。

## USB SD 卡共享（USB MSC U 盘）与 SD 音乐播放器

### 硬件 USB 通道与接线（重要：同一 Type-C 口的两组 D+/D- 分别接到不同 PHY）

根据板级原理图 `Schematic1_1`（`power` 与 `core` 页）核对：

- **Type-C `A6(DP1)/A7(DN1)` → `GPIO25/GPIO24`**：芯片 `FS_PHY1`（USB-Serial-JTAG），用于烧录与调试串口（如 `COM14`），与 TinyUSB 无关，使用 USB MSC 时保持在线。
- **Type-C `B6(DP2)/B7(DN2)` → 芯片专用 `USB_DP(pin50)/USB_DM(pin49)` 焊盘**（网络标号 `USB_DP`/`USB_DN`，`VDD_USBPHY` 已由 `VCC` 供电）：芯片 `USB OTG High-Speed`（`UTMI` 内置高速 PHY，480Mbps）。
  因此 USB MSC 固定使用 `TINYUSB_PORT_HIGH_SPEED_0`（`esp_tinyusb` 默认在 P4 上即此端口），**不占 GPIO26/27**（避免与 `TP_INT=GPIO26`、`VCI_EN=GPIO27` 冲突），**也不占 GPIO49/50**（I2S/音频 GPIO 不是 HS USB 焊盘）。
- **插头方向提示**：由于 A6/A7 与 B6/B7 走线未短接而是分别引到不同 PHY，**USB 线的正插/反插方向决定电脑看到 `COM` 串口还是 USB 设备**（B 侧触点接通时对应 HS OTG MSC；若插入后无 U 盘枚举，可在退出 USB 模式后**将 Type-C 插头翻面重插**再进入 USB 磁盘模式）。

### 资源冲突仲裁（`main/APP/USB_MSC/usb_sd_service.cpp`）

| 模式 | FATFS `/sdcard` | 音频播放 / 曲库扫描 | USB MSC 裸块读写 |
| --- | --- | --- | --- |
| `USB_SD_STATE_LOCAL` | 挂载，本地可用 | 允许（与 I2S/DAC 会话锁协调） | 关闭，无 LUN |
| `USB_SD_STATE_USB_MSC` | **已卸载**（SDMMC 卡/槽位仍在线） | 停止并关闭全部文件/解码器，DAC 已静音关闭 | PC 独占整块 SD 卡 |
| `USB_SD_STATE_NO_CARD` / `SWITCHING` | 未挂载 / 切换中 | 禁止访问 FAT | 切换中关闭 |

进入 USB 模式顺序：
1. `usb_sd_service` 将状态置为非本地（`usb_sd_can_access_fat()` 立即变 false），阻止新的 FAT 打开/自检；
2. `audio_player_quiesce_for_usb(2500)` 与播放器握手：播放器 worker 关闭解码器与所有 `FILE*`、软静音停 DAC、释放 `g_dac_mux` 并发确认信号量（超时则取消进入 USB，绝不强行卸载仍被打开文件的 FATFS）；
3. `SdCard::unmountFat()` 卸载 FATFS/VFS 并注销 diskio（不执行 `sdmmc_card_deinit`），随后以 `auto_mount_off=1` 安装 `tinyusb_msc` 驱动并创建 SDMMC storage、`tinyusb_driver_install()` 启动设备栈。`auto_mount_off=1` 保证 TinyUSB 在挂载/断开回调中**不会私自挂载 FATFS**；
4. 退出 USB（UI 按钮、物理按键退出或 API）时：删除 storage LUN → `tinyusb_msc_uninstall_driver()` → `tinyusb_driver_uninstall()` → `SdCard::releaseCard()` → 重新 `SdCard::mount()` → 通知播放器重新扫描曲库（自动纳入电脑拷入/删除的歌曲）。USB 模式中途拔卡也会先完整关闭 USB 栈再释放卡句柄，并在 `s_want_usb` 保持为真时支持重新插卡自动恢复 U 盘。

**USB 拷盘速度与稳定性优化（已实机开启）**：
- `CONFIG_TINYUSB_MSC_ASYNC_IO=y`：SDMMC 扇区读写放到独立 worker 任务（Core0/prio5/栈8KB），带 `wb_busy` 写后缓冲流控与 `inflight_io` 排空，替代原非异步模式的单 `storage_buffer` 延迟写队列（后者在 PC 连续突发写盘时会覆盖未落盘缓冲导致重试/卡死，且同步读阻塞 TinyUSB 协议任务）；退出 USB 时 `tinyusb_msc_delete_storage` 先排空在途 IO 再释放 LUN。
- `CONFIG_TINYUSB_MSC_BUFSIZE=32768`（P4 上限 32KB，单次 SCSI READ10/WRITE10 最大 64 扇区，减少 USB 事务往返）。
- **双槽统一 40MHz 高速配置**（`SDMMC_FREQ_HIGHSPEED`，实测联测通过）：
  - SD Slot0 与 U4 SDIO2 Slot1 均设为 **40MHz**，使两槽共用 `host_div=4, card_div=0`——IDF 6.1 SDMMC 驱动在跨槽切换事务时若 `get_real_freq` 与目标一致就**不再调用 `set_card_clk`**，避免反复重配全局 `host_div` 与下发 CIU `clock-update` 命令（U4 在 40MHz 下 ESSL 链路正常、Wi-Fi 扫描实测发现 16 个 AP）。
  - **初始化顺序关键**：`SdCard::initCard` 在 `sdmmc_card_init()` **之前**就调用 `sdmmc_host_set_cclk_always_on(slot, true)` 关掉卡时钟低功耗门控（驱动 `set_card_clk` 末尾默认重开 `low_power=true`，在关时钟状态下下发 clock-update 会令 CIU FSM 卡死 1s 报 `0x107`），初始化后再次设置并做最多 5 次彻底清理重试（`usb_sd_svc` 在本地态每 5s 补设一次防跨槽重置）。
  - **40MHz 输入采样相位**：Slot0/Slot1 均配 `input_delay_phase = SDMMC_DELAY_PHASE_1`（160MHz 源时钟下每档 +6.25ns，把采样沿移到数据眼中心，解决默认 0ps 余量不足）。
  - **消除播放沙沙声（I2S 欠载）**：DAC I2S DMA 从 `4×256` 加深到 `8×512`（4096 帧，本板 48kHz 采样率下约 **85ms** 输出缓冲，44.1kHz 下约 93ms；32KB 内部 DMA 内存）；起播前预填 2048 帧静音垫底再开耳放；`PUSH_FRAMES` 提到 512、循环延时 1ms，`writeRaw` 超时/异常有计数与限频告警；保留 SD 读取/打开的原地退避重试及 IO 错误与格式错误的分开提示。
- TinyUSB 协议任务设为 Core0 / prio6 / 栈4KB（避开 Core1 刷屏负载）；`usb_sd_svc` 任务栈增至 12KB。

### 音频播放器与 UI（`main/APP/PLAYER`、`BOARD_UI` 第 3 页）

- **支持格式**：
  - `.mp3`（MPEG Layer III，32k/44.1k/48k/88.2k/96k/176.4k/192k 采样率档位）：复用参考工程 `minimp3` 后端（`mp3_backend.c`）+ 乐鑫 `esp_audio_codec` simple parser，ID3v2/v1 自动跳过，Xing/Info/VBRI 时长解析，无索引按首帧码率估算；
  - `.flac`（最高 96kHz / 24-bit / 单双声道）：乐鑫 `esp_flac_dec_register()` + simple parser，解析 STREAMINFO 精确时长与帧起点；
  - `.wav`（PCM format=1 或 `WAVE_FORMAT_EXTENSIBLE` PCM 子格式，16/24/32-bit，单/双声道）：直接流式读取 `data` chunk 转换到 32-bit I2S slot，精确帧数时长；不支持 float/ADPCM WAV。
- **输出与音量**：复用 `periph_demo` 的 `g_dac`（CS43131）与 `g_dac_i2s`（I2S1 TX，Philips 32-bit slot），不重复创建外设通道。`g_dac_mux` 会话锁保证播放器与开机自检音/按键提示音/「试听 1kHz」**互斥**（DAC 忙时提示音跳过、播放器稍等重试）。音量/静音与仪表盘共用 `s_dac_vol`/`s_dac_muted`，暂停关 DAC 释放总线但保留解码器状态，续播不从头重播。
- **播放功能**：递归扫描 `/sdcard`（最多 4 层、跳过隐藏/系统目录、上限 512 首，按路径排序），文件列表分页（每页 7 首）、点选播放、播放/暂停、上一曲/下一曲（循环切歌）、自然播完自动下一曲、进度条与当前/总时长、状态胶囊（播放中/已暂停/已停止/扫描中/USB占用/无SD卡/播放错误）与错误提示。
- **入口与操作**（保留原仪表盘、屏检页全部功能）：
  - 触摸 UI：仪表盘底部新增「播放器」按钮（底部栏为 亮度 / 屏检 / 播放器 三键）；播放器页有返回、音量 `-`/`+`、点击音量值静音、上一曲/播放暂停/下一曲、上一页/下一页/重扫、进入/退出 USB 磁盘按钮。屏检页图案切换只在 `s_page==1` 响应。
  - **物理按键（GPIO13）无触摸操作兜底**（针对当前实板触摸 CST3530 未应答的硬件状态）：500ms 内**单击**在仪表盘触发原 1kHz 提示音、在播放器页播放/暂停、在 USB 磁盘模式下退出 USB；**双击**在仪表盘与播放器页之间切换；**三击**直接切换进入/退出 USB 磁盘模式。>3.5s 长按忽略与 PMIC 4s 硬件关机逻辑保持不变（单击动作延后最多 500ms 等多击窗口）。
- **新增任务**：`audio_player`（栈 16KB，优先级 5，Core 1）、`usb_sd_svc`（栈 8KB，优先级 4，Core 0）；TinyUSB 设备任务由 `esp_tinyusb` 自动创建（4KB 栈，Core 1，优先级 5）。

## U4 eFuse 与固件烧录方法

U4 的所有自动烧录操作均通过 **P4 的 UART1**（`P4_TX=GPIO37 → U4_RXD(pin40)`，`P4_RX=GPIO38 ← U4_TXD(pin41)`）完成，不依赖外部 USB-TTL，也不走 SDIO。实现位于 `main/APP/U4_ESSL_DEMO/u4_essl_demo.cpp`，基于 `components/Middlewares/esp-serial-flasher`。

### 0. 烧录前必读（适用芯片、不可逆风险与新芯片首烧）

1. **芯片型号与 target**：这里的 U4 是 **ESP32-U4WDH**（内封 4MB **3.3V** Flash，无 PSRAM，**经典 ESP32 架构，target 是 `esp32`**），不是 RISC-V 的 C3/C6/H2。编译/合并/烧录工具链均须指定 `--chip esp32` 或 `idf.py set-target esp32`（不存在 `esp32u4` target）。以下 `U4_IOx` 均指 U4 自身的引脚（例如 `U4_IO2` 是 U4 的 GPIO2，接在 P4 GPIO18 上，而不是 P4 GPIO2）。
2. **OTP eFuse 不可逆，仅限 3.3V 内封 flash**：`XPD_SDIO_FORCE / XPD_SDIO_REG / XPD_SDIO_TIEH` 一旦烧成 1 便不能改回。它会把 `VDD_SDIO` **永久锁定为 3.3V**——只能用于确认是 3.3V 内封 flash 的 U4WDH；若误用于外接/内封 1.8V flash 的芯片，永久锁定 3.3V 会损坏 flash。本工程作者手头测试板的 eFuse 已烧好（`1/1/1`），但**开源拿到的新芯片默认是未烧的**。
3. **为什么必须烧这三个 eFuse（不能“先烧完再插上拉电阻”）**：`U4_IO12(MTDI)` 是 flash 电压 strapping，同时兼作 SDIO `DAT2`。板子上 `DAT2` 焊有**固定不可撤的 47kΩ 上拉电阻 R17 到 3.3V**，复位瞬间 MTDI 容易被拉到高电平，把 VDD_SDIO 选成 **1.8V** 导致 3.3V 内封 flash 掉电。烧入上述 eFuse 后芯片忽略 MTDI 电平，DAT2 上拉就可以保留并正常用作 SDIO。
4. **全新 U4 第一次上板，默认 `false` 配置不会自动烧 eFuse**：默认 `U4_ENABLE_UART_FLASH = false` 只读检查 eFuse，发现不是 `1/1/1` 时**只打印 `ESP_LOGW` 告警、然后照样释放复位启动 U4 并尝试 ESSL**；未固化 3.3V 的新芯片内封 flash 很可能工作异常，最后看到 `sdmmc_card_init 失败 / U4 ESSL Wi-Fi 网卡测试失败` 是**预期现象**，应先把开关改为 `true` 跑一遍烧写，而不是去查 SDIO 焊接。
5. **烧录期间不要断电或复位 P4**：进入下载模式时 P4 会把 `GPIO18`（接 U4 `GPIO2`/DAT0）**强推挽拉低**；此时 U4 的 SDIO 总线 DAT0 被占用，且 `u4_slave_monitor_task` 保持关闭避免抢走下载串口字节。若中途断电或 UART 失败：
   - 本工程已做失败保护（`recoverU4AfterFlashFailure()`）：会释放 GPIO18 为输入、恢复 UART1 到 115200 并复位 U4、跳过本次 ESSL 测试；
   - 但若 `flashU4Firmware()` 已擦除部分 flash，**U4 内部固件已经不完整**，复位后大概率起不来；保持 `U4_ENABLE_UART_FLASH = true` 给 P4 重新上电/复位让它**完整重刷一次直到 MD5 校验通过**即可恢复（`skip_verify=false`，`esp_loader_flash_finish` 会核对整片镜像 MD5）。
6. **P4 与 U4 共用电源/复位耦合**：U4 供电来自 AXP2101 DCDC1（与系统共用），`U4_EN` 有 10kΩ 下拉 R3，因此 **P4 复位、自身 USB 烧录或掉电时 U4 自动处于复位状态**。这是正常现象，每次 P4 重启都会重新初始化并启动 U4。

### 1. 切换/烧写控制开关 `U4_ENABLE_UART_FLASH`

在 `main/APP/U4_ESSL_DEMO/u4_essl_demo.cpp` 顶部参数区（是源码常量 `static constexpr bool`，**不是 `menuconfig` 配置项**）：

- `U4_ENABLE_UART_FLASH = false`（**当前默认，固件烧写关闭**）：通过 UART1 连接 U4 ROM **只读检查** `XPD_SDIO_FORCE / XPD_SDIO_REG / XPD_SDIO_TIEH` 并打印（全为 `1` 报检查通过，否则 `ESP_LOGW` 告警，**绝不写 eFuse、绝不烧固件**）→ `bootU4AndReleaseUart()` 释放 GPIO18 strapping 并复位启动 U4（切回 115200 转发控制台）→ ESSL Wi-Fi 扫描。若 ROM 连接失败则跳过 eFuse 读取并直接复位启动 U4；若 `initU4SerialPort()` 本身失败则走 `startU4WithoutFlashing()` 兜底直接复位 U4（此时**不做** eFuse 检查，日志为 `U4 已直接复位启动（未执行 UART 烧录）`）。
- `U4_ENABLE_UART_FLASH = true`（备换全新芯片/更新 U4 固件时用）：连接 U4 ROM → 检查并烧写 3.3V flash eFuse（已为 `1/1/1` 时自动跳过 commit，不会重复烧写）→ 用 `flasher_stub` 把 `u4_fw/u4_essl_slave.bin` 写到 `0x0` 并做 MD5 校验 → 释放 strapping 复位启动 U4 → ESSL Wi-Fi 扫描。全流程约 **45s**（其中 UART 230400 固件下载约 38s）。成功后如果确认不再需要烧录，可改回 `false` 加快日常开机。
- 日志 TAG 为 `U4_ESSL_DEMO`。**U4 不使用 `esp_wifi_remote` / `esp_hosted` 组件**，Wi-Fi 扫描在 U4 本地固件 `u4_essl_slave` 中执行。
- 修改该常量后重新编译烧录 P4（`<P4串口>` 按本机实际端口替换，例如作者的机器是 `COM14`）：
  ```bash
  idf.py -p <P4串口> build flash
  ```

### 2. eFuse 烧写原理（不可逆，新芯片才需要）

程序通过 `esp_loader` 读取并烧写以下三个 eFuse 位为 `1`（对应 `espefuse.py --chip esp32 set_flash_voltage 3.3V` 设置的位）：

- `ESP32_EFUSE_XPD_SDIO_FORCE`、`ESP32_EFUSE_XPD_SDIO_REG`、`ESP32_EFUSE_XPD_SDIO_TIEH`

烧后 `VDD_SDIO` 永久锁定 3.3V，不再受 `GPIO12/MTDI` 电平影响，DAT2 上拉可保留。程序在 commit 后带读回校验并做一次复位重连，确保后续 flash 刷写也处于 3.3V 电压下（读回失败会直接报错返回，不会继续刷写）。

### 3. UART 下载进入条件（关键）

经典 ESP32 ROM Joint Download Boot 要求复位释放瞬间满足 **`U4_IO0 = 0` 且 `U4_IO2 = 0`**：

- `U4_IO0`（U4 GPIO0，pin 23）由 P4 `GPIO2` 推挽驱动拉低（其外部 R7 10kΩ 上拉不能压过 P4 推挽低）；
- `U4_IO2`（U4 GPIO2，pin 22）同时是 SDIO `DAT0`，连接 P4 `GPIO18` 并有 47kΩ 上拉（R13）——仅靠 P4 GPIO2 不够，`initU4SerialPort()` 会先通过 `gpio_config` 把 **P4 `GPIO18` 强驱动为低**并一直保持，再由 `esp_loader` 切换 `EN/BOOT` 复位进入下载模式；
- 烧录完成后 `bootU4AndReleaseUart()` 先把 `GPIO18` 释放为输入（交还 SDIO 总线与 47kΩ 上拉），在 **EN 复位之前**把 `U4_BOOT` 拉高，再复位 U4（EN 脉冲低约 100ms 后拉高），并保持引脚 ≥5ms 满足 strapping 保持时间 `tH`（ESP32 要求最小 3ms）后切回 115200 转发日志。正常启动日志形如 `boot:0x13 (SPI_FAST_FLASH_BOOT)`（bit0x10=GPIO0=1、0x08(GPIO2)=0，符合 SPI Boot 条件）；
- 烧录波特率先用 115200 握手，再通过 `esp_loader_change_transmission_rate()` 提升到 **230400**，block size `1024 B`。

### 4. 更换 / 编译新的 U4 固件镜像

**前提**：编译产物 `u4_essl_slave.bin` 是把 `bootloader(0x1000) + 分区表(0x8000) + otadata(0xd000) + app(0x10000)` 按偏移拼好的**整包合并镜像**，因此写入地址是 **`0x0`**（经典 ESP32 bootloader 在 `0x1000`）。**不要只拿这个合并文件写到 `0x10000`**（会把 bootloader 写进 app 分区）。app 末地址不能超过 `u4_essl_slave/partitions.csv` 中 `ota_0` 分区大小（`0x1c0000`）。

以下命令默认当前工作目录为 **`demo/`**（路径全部用正斜杠，避免 Windows 反斜杠在 bash 中被转义）：

- **Git Bash / Linux / macOS**：

  ```bash
  # 1. 编译 U4 固件（esp32 target），构建目录放在 demo/build 下
  cd u4_essl_slave
  idf.py -B ../build/u4_essl_build set-target esp32 build

  # 2. 合并成单镜像并覆盖 demo/u4_fw/u4_essl_slave.bin
  cd ../build/u4_essl_build
  python -m esptool --chip esp32 merge_bin -o ../../u4_fw/u4_essl_slave.bin \
    0x1000 bootloader/bootloader.bin \
    0x8000 partition_table/partition-table.bin \
    0xd000 ota_data_initial.bin \
    0x10000 u4_essl_scanner.bin
  ```

- **Windows PowerShell**（在 `demo/` 下依次执行，PowerShell 不要用反斜杠 `\` 续行）：

  ```powershell
  Set-Location u4_essl_slave
  idf.py -B ../build/u4_essl_build set-target esp32 build
  Set-Location ../build/u4_essl_build
  python -m esptool --chip esp32 merge_bin -o ../../u4_fw/u4_essl_slave.bin 0x1000 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0xd000 ota_data_initial.bin 0x10000 u4_essl_scanner.bin
  ```

3. **内嵌 C 数组注意事项**：
   - `main/CMakeLists.txt` 使用 `create_resources()`（`bin2array.cmake`）在 **CMake 配置期**把 `u4_fw/` 下的文件转成 C 数组 `u4_fw_bin.c`（符号名由文件名变换而来：`u4_essl_slave.bin` → `u4_essl_slave_bin`、`_size`、`_md5`）。因此**文件名必须保持 `u4_essl_slave.bin`**，且 `u4_fw/` 目录里**只放这一个 bin**（不要放 `.bak` 或旧版备份 bin，否则也会被打包进 P4 rodata）。
   - 仅执行 `idf.py build` **不会**重新扫描 `u4_fw/`。替换 bin 后回到 `demo/` 必须执行重新配置并烧录 P4：

     ```bash
     idf.py -p <P4串口> reconfigure flash
     ```

   - 确认 `u4_essl_demo.cpp` 中 `U4_ENABLE_UART_FLASH = true`，烧录 P4 后在启动日志核对 `开始烧写 U4 ESSL 固件 (xxx B, MD5=...)` 中的字节数和 MD5 与 `u4_fw/u4_essl_slave.bin` 文件 MD5 一致（例如 `python -c "import hashlib;print(hashlib.md5(open('u4_fw/u4_essl_slave.bin','rb').read()).hexdigest())"`）。
4. **P4 侧 Flash / 分区容量前提**：U4 合并固件内嵌在 P4 固件中（当前约 735KB），P4 业务代码本身还包含 UI 字库与音频解码器。本工程 `sdkconfig.defaults` 配置 P4 Flash 为 **16MB**、`partitions-16MiB.csv` 中 `factory` 分区为 `0x1F0000`（约 1.94MB）。本板对应 P4 型号为外接 16MB Flash 的方案（原理图 `U5 W25Q128JVPIQ`），换用其他 Flash 容量的 P4 模组/板卡时请同步调整分区表与 `sdkconfig.defaults`。

### 5. 外部 USB-TTL 手动救砖方法（备用，非默认路径，先读电气安全警告）

> **⚠️ 电气安全警告（乱短接可能损坏 P4 IO）**
> - U4 与 P4 在板子上**共用 `VCC` 电源轨**，且 P4 运行本程序时把 **`U4_EN`（P4 GPIO3）和 `U4_BOOT`（P4 GPIO2）驱动为推挽高电平**、`GPIO37` 驱动 `U4_RXD`。**绝不能在 P4 推挽高输出时把 `U4_EN` 或 `U4_IO0` 用跳线直接对地短接**，也不能让 USB-TTL 的 TX 与 P4 的 GPIO37 同时往 `U4_RXD` 输出电平（驱动争用/短路）。
> - **推荐安全做法**：先用 P4 的 USB-Serial-JTAG 口执行 `idf.py -p <P4串口> erase-flash` 擦除 P4 固件（或烧入一个把 GPIO2/GPIO3 配成输入高阻的固件），**复位 P4 后用万用表测量 `U4_EN`、`U4_BOOT`、`P4_TX` 对地电压**确认 P4 侧没有输出高电平（处于输入/弱上下拉状态，且 `U4_IO0` 上拉能正常到约 3.3V）后，再接入外部 **3.3V 电平** USB-TTL。若板子方便断开 P4 与 U4 之间的 EN/BOOT/RXD 隔离，物理断开则更稳妥。
> - 确认安全后接线：USB-TTL GND → GND，TX → U4 `U0RXD (pin 40)`，RX → U4 `U0TXD (pin 41)`（旁边 `TP1/TP2` 测试点即这组串口网络，接入前同样要确认无其他强驱动源）。进入下载需复位瞬间 `U4_IO0=0` 且 `U4_IO2(DAT0)=0`：可用临时短接线把 `U4_IO0` 和 `DAT0`（SD2_D0）对地，拉低 `U4_EN` 再松开（或先断电上电），**松开 `U4_EN` 后移除 `U4_IO2/DAT0` 短接，`U4_IO0` 在连接上 esptool 后可一并松开**，正常启动时务必移除全部对地短接。

命令示例（镜像文件为 `demo/u4_fw/u4_essl_slave.bin`，合并镜像从 `0x0` 写）：

```bash
python -m esptool --chip esp32 -p <USB_TTL串口> write_flash 0x0 u4_fw/u4_essl_slave.bin
# 若为新芯片且未烧 3.3V flash eFuse（确认芯片确为 U4WDH 后执行，不可逆）：
python -m espefuse --chip esp32 -p <USB_TTL串口> set_flash_voltage 3.3V
```

`set_flash_voltage 3.3V` 与自动流程烧的是同三个 `XPD_SDIO` 位；烧完 eFuse 后重新复位一次再烧固件。手动救砖完成后移除所有跳线，恢复正常供电即可。

## U4 网卡测试记录（ESSL 方案，已通过 AP 扫描）

### 1. 方案演进（重要）

- 初始方案为 `esp_wifi_remote` + `esp_hosted`（2.13.1）。上板确认 eFuse 烧写、U4 固件烧录与 MD5 均成功，U4 也能启动 `ESP-Hosted-MCU Slave FW 2.13.1` 并 `Start Data Path`；但随后首笔 **CMD53 数据读持续失败 `0x107`**。
- 排查过程已排除接线与配置：原理图核对引脚全部一致；交叉测试了 1-bit / 4-bit、时钟 400 kHz / 4 / 20 / 40 MHz、OPEN_DATA_PATH 后加 50 ms 延时、开启 P4 内部上拉、精简 `host.flags`、主机与从机同时切 packet 模式，均复现。
- 打开 SDMMC DEBUG 日志后精确定位到（关键日志行摘录）：
  - `process_data_status: error 0x107 (status=00008008)`：首笔 CMD53 寄存器读出现 **EBE（End Bit Error）**；
  - `len_from_slave: 50` 后补读 512B 出现 `status=00000208`：**DTO（Data Timeout）**。
- 参考另一个同为 P4 + U4WDH + Slot1 的已验证工程经验，切换为 **ESSL（`esp_serial_slave_link`）+ 自定义轻量链路协议 + U4 本地 Wi-Fi 扫描**，一次上板即完成链路握手。

### 2. 最终实现结构

- **U4 固件工程**：`demo/u4_essl_slave/`（独立 `esp32` target，4MB flash，关闭 BT，Wi-Fi 启动后运行时限制最大 TX 功率为 10 dBm（`esp_wifi_set_max_tx_power(40)`，编译期 Kconfig 默认值仍为 20 dBm），已随本仓库版本管理，详见其自带 `README.md`）。
  - `main/sdio_link.c`：`sdio_slave` `SDIO_SLAVE_SEND_PACKET` 模式、`recv_buffer_size = 1032`、事件队列 + `sdio_slave_send_queue` + `sdio_slave_send_host_int(0)`。
  - `main/main.c`：解析 `HELLO / WIFI_ENABLE / WIFI_SCAN_START / WIFI_DISABLE`，在 U4 本地执行 `esp_wifi` STA 扫描，回传 `READY`、`WIFI_STATE` 与每条 `WIFI_SCAN_RESULT`（最多上报 16 个非空 SSID，扫描完成后再发 `state=ON` 作为结束标志）。
- **P4 侧模块**：`main/APP/U4_ESSL_DEMO/`（`u4_essl_demo.cpp` + `u4_link_protocol.h`）。
  - UART 部分基于 `esp-serial-flasher`：默认只做 eFuse 只读检查（`checkU4EfuseReadOnly()`），不烧 eFuse、不烧固件；烧写函数 `burnFlashVoltage3V3()` / `flashU4Firmware()` 完整保留在 `U4_ENABLE_UART_FLASH=true` 分支。
  - 释放下载 strapping 后等待 1.5s 打开 Slot1：`4-bit`、**40 MHz**（`ESSL_SDIO_FREQ_KHZ = 40000`，与 SD Slot0 同为 `host_div=4/card_div=0` 避免跨槽重配分频）、`input_delay_phase = SDMMC_DELAY_PHASE_1`（+6.25ns 采样相位对齐）、`flags = 4BIT | ALLOC_ALIGNED_BUF`、`SDMMC_SLOT_FLAG_INTERNAL_PULLUP`、`d4..d7=NC`、`cd/wp=NO_CD/NO_WP`，`essl_sdio_init_dev(recv_buffer_size=1032)` + `essl_init`。
  - 循环 `essl_wait_int` + 清中断 + `rx_poll` 流解析，发送 `HELLO` → `WIFI_ENABLE` → `WIFI_SCAN_START`，收集 AP 后打印结果。
- **任务注册**：6 个基础任务从 `main/APP/FREERTOS_DEMO/freertos_demo.cpp` 统一注册（`message_task`、`board_ui_task`、`u4_essl_demo_task`、`u4_slave_monitor_task`、`key_test_task`、`periph_test_task`）；另有 `usb_sd_svc` 与 `audio_player` 在 `periph_demo()` 中启动。P4 主机侧不再依赖 `esp_wifi_remote` / `esp_hosted` / `wifi` 本地协议栈（`main` 组件虽因头文件包含在 `PRIV_REQUIRES` 保留 `esp_wifi`，但 Wi-Fi 扫描只在 U4 上运行）。
- **从机固件再生成与合并**：见上方《U4 eFuse 与固件烧录方法》第 4 节。

### 3. 上板实测记录

测试环境：IDF v6.1.1，P4 固件经 USB-Serial-JTAG（作者机器枚举为 `COM14`，VID_303A&PID_1001）烧录；ESSL 组件使用仓库内置 `components/Middlewares/esp_serial_slave_link`（源自 ESP-IDF v5.5.4 `esp_serial_slave_link` 的 vendor 副本，补齐了 IDF 6.1.1 所需的 `esp_driver_sdmmc`/`esp_driver_spi` 依赖与 `esp_heap_caps.h` 头文件以离线编译）。

- U4 合并固件：`u4_fw/u4_essl_slave.bin`，大小 `752736 B`，MD5 `6e7c6c1956cbfa08830d82ca2165fcc9`（已提交到仓库）。
- 注：下段为改名前的历史烧录实测日志（当时 TAG 为 `U4_REMOTE_TEST`、镜像名为 `u4_remote.bin`，对应功能即现在的 ESSL 固件）。单次上电全流程约 45.7s（其中 UART 230400 烧录约占 38s）；默认 `U4_ENABLE_UART_FLASH=false` 已关闭该烧录阶段，只做秒级 eFuse 只读检查后启动：

  ```text
  I (3109) U4_REMOTE_TEST: U4 eFuse 当前值: XPD_SDIO_FORCE=1, XPD_SDIO_REG=1, XPD_SDIO_TIEH=1
  I (3109) U4_REMOTE_TEST: U4 flash 电压已固化为 3.3V，跳过烧写
  I (41374) U4_REMOTE_TEST: U4 remote 固件烧写完成且 MD5 校验通过
  I (42255) U4_REMOTE_TEST: U4: I (496) u4_link: SDIO slave ESSL link ready (packet mode, max_pkt=1032)
  I (43011) U4_REMOTE_TEST: ESSL 链路初始化完成
  I (43011) U4_REMOTE_TEST: 开始通过 ESSL 链路做 AP 扫描
  I (43014) U4_REMOTE_TEST: 收到 U4 READY (protocol v1)
  ...
  I (45664) U4_REMOTE_TEST:   AP[1]: SES_WIFI  RSSI=-57  AUTH=4
  I (45664) U4_REMOTE_TEST:   AP[2]: phh  RSSI=-66  AUTH=3
  I (45664) U4_REMOTE_TEST:   AP[3]: 小福  RSSI=-75  AUTH=3
  I (45669) U4_REMOTE_TEST:   AP[4]: MIFI-146211  RSSI=-81  AUTH=3
  I (45680) U4_REMOTE_TEST: U4 网卡扫描完成，发现 4 个 AP
  I (45686) U4_REMOTE_TEST: ========== U4 Remote 网卡测试通过 ==========
  ```

- 射频扫描条数随环境波动：早期一轮调试中同板曾上报 25 个（协议限报 16 个），上面摘录的那轮实测为 4 个 AP；后续整理目录与增加 `U4_ENABLE_UART_FLASH` 开关后的回归测试再次通过并回传 16 个 AP。`AUTH` 字段为 IDF `wifi_auth_mode_t` 枚举值（3=WPA_PSK，4=WPA2_PSK 等）。
- 已知日志噪声：链路空闲时 `sdmmc_periph: sdmmc_host_io_int_wait ... failed to wait io interrupt` 为 `essl_wait_int()` 周期超时（IDF 底层主动打 ERROR），不影响链路通信。

## 目录结构

```
demo/
├── main/
│   ├── main.cpp                       # app_main：NVS 初始化 + 调 freertos_demo()
│   ├── CMakeLists.txt                 # SRC_DIRS/INCLUDE_DIRS 登记 + create_resources 内嵌 U4 固件
│   └── APP/
│       ├── FREERTOS_DEMO/             # 统一注册 6 个基础任务 freertos_demo()
│       ├── LCD_TOUCH_DEMO/            # 板级接线 + 初始化顺序（导出共享 I2C/屏/触摸句柄）
│       ├── U4_ESSL_DEMO/              # U4 eFuse 只读检查 / UART 烧录 + ESSL 网卡扫描（u4_link_protocol.h）
│       ├── PERIPH_DEMO/               # PMIC/KEY/SD/CS43131/MIC 接线 + 全外设测试 + 多击按键逻辑（向 UI 提供快照/请求接口）
│       ├── BOARD_UI/                  # 中文仪表盘 UI + 播放器页 + 屏检页 + 触摸交互（无 LVGL，1bpp 字库）
│       ├── PLAYER/                    # SD 音乐播放器（MP3/FLAC/WAV 解码、播放队列、DAC 会话锁、USB 静默握手）
│       └── USB_MSC/                   # USB MSC 仲裁服务（FATFS 卸载/重挂、TinyUSB MSC 裸块共享、热插拔恢复）
├── components/
│   ├── BSP/
│   │   ├── MYIIC/  MYDSI/  MYLDO/  MYI2S/      # 总线/电源驱动（句柄仅在对象内部管理）
│   │   ├── LCD/  TOUCH/                       # 屏与触摸设备驱动
│   │   └── AXP2101/  KEY/  SD/  CS43131/  MIC/  # 五个外设驱动（.hpp/.cpp + README）
│   └── Middlewares/                   # 第三方库（各自保留许可证与上游说明）
│       ├── esp_lcd_co6300/            # 含本地 read ID 超时降级补丁
│       ├── esp_lcd_touch/
│       ├── esp_lcd_touch_cst3530/
│       ├── esp-serial-flasher/        # P4 经 UART 检查/烧写 U4 eFuse 与固件
│       └── esp_serial_slave_link/     # ESSL（SDIO 链路协议库，离线 vendor 版本）
├── u4_essl_slave/                     # U4 侧 ESSL Wi-Fi 扫描固件源码（esp32 target，独立工程，含 README）
├── u4_fw/u4_essl_slave.bin            # 内嵌的 U4 合并固件（被 create_resources 转成 C 数组）
├── tools/
│   ├── gen_ui_font.py                 # 生成 BOARD_UI 的 1bpp 点阵字库（默认用随仓 OFL 字体）
│   └── fonts/                         # NotoSansSC-VF.ttf 及 SIL OFL 1.1 许可证（随仓分发，免装系统字体）
├── docs/                              # 代码风格指南参考
├── CMakeLists.txt                     # EXTRA_COMPONENT_DIRS 登记 Middlewares
├── sdkconfig.defaults                 # 16MB Flash、PSRAM、LDO 电源树与 TinyUSB MSC 默认配置
├── partitions-16MiB.csv               # P4 自定义分区表（factory 0x1F0000）
└── dependencies.lock                  # esp_tinyusb 3.0.1 / esp_audio_codec 2.6.2 等精确依赖锁定
```

开源许可证见 [`../LICENSE`](../LICENSE)（Apache-2.0；若单独把 `demo/` 目录作为仓库根发布，请将该 LICENSE 一并放到仓库根目录）。第三方组件与字体的许可证随各自目录附带。

## 全外设测试程序（`PERIPH_DEMO`）说明与验收清单

6 个基础任务统一在 `freertos_demo()` 中注册：`message_task`、`board_ui_task`、`u4_essl_demo_task`、`u4_slave_monitor_task`、`key_test_task`、`periph_test_task`；随后 `periph_demo()` 初始化完外设时会再启动 `usb_sd_svc`（栈 12KB，prio 4，Core 0）与 `audio_player`（栈 32KB，prio 5）两个任务（以及 TinyUSB 协议任务）。

初始化顺序（`lcd_touch_demo()` → `periph_demo()`）：
`ESP_LDO_V04=1.8V` → 触摸 I2C0（GPIO28/29）→ `Axp2101`（同总线加挂 100kHz 器件，确认 ALDO1=1.8V、ALDO3=3.3V）→ 等待 30ms 电源稳定 → `KEY(GPIO13)` → `SD(Slot0)` 首次挂载 → 音频 I2C1（GPIO50/51 @100kHz）→ `CS43131` 复位/ID/晶振 → CS43131 I2S1 TX → MIC I2S0 RX。

烧录上板后的验收清单：
1. **U4 eFuse 与固件烧写关闭（默认 false 路径）**：日志依次出现 `U4_ENABLE_UART_FLASH=false，固件烧写已关闭，仅执行 eFuse 只读检查`、`U4 eFuse 只读检查: XPD_SDIO_FORCE=1, XPD_SDIO_REG=1, XPD_SDIO_TIEH=1`、`U4 eFuse 检查通过: flash 电压已固定为 3.3V（未执行烧写）` 与 `U4 已释放下载模式并复位启动`，随后约 6~8s 内打印 `U4 ESSL Wi-Fi 网卡测试通过`（无 38 秒固件下载过程；若偶发走兜底分支看到 `U4 已直接复位启动（未执行 UART 烧录）`，则该次跳过了 eFuse 读取但仍可直接启动 U4）。
2. **AXP2101**：`[PMIC] 测试通过`，ALDO1 回读 `1800mV` ON、ALDO3 回读 `3300mV` ON，ID=`0x4A`，系统不重启不掉电（DCDC1 未动）。
3. **KEY（松开才响应，含多击手势）**：按下瞬间不触发任何业务；短按并在 <3.5s 内松开后进入 **500ms 多击窗口**：窗口内只单击 1 次 → 仪表盘计数 +1 并播放提示音；连击 2 次 → 仪表盘/播放器页切换；连击 3 次 → 进出 USB 磁盘模式（均不播提示音）。持续按住 ≥3.5s 后松开返回 `KEY_EVENT_IGNORED_LONG` 不触发业务；接近 4s 触发 PMIC 硬件关机属于预期保护行为。上电开机时持续按住开机键松开，不会误触发单击。
4. **CS43131**：日志 `找到 CS43131 @0x3x`、`板上晶振起振就绪`；开机自检播放约 1.2s 的 1kHz 正弦提示音（音量 40%），仪表盘页单击松开（等 500ms 窗口后）再播约 1.2s 提示音（触摸 `[试听 1kHz]` 按钮为约 600ms 试听音），结束后 `asp_irq` 无 `0xF8` 错误位。若后续更换晶振导致音调偏差，修改 `periph_demo.cpp` 顶部 `CS43131_MCLK_FREQ_HZ` 为 `24576000` 或 `22579200` 后重新 `build flash`（采样率与 `xtal_bias_reg` 由业务层自动跟随）。若晶振不起振，可在驱动 README 查 `xtal_bias_reg` 或确认 `xtal_is_crystal`（有源钟直送 XTI 时改 false）。
5. **SD 卡**：插入 FAT32 卡（ALDO3 供电）后日志打印卡名、容量 MiB、根目录列表，并输出 `[SD] 文件写入→读回→删除测试通过`（测试文件 `/sdcard/p4_periph_test.txt` 用完即删）；拔出时打印卸载日志，再插入约 2s 内自动重挂并做一次完整测试；已挂载稳态期间不重复写测试文件、不刷目录日志。无卡时每 2s 仅读检测脚静默轮询，不影响其他外设。
6. **MIC**：打印 L/R 两路 `peak` 与 `avg`，对麦克风说话或敲击外壳可看到数值明显变化；左右均值可判断 ZTS6672 实际绑在哪个声道。

### 实板自测记录与最新状态

上电后自动自检一次性全通过（无重启、无断言、未烧录 U4 固件）：

| 外设 | 实测结果 |
| --- | --- |
| U4 eFuse 与 ESSL | `1/1/1` 只读检查通过（未写 eFuse/flash），约 2.5s 释放启动 U4，6.7s 内 ESSL 扫描到 **16 个 AP** 测试通过 |
| AXP2101 | `ID=0x4A`，VBUS=1、BAT=1、电量 100%，`ALDO1=ON 1800mV`、`ALDO3=ON 3300mV`，测试通过（DCDC1 未动） |
| SD 卡 | Slot0 4-bit 挂载 `SD32G`（29512 MiB）成功，正确列出卡内原有文件；文件写入→读回→删除通过，与 U4 ESSL（Slot1）并行无干扰 |
| CS43131 | I2C 地址 `0x30`，ID `43 13 10`；已按原理图更正为 **24.576MHz** 晶振 + **48kHz** 采样率；耳机检测极性已实测修正为 **`hp_detect_invert=true`**（`0xD0000=0xE4`：未插耳机时 `0xD0001=0x20` 未插入，修正前误报插入 `0x40`） |
| MIC (ZTS6672) | 16kHz 立体声 slot 采样：左时隙有有效信号（如首轮 `L peak=392 avg=298`，后续周期 `peak` 约 157~206、`avg` 约 94~103），右时隙全 0。注：原理图设计为左右两颗 ZTS6672，本测试板右时隙未测到有效数据（右麦装配/焊接/SELECT 状态留待硬件排查），默认 `stereo_out=true` 可同时观测两路 |
| KEY | 初始化正常（GPIO13 低有效、30ms 消抖、3500ms 长按保护）；物理按键按压/松开动作留待用户上手确认 |

后续修复与实测更新：
- **LCD 显示**：焊接修复后 DBI 读回 `LCD ID: 33 12 00`，`board_ui_task` 正常进入中文仪表盘（35 秒稳态无重启、无显示报错）。
- **CS43131 晶振与耳机检测**：按原理图 `X5` 改为 **24.576MHz 晶振 + 48kHz 采样率**（`asp_irq=0x00` 无错误）；耳机检测极性改为 `hp_detect_invert=true` 后，**未插耳机实测 `耳机插入检测=0`**（此前误报为 1）。
- **触摸**：如上节所述，`0x58` 在 I2C 总线上 NACK、`TP_INT` 恒低，待硬件测量定位供电/复位/排线后复测触摸按钮与屏检页切换。

## 屏幕 UI（`BOARD_UI`）与重焊后目视检查指南

为替代原来的简单彩条任务，默认屏幕任务已切换为 **`board_ui_task`**（原 `lcd_touch_demo()` 仍负责屏/触摸/VDDIO_6 硬件初始化与共享 I2C 创建，`lcd_touch_task` 源码保留但默认不注册）。

特点：
- **不依赖 LVGL**：直接在 PSRAM 里用 729KB 全屏帧缓冲绘制 RGB888 图形后一次 `draw_bitmap` 推送，避免半帧撕裂；MIC 电平条单独局部刷新（80ms 一次）保证跳动顺滑。
- **中文点阵字库**：`tools/gen_ui_font.py` 使用随仓库分发的 **Noto Sans SC 开源可变字体（SIL OFL 1.1）** 预生成 1bpp 点阵（`ui_font_data.cpp`，16×16 汉字字重 500 共 **6779 个汉字/符号** + ASCII，24×24 标题汉字 51 个），UI 中文标签与 U4 扫到的**中文 Wi-Fi SSID** 都能直接显示；字体文件及许可证位于 `tools/fonts/`，**不再使用受商业授权的 SimHei/Consolas**，也无版权问题。如需重生成运行 `python tools/gen_ui_font.py`（需 Python 安装 Pillow；默认读 `tools/fonts/NotoSansSC-VF.ttf`，也可 `--font` 指定其他字体文件）。
- **单线程硬件访问原则**：UI 任务只做画屏和读触摸，不直接并发访问外设 I2C/I2S；音量加减、静音、试听通过原子请求交给 `periph_test_task` 执行，PMIC/SD/耳机状态由它定期刷新快照。

仪表盘界面分区（262×928 竖屏深色科技风）：
1. 顶栏：标题、运行时长、电池图标与电量百分比。
2. 电源卡（AXP2101）：大号电量百分比与进度条、USB/电池/充电状态、`ALDO1`/`ALDO3` 实际电压回读。
3. 网络卡（U4 ESSL）：AP 数量与 eFuse 3.3V 状态、信号最强的 **4 个 Wi-Fi SSID + RSSI 数值 + 信号格条**（支持中文 SSID）。
4. 音频卡（CS43131 + MIC）：耳机插入状态、音量百分比、可触摸按钮 **`[-]` / `[+]` / `[静音]` / `[试听 1kHz]`**，以及 **MIC 实时电平条**（绿/黄/红分段、平方根刻度、快起慢落，对麦克风说话即可看到跳动）。
5. 存储与按键卡：SD 卡挂载状态、容量与剩余 MB、物理按键单击次数（松开触发）。
6. 底部按钮：**`[亮度]`、`[屏检]`、`[播放器]`** 三键（亮度按 30%→50%→75%→100% 循环调背光；`[播放器]` 进入音乐播放器页，内含返回、音量 `-`/`+`、点音量值静音、上一曲/播放暂停/下一曲、上一页/下一页/重扫与 USB 磁盘切换按钮）。

### 重新焊接后的屏检页操作（专为检查焊接质量设计）
点屏幕右下角 **`[屏检模式]`** 后进入纯画面检查模式，底部两个按钮为 **`[下一种]`** 和 **`[返回面板]`**：
- 也可直接点击屏幕上方大面积色块区切换下一种图案；
- 共 7 种画面循环：**纯红 → 纯绿 → 纯蓝 → 纯白 → 纯黑 → 8 竖彩条 → 32 级灰阶**；
- 每次切换后左上角居中角标显示名称约 **1.2 秒然后自动消失**，方便检查整屏坏点、亮点、暗点、偏色、水波纹/闪烁、色序是否正确（例如红屏纯红、彩条颜色顺序白黄青绿品红蓝黑）以及 MIPI lane 是否有焊接虚连；
- 在仪表盘上点各按钮可顺便验证触摸坐标映射是否准确、按压后松开是否灵敏。

> 提示：当前触摸芯片尚未在 I2C 应答（见上方「LCD / Touch 当前实板状态」），因此屏幕上的触摸按钮在触摸硬件修复前无法触发；仪表盘画面、电池/Wi-Fi/MIC/SD 数据自动刷新、按键物理 GPIO13 联动提示音均可正常使用。若日后屏幕再次无显示，优先检查 MIPI 2.5V（ESP_LDO_V03）、`VCI_EN`（GPIO27）和 `DSI_REXT` 4.02kΩ 下拉。

## 运行行为

1. `app_main` 初始化 NVS 后调用 `freertos_demo()`，由其注册 6 个基础任务并完成 LCD/Touch 与外设硬件初始化（`periph_demo()` 内部再启动 `usb_sd_svc` 与 `audio_player` 任务）。
2. LCD/touch 初始化顺序：`MyLdo::init()`（ESP_LDO_V04 → 1.8V）→ `Lcd::powerOn()` → `MyDsi::init()` + `MyIic::init()` → `Lcd::init()` + `Touch::init()`；`lcd_touch_demo()` 返回的行带缓冲交给 `board_ui_task`（UI 任务在入口释放它，改用 PSRAM 全屏帧缓冲绘制仪表盘）。
3. `u4_essl_demo_task`：默认（`U4_ENABLE_UART_FLASH=false`）经 UART1 只读检查 U4 eFuse 后释放 strapping 正常复位启动 U4，随后打开 SDIO Slot1 ESSL 链路驱动 U4 本地 Wi-Fi 扫描并打印 AP 列表；不调用固件烧录函数。
4. `u4_slave_monitor_task`：在 U4 复位启动后以 115200 波特率读取 UART1 并转发 U4 控制台日志（加前缀 `U4: `）。
5. **LCD 显示与触摸现状**：屏幕已正常显示仪表盘 UI（MIPI DSI 链路已通）；因 CST3530 在 I2C 上暂 NACK（硬件侧排查中），屏幕触摸交互暂不可用，`periph_test_task` 与 `board_ui_task` 的数据展示、PMIC/SD/MIC/CS43131 自检与物理按键联动照常运行。

## 代码约定

- 头文件统一 `#pragma once`，业务入口用 `extern "C"` 包裹。
- 驱动 Config 字段带内联默认值、引脚默认 `GPIO_NUM_NC`；外设总线由业务层创建并注入，驱动内不创建总线句柄；`init()` 幂等。
- 任务配置宏放在文件顶部，任务函数 `static`，`while(1) + vTaskDelay`，任务创建用 `xTaskCreatePinnedToCore` 并检查返回值。
- 日志用 `ESP_LOGI/W/E` + TAG；IDF 配置结构体先 `= {}` 清零再逐字段赋值；大缓冲用 `heap_caps_malloc` 并释放；注释用中文。

## 如何扩展

- 新增驱动：`components/BSP/<大写目录>/` 放 `xxx.hpp` + `xxx.cpp` + `README.md`，在 `components/BSP/CMakeLists.txt` 的 `src_dirs` / `include_dirs` / `requires` 三处登记。
- 新增业务模块：`main/APP/<模块目录>/` 放 `xxx.hpp` + `xxx.cpp`，在 `main/CMakeLists.txt` 的 `SRC_DIRS` / `INCLUDE_DIRS` 中登记。

## 编译与烧录

前提：ESP-IDF **≥ 6.1**（开发实测版本 **v6.1.1**），目标芯片 **ESP32-P4**（`sdkconfig.defaults` 已锁定 16MB Flash 与 `partitions-16MiB.csv`）；P4 烧录口为板载 USB-Serial-JTAG（Type-C `USB1P1_N/P`，即 P4 `GPIO24/GPIO25`，注意 Type-C 正插/反插方向，见上文「硬件 USB 通道与接线」）。

```bash
cd demo
idf.py set-target esp32p4        # 首次使用，生成/切换芯片目标
idf.py build
idf.py -p <P4串口> flash monitor # 作者实测机器 USB-Serial-JTAG 枚举为 COM14，请替换为本机实际串口号
```

**发布前编译验证参考**（IDF v6.1.1 干净外部构建目录实测，未改动本机 `sdkconfig`）：`base_project.bin` 大小 **1,241,616 B（`0x12f210`）**，`factory` 分区（`0x1F0000` = 2,031,616 B）剩余 **790,000 B（`0xc0df0`，约 39% 空闲）**。

注意事项：
- **不要同时开多个 `idf.py monitor` 窗口**：残留的 `idf_monitor` 子进程会独占串口导致后续 `flash` 报 PermissionError。
- **修改 U4 固件并重合并 `u4_fw/u4_essl_slave.bin` 后**，必须执行 `idf.py -p <P4串口> reconfigure flash` 并确保 `u4_essl_demo.cpp` 中 `U4_ENABLE_UART_FLASH = true`，才能把新镜像刷进 U4；仅 `build` 不会重新生成内嵌 C 数组（详见上文第 4 节）。
- 若只想快速烧录 P4 调试代码而不重新下载 U4 固件，保持默认 `U4_ENABLE_UART_FLASH = false` 即可（约 6~8 秒完成 eFuse 只读检查 + 启动 U4 + ESSL 扫描，前提是 U4 eFuse 已固化 3.3V 且 U4 flash 内已有固件）。
