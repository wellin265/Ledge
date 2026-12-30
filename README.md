# Ledge 开源硬件合集（ESP32-P4 + ESP32-U4 / ESP32-S31）

本目录包含两个可独立使用的 Ledge 硬件开源项目，均包含固件源码（`demo/`）、板级原理图 PDF、外壳与 3D 结构文件以及各自的构建说明。

## 项目列表

| 目录 | 项目 | 主控 / 屏幕 | 状态与入口 |
| --- | --- | --- | --- |
| [`esp32p4_esp32u4/`](esp32p4_esp32u4/) | **Ledge 小方条**：音乐播放器 / Wi-Fi 终端 | ESP32-P4 + ESP32-U4WDH（ESSL Wi-Fi 协处理器），CO6300 262×928 AMOLED（MIPI-DSI），CS43131 DAC | 屏幕/音频/SD/USB U 盘已跑通，触摸硬件排查中；详细说明见 [`esp32p4_esp32u4/demo/README.md`](esp32p4_esp32u4/demo/README.md)，**复刻前必读其 U4 eFuse 烧录章节** |
| [`esp32s31/`](esp32s31/) | **Ledge s31**：长条屏 UI 交互终端 | ESP32-S31，AXS15231B 172×640 QSPI 屏（LVGL 9.4） | `UiFramework` 三页框架（工作台/正在播放/UI 检视）真机渲染；当前数据为本地模拟视图模型，后端协议未接入；详见 [`esp32s31/demo/README.md`](esp32s31/demo/README.md) |

## 发布与仓库说明

- **每个子目录均可独立作为 Git 仓库发布**：`esp32p4_esp32u4/` 与 `esp32s31/` 根目录都已各自包含 `README.md`、`LICENSE`（Apache-2.0）和 `.gitignore`。若拆成两个独立仓库，把对应子目录内容复制到新仓库根目录即可；`.gitignore` 已排除 `sdkconfig`、`build/`、`managed_components/` 和 `.workbuddy/` 等本地产物。
- **厂商文档未打包**：乐鑫数据手册、硬件设计指南及音频芯片原厂数据手册 PDF 等第三方版权资料不包含在本开源目录中，请前往原厂官网获取（数据手册文件名与阅读指引已在固件代码注释/README 中标明）。
- **固件开发环境**：推荐 **ESP-IDF v6.1.1**。`sdkconfig` 属于本机生成文件，首次编译由 `sdkconfig.defaults` 生成，请勿把个人 `sdkconfig` 提交进公共仓库。

## 开源许可证

- 自研代码统一采用 **Apache License 2.0**（见根目录及各项目目录的 `LICENSE`）。
- 字库与第三方组件/参考材料遵循各自随附的开源许可证（Noto Sans SC 为 SIL OFL 1.1，minimp3 与乐鑫组件许可证随文件附带）。
