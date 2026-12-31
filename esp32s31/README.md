# Ledge s31：ESP32-S31 长条屏 UI 终端开源工程

本仓库是 **Ledge s31** 长条口播/交互终端的硬件与固件工程：主控为 **ESP32-S31**，配 **3.48 寸 172×640 QSPI 长条屏（AXS15231B，集成触摸）**、PMIC、双 ZTS6672 数字麦克风、microSD 等外设，固件基于 **ESP-IDF v6.1.1 + LVGL 9.4 + esp_lvgl_port 2.8**，当前运行一套自研的 **`UiFramework` 多页面 UI 框架**（工作台 / 正在播放 / UI 检视三个页面）。

## 当前状态速览

- **主流程已切换到 `UI_APP` 多页框架**：`app_main → freertos_demo → lcd_lvgl() → ui_app_init()`，不是早期 README 里的单页「语音助手」界面。
- **当前数据为本地视图模型/模拟状态**：电脑端真实 Agent 协议、语音上传与音乐流播放后端尚未接入；SD / 摄像头 / Wi-Fi / 蓝牙 / PMIC 驱动保留在 `components/BSP/` 中可供扩展，当前页面流程只初始化屏幕与触摸。
- 旧版 `VOICE_AGENT` 单页界面源码仍保留在 `main/APP/VOICE_AGENT/` 下（其中 `board_pins.hpp` 引脚定义仍被主流程引用），方便后续接入真实语音链路时复用。

## 目录说明

```text
esp32s31/
├── demo/          # ESP-IDF 固件工程（主程序、UI 框架、BSP 驱动、字库/图标/令牌生成工具、详细 README）
├── 原理图/        # 板级原理图 PDF（SCH_esp32s31_sch_2026-12-30.pdf）
├── 外壳/          # 外壳结构 3D 模型（STEP）
├── 3d文件/        # 3D / 结构图文件
├── LICENSE        # Apache License 2.0
└── README.md      # 本文件
```

## 快速开始

固件源码与预生成的内嵌字体/图标 bin 都在 `demo/` 下，直接编译**不需要**先装 Node.js 或跑字体脚本：

```bash
cd demo
idf.py set-target esp32s31
idf.py build
idf.py -p <串口> flash monitor
```

详细硬件引脚表、任务模型、三个页面的职责、12 档内嵌字体重建方法（`python tools/gen_ui_fonts.py`）、上机验收清单和已知限制请阅读 **[`demo/README.md`](demo/README.md)**，通用 UI 框架说明见 [`demo/components/UI/README.md`](demo/components/UI/README.md)。

## 许可证

- 工程代码采用 **Apache License 2.0**（见根目录 `LICENSE`）。
- 内嵌 UI 字体与随仓附带的源字体 **Noto Sans SC** 采用 **SIL Open Font License 1.1**（见 `demo/assets/fonts/LICENSE-NotoSansSC.txt`）。

## 屏幕资料

- 仓库地址：https://github.com/osptek/display-tft-3.48inch-172x640.git
