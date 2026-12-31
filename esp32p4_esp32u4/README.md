# Ledge 小方条：ESP32-P4 + ESP32-U4 音乐播放器 / Wi-Fi 终端硬件工程

本仓库是 **Ledge 小方条** 板级开源工程，主控为 **ESP32-P4**（外接 16MB Flash，PSRAM），搭配一颗 **ESP32-U4WDH**（经典 ESP32 架构，在板上作为通过 SDIO ESSL 驱动的 Wi-Fi 协处理器），配备 2.62 寸 262×928 AMOLED（CO6300，MIPI-DSI）+ CST3530 触摸、AXP2101 PMIC、CS43131 耳机 DAC、双 ZTS6672 数字麦克风、microSD 卡与 Type-C USB（USB-Serial-JTAG 调试口 + USB OTG 高速 U 盘口）。

当前固件实现了：中文信息仪表盘（无 LVGL，自绘 1bpp 中文字库）、PMIC/SD/DAC/MIC 全外设自检、U4 本地 Wi-Fi 扫描、**MP3 / FLAC / WAV SD 音乐播放器**、以及把 microSD 以 **USB MSC U 盘**共享给电脑的资源仲裁（也可纯物理按键操作）。

## 目录说明

```text
esp32p4_esp32u4/
├── demo/          # 可编译的 ESP-IDF 固件工程（主程序、BSP 驱动、U4 固件源码与合并 bin、工具脚本、详细 README）
├── 原理图/        # 板级原理图 PDF（SCH_esp32p4_sch_2026-12-30.pdf）
├── 外壳/          # 外壳结构 3D 模型（STEP）
├── 3d文件/        # 整板/装配 3D 与结构图文件
├── LICENSE        # Apache License 2.0
└── README.md      # 本文件
```

**主要文档入口**：[`demo/README.md`](demo/README.md)（最完整，包含电源树、引脚分配、实板状态、USB MSC 仲裁、音乐播放器、U4 烧录专章、UI 说明与编译步骤）。

## 快速开始（固件）

1. 准备 **ESP-IDF v6.1.1**（或 ≥6.1）环境，进入 `demo/`：
   ```bash
   cd demo
   idf.py set-target esp32p4
   idf.py build
   idf.py -p <P4串口> flash monitor
   ```
2. P4 烧录调试口为板载 Type-C 的 **FS USB-Serial-JTAG**（P4 `GPIO24/GPIO25`，对应原理图 Type-C 一侧 `USB1P1`），与 USB OTG 高速口走不同 PHY 引脚；因为两组触点分别布线，Type-C 线正插/反插会影响电脑枚举出串口还是 U 盘（详见 `demo/README.md`「硬件 USB 通道与接线」）。
3. 本仓库 `demo/u4_fw/u4_essl_slave.bin` 已预置编译合并好的 U4 ESSL 固件；若自己修改并重新合并 U4 固件，注意必须执行 `idf.py -p <P4串口> reconfigure flash` 才能刷新内嵌 C 数组。

## ⚠️ 新芯片 / 复刻硬件必读：给 U4 烧录的铁律

ESP32-U4WDH 内封的是 **4MB 3.3V Flash**，其 `GPIO12(MTDI)` 电压 strapping 引脚与 SDIO `DAT2` 复用，而本板 `DAT2` 有固定 47kΩ 上拉。复刻板或使用全新 U4 芯片时必须牢记：

1. **U4 是经典 ESP32（target `esp32`），不是 RISC-V 芯片**；U4 在原理图上的位号是 **U3**（原理图位号 `U4` 是左声道麦克风）。
2. **全新 U4 第一次上板，务必先把 `demo/main/APP/U4_ESSL_DEMO/u4_essl_demo.cpp` 中的 `U4_ENABLE_UART_FLASH` 改为 `true`**，再烧录 P4 并让它完整跑完约 45 秒烧录（自动固化 `XPD_SDIO_FORCE/REG/TIEH` 3 个 eFuse 并刷入 U4 固件、MD5 校验）。
3. 这三个 eFuse 是 **OTP 一次性烧写、永久锁定 3.3V**，只能用于 3.3V 内封 flash 的 U4WDH。默认 `U4_ENABLE_UART_FLASH = false` 只做只读检查、不烧写，在新芯片上会告警后仍尝试启动，进而 ESSL 失败，属于预期现象。
4. **手动外部 USB-TTL 救砖前必须防止 P4 IO 短路**：P4 运行本程序时把 `U4_EN` 和 `U4_BOOT` 驱动为推挽高，不能直接对地短接。详细安全前置步骤见 `demo/README.md` 烧录章节第 5 节。

## 硬件已知状态摘要（避免踩坑）

- 屏幕（CO6300）已正常点亮；原理图要求 `DSI_REXT`（pin 34）外接 **4.02kΩ** 对地电阻。
- 触摸（CST3530）在本测试板上 I2C 地址 `0x58` 持续 NACK（硬件排查中），因此固件默认提供了 GPIO13 电源键的多击操作兜底（单击提示音/播放暂停、双击切页、三击进出 USB 磁盘模式）。后续触摸硬件修复后触摸按钮即可使用。
- 电源树电压是硬性约束：ESP_LDO_V01=3.3V(Flash IO)、V02=1.8V(PSRAM)、V03=2.5V(MIPI)、V04=1.8V(VDDIO_6 audio IO，必须最先开启，严禁配成 3.3V)；AXP2101 驱动绝不写 DCDC 寄存器，PMIC PWRON 长按约 4s 硬件关机不可被软件拦截。

## 许可证与第三方声明

- 本工程自研代码采用 **Apache License 2.0**（见 `LICENSE`；若只把 `demo/` 单独发布为仓库，请将该 LICENSE 放到其根目录）。
- `demo/components/Middlewares/` 下的乐鑫第三方组件（`esp-serial-flasher`、`esp_lcd_touch`、`esp_serial_slave_link`、`esp_lcd_co6300`、`esp_lcd_touch_cst3530` 等）遵循各自附带的许可证（主要为 Apache-2.0），其中 `esp_lcd_co6300` 和 `esp_serial_slave_link` 带有本工程适配/容错补丁（已在 `demo/README.md` 说明）。
- 音乐播放器使用 `minimp3`（许可证见 `demo/main/APP/PLAYER/minimp3_LICENSE.txt`）。
- 屏幕 UI 中文点阵字库使用随仓附带的 **Noto Sans SC** 字体生成（**SIL Open Font License 1.1**，见 `demo/tools/fonts/LICENSE-NotoSansSC.txt`），无商业字体版权问题。
- 乐鑫芯片数据手册等厂商文档请前往乐鑫官网下载，未随本仓库分发。

## 屏幕资料
- 仓库地址：https://github.com/osptek/display-amoled-3.19inch-262x928.git
