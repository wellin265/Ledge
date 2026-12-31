# s31 — 长条屏交互终端（ESP32-S31 + LVGL 9.4）

基于 **ESP-IDF v6.1.1、LVGL 9.4、esp_lvgl_port 2.8** 的 ESP32-S31 3.48 寸长条屏（172×640，AXS15231B，QSPI）固件工程。目标架构为 **`ui_app_init()` + `components/UI` 的 `UiFramework` 多页面竖屏框架**，当前注册并运行三个页面：

- **工作台（`workbench`）**：Agent 状态与任务日志、待授权倒计时与空闲升级、额度预警、断网/离线队列重发、语音键状态机与 Sheet 弹层交互。
- **正在播放（`playing`）**：曲目信息、进度与队列、音量面板、主题切换及配套动效。
- **UI 检视（`probe`）**：15 组独立样本屏，用真实令牌、真实字体与真实图标核对字号、间距、配色与组件状态，供视觉走查定位令牌，不承载业务逻辑。

> **当前完成度边界（重要）**：
> 1. 三个页面当前消费的是**本地视图模型（VM）与模拟状态数据**（例如工作台的 Agent 五态与队列、正在播放的曲目列表、状态栏的 Wi-Fi/电量显示），**电脑端真实 Agent 通信协议、音频编码/上传、真实音乐流播放尚未接入**。本工程当前重点验收 UI 框架、布局规范、切页手势、Sheet 覆盖层与主题字体的真机表现。
> 2. 源码中仍保留了旧版单页「语音助手」代码（`main/APP/VOICE_AGENT/voice_agent_app.*`、`agent_view.*`、`agent_model.hpp` 等）以及 `main/APP/LCD_TEST/`，但**当前主流程不会进入它们**（主任务调用的是 `lcd_lvgl()` → `ui_app_init()`）。`board_pins.hpp` 因引脚集中定义沿用历史位置放在 `main/APP/VOICE_AGENT/` 下，被 `lcd_lvgl.cpp` 引用，请勿删除。

## 硬件配置

| 外设 | 信号 | ESP32-S31 GPIO | 说明 |
|---|---|---|---|
| LCD | QSPI CLK / CS | GPIO12 / GPIO10 | AXS15231B，172×640，RGB565，QSPI 50MHz（`SPI2_HOST`） |
| LCD | D0 / D1 / D2 / D3 | GPIO11 / GPIO13 / GPIO14 / GPIO9 | 四线数据 |
| LCD | RST / BL | GPIO17 / GPIO16 | 背光高有效，20kHz LEDC PWM；业务层初始化后先设亮度 50% |
| 双 Mic（保留 BSP） | I2S BCLK / WS / SD(DIN) | GPIO7 / GPIO5 / GPIO6 | 两只 ZTS6672，16kHz、32bit slot；原理图网络名为 `I2S_CLK / I2S_WS / I2S_SD`（代码 `kI2sDin=GPIO6`），当前主流程不初始化麦克风 |
| 触摸 | I2C SDA / SCL | GPIO0 / GPIO1 | I2C0，400kHz，地址 `0x3B`（`ESP_LCD_TOUCH_IO_I2C_AXS15231B_ADDRESS`） |
| 触摸 | INT / RST | GPIO15 / 与 LCD_RST 共脚（驱动 `rst_io=NC`） | 坐标配置 `x_max=640, y_max=172, swap_xy=true, mirror_x=true, mirror_y=false` |

- 引脚集中定义在 `main/APP/VOICE_AGENT/board_pins.hpp`，由 `main/APP/LCD_LVGL/lcd_lvgl.cpp` 统一转成各驱动 Config（BSP 驱动 Config 默认引脚为 NC）。
- `components/BSP/` 下还保留了 `AXP2101`、`SD`、`CAMERA`（OV3660）、`WIFI`、`BT`（经典蓝牙 SPP）、`MIC` 驱动，供后续扩展；当前 `lcd_lvgl()` **只初始化 SPI/LCD 与 I2C/触摸**，不初始化 PMIC、SD、摄像头、Wi-Fi、BT 或麦克风。`sdkconfig.defaults` 中保留 BT/Wi-Fi/CAMERA 编译配置供后续扩展，故 `partitions.csv` 将 `factory` 预留为 **8MB**。

## 程序结构与任务模型

```text
app_main()                                      先将 LCD_RST(GPIO17) 拉低保持复位、背光(GPIO16) 拉低熄灭
  │                                              → NVS 初始化 → freertos_demo()
  └─ freertos_demo()
       ├─ voice_agent 任务（临时初始化任务：prio 5 / 栈 24KiB / Core 0，完成后自删）
       │    └─ lcd_lvgl()
       │         ├─ MySpi + Lcd（AXS15231B QSPI 50MHz）→ init()
       │         ├─ MyIic + Touch（I2C0 400kHz）→ init()
       │         │   （Lcd::init 内部：硬复位+SWRESET → 睡眠态厂家序列 → SLPOUT/COLMOD/MADCTL → 预刷黑帧 → DISPON）
       │         ├─ DisplayLvgl.init()              esp_lvgl_port 2.8 + LVGL 9.4，FULL 全刷 + RGB565_SWAPPED，屏幕底色设黑
       │         ├─ setBrightness(50)
       │         └─ ui_app_init(&board)             UiBoardProfile("S31-172x640", 172×640, radiusDu=0)
       │              ├─ UiPageRegistry::add()      workbench(0) / playing(1) / probe(2)
       │              └─ UiFramework::init(cfg) + start()
       │                   ├─ UiFont::init(nullptr)    内嵌 12 个 uia_*.bin 从 Flash 拷入 PSRAM 并建 binfont
       │                   ├─ UiIcon::initEmbedded()   内嵌 icons.bin 拷入 PSRAM
       │                   └─ UiStatusbar::start()     创建 ui_statusbar 任务
       │         └─ 返回 "S31 LVGL 业务启动完成" → voice_agent 任务自删
       └─ message_task（常驻：prio 1 / 栈 3KiB / Core 0）  芯片信息表 + 每 10s 堆占用与任务运行统计
```

初始化完成后的常驻任务：

| 任务名 | 来源 | 优先级 / 栈 | 核 | 职责 |
| --- | --- | --- | --- | --- |
| `lvgl_port`（以 `esp_lvgl_port` 实际任务名为准） | `DisplayLvgl` → `lvgl_port_init` | prio 4 / 6KiB | 不限定（`task_affinity = -1`） | LVGL 定时器与渲染循环（周期 5ms）、QSPI 整帧 flush |
| `ui_statusbar` | `UiStatusbar::start()` | prio 3 / 4096B | Core 0 | 状态栏约 1s 采样与信号去抖（当前为本地模拟/视图状态） |
| `message_task` | `freertos_demo()` | prio 1 / 3KiB | Core 0 | 每 10s 输出 `free_heap`、PSRAM 占用、`vTaskList` / 运行时间统计 |

### 关键目录与文件

| 路径 | 内容 |
|---|---|
| `main/APP/LCD_LVGL/lcd_lvgl.cpp` | 板级总线与 LCD/触摸初始化、LVGL 端口启动、背光设置、调用 `ui_app_init()` |
| `main/APP/UI_APP/ui_app.cpp` | 注册 `workbench` / `playing` / `probe` 三个页面契约并初始化、启动 `UiFramework` |
| `main/APP/UI_APP/PAGE_WORKBENCH/` | 工作台页面（契约/控制器 `page_workbench.*`、视图 `workbench_view.*`、状态与交互 `workbench_ctl.*`、VM `workbench_vm.*`、Sheet `workbench_sheets.*`、语音队列 `voice_queue.*`） |
| `main/APP/UI_APP/PAGE_PLAYING/` | 正在播放页面（控制器/视图/输入/队列等模块） |
| `main/APP/UI_APP/PAGE_PROBE/` | UI 检视台页面（纯样式与组件样本检视） |
| `components/UI/` | 与板型无关的通用 UI 框架（令牌、du 缩放、字体、图标、骨架、手势、磨砂、覆盖层、分页、状态栏），详见 [`components/UI/README.md`](components/UI/README.md) |
| `main/APP/VOICE_AGENT/display_lvgl.*` | LVGL FULL 显示端口（`RGB565_SWAPPED` 软件直出大端像素、`esp_lvgl_port` 默认 flush）与去抖触摸绑定（`lcd_lvgl` 当前在用） |
| `tools/lint_ui_app.py` | UI 静态走查脚本（14 条自动化规则：`python tools/lint_ui_app.py`） |
| `main/APP/VOICE_AGENT/board_pins.hpp` | 板级引脚宏定义（被 `lcd_lvgl.cpp` 复用） |
| `themes/tokens.json` + `tools/gen_ui_tokens.py` | UI 设计令牌源与生成的 `components/UI/TOKENS/ui_tokens_gen.h` |
| `tools/gen_ui_fonts.py`、`tools/gen_ui_icons.py` | 内嵌 UI 字体 binfont 与 A8 图标库生成脚本（产物已提交仓库） |
| `assets/ui/fonts/`、`assets/ui/icons/` | 当前内嵌使用的 `uia_*.bin`、`manifest.json` 与 `icons.bin` |
| `assets/fonts/NotoSansSC-VF.ttf`、`LICENSE-NotoSansSC.txt` | 随仓分发的 OFL 开源可变字体（生成脚本默认输入）及 SIL OFL 1.1 许可证 |

## 显示与中文资源

### 冷上电防花屏时序与 QSPI 整屏刷新约束

本屏 QSPI 驱动只支持从 `(0,0)` 开始的整屏顺序刷新，不能局部窗口写。为消除早期“冷上电花屏、软复位正常”以及局部刷新残留问题，当前实现采用以下完整链路：

1. **入口先拉住复位**：`app_main()` 在 NVS 初始化之前就把 `LCD_RST(GPIO17)` 配为输出低、`LCD_BL(GPIO16)` 配为输出低（关背光），避免 MCU 启动窗口期总线毛刺让面板进入异常状态；`Lcd::init()` 内保持复位后再释放普通 GPIO 占用标记，交由面板驱动接管并做 LEDC PWM 背光（初始占空比 0）。
2. **厂家序列在 SLPOUT 之前下发**：`Lcd::init()` 不走官方 `esp_lcd_panel_init()` 的默认顺序（它会先 SLPOUT 再发厂家序列），而是先做充分硬复位（低 20ms → 高 150ms）与软复位 `SWRESET(0x01)` → 延时 120ms 后，在**睡眠态**逐条发送 `s_init_cmds` 中的 29 条厂家配置命令（含末尾 `0x13` Normal Mode On），随后再单独发 `SLPOUT(0x11)` 延时 200ms、`COLMOD(0x55)` 设 RGB565、`MADCTL` 色彩顺序，最后**预刷一整帧全黑 GRAM** 清掉冷上电随机显存，再发 `DISPON(0x29)` 开显示（代码说明见 `components/BSP/LCD/README.md`）。
3. **LVGL FULL 全屏渲染 + 大端像素软件直出**：`DisplayLvgl` 使用 LVGL `FULL` 模式（`full_refresh=true, direct_mode=false`）+ PSRAM 整屏单缓冲（172×640×2B = 220,160B，`buff_spiram=true`、`buff_dma=false`、panel IO `psram_dma_direct`）。颜色格式为 `LV_COLOR_FORMAT_RGB565_SWAPPED`，由顶层 `CMakeLists.txt` 定义的 `LV_DRAW_SW_SUPPORT_RGB565_SWAPPED=1` 让 LVGL 软件渲染直接输出面板所需大端像素——**不再需要手动交换整屏字节，也避免了 DMA 读取期间改写缓冲**。
4. **默认 flush 与纯黑首屏**：`flush` 直接使用 `lvgl_port_add_disp` 默认回调，DMA 完成通知由 `esp_lvgl_port` 自己注册管理（因此不会再出现早期自定义回调覆盖导致的 `Callback on_color_trans_done was already set...` 告警日志）。`DisplayLvgl::init` 末尾把当前活动屏幕背景设为纯黑防首帧白闪，`lcd_lvgl` 随后把背光设为 50%，再交给 `ui_app_init()` 绘制首屏。

字体 binfont 与图标 blob 在启动时也各自拷贝到 PSRAM 并常驻，运行时直接命中 PSRAM 字形数据。

### 中文字体（12 个内嵌 binfont）

当前界面由 `UiFont` 使用 `assets/ui/fonts/uia_*.bin` 渲染。字号由 `UiFont` 对令牌 `sizeDu` 乘板型 `du`（172×640 下 `duX1000=656`）并做下限 12px 与层级差 ≥2px 求解，得到 `s_px = [22, 16, 14, 12, 12, 12]`；框架为每个像素槽预取 400/500/600 字重，去重后正好对应以下 **12 个文件**（全部已提交仓库）：

| 文件 | 字号 / 字重 | 字符集 | 大小（字节） |
|---|---|---|---:|
| `uia_12_400.bin` | 12px / Regular 400 | 界面档 + GB2312 一级常用字（共 4019 字） | 284,708 |
| `uia_12_500.bin` | 12px / Medium 500 | 界面档（548 字，含 ASCII 与标点） | 39,388 |
| `uia_12_600.bin` | 12px / SemiBold 600 | 界面档（548 字） | 39,888 |
| `uia_14_400.bin` | 14px / Regular 400 | 界面档 + GB2312 一级常用字（共 4019 字） | 350,444 |
| `uia_14_500.bin` | 14px / Medium 500 | 界面档（548 字） | 48,412 |
| `uia_14_600.bin` | 14px / SemiBold 600 | 界面档（548 字） | 48,940 |
| `uia_16_400.bin` | 16px / Regular 400 | 界面档（548 字） | 56,168 |
| `uia_16_500.bin` | 16px / Medium 500 | 界面档（548 字） | 58,616 |
| `uia_16_600.bin` | 16px / SemiBold 600 | 界面档（548 字） | 59,304 |
| `uia_22_400.bin` | 22px / Regular 400 | 界面档（548 字） | 88,436 |
| `uia_22_500.bin` | 22px / Medium 500 | 界面档（548 字） | 92,768 |
| `uia_22_600.bin` | 22px / SemiBold 600 | 界面档（548 字） | 94,780 |

- 12 个 binfont 合计 **1,261,852 字节（约 1.20 MiB）**，4bpp，生成时 `--no-kerning`；构建期由 `components/UI/CMakeLists.txt` 通过 `target_add_binary_data` 链接进 `factory` app 镜像（**不依赖 storage 分区**）。运行时 12 个字形表全部加载进 PSRAM，后续取字直接命中缓存。
- 界面档字符集扫描自 `main/APP/UI_APP`、`components/UI` 的源码**字符串字面量**以及 `themes/tokens.json` 的非 ASCII 字符，外加 ASCII 0x20–0x7E 与固定中文标点。因此修改/新增界面文案后必须重新生成字体，否则新汉字不会出现在界面档（Regular 常用档已含 GB2312 一级常用汉字，Medium/SemiBold 档只含源码已扫描到的字）。
- 字体文件为 SIL OFL 1.1 开源字体 **Noto Sans SC**，可自由随代码再分发（已附 `LICENSE-NotoSansSC.txt`），不含商业字体文件。
- `assets/fonts/ui_*.bin` 与 `tools/gen_fonts.py` 属于保留的旧版 `VOICE_AGENT` 模块：主流程的 `UiFont` 不读取它们；`main/CMakeLists.txt` 保留对旧 bin 的 `target_add_binary_data` 以支持旧模块源码链接，若未来彻底移除旧 `VOICE_AGENT` 业务代码，可连同这些旧 bin 与 `target_add_binary_data` 段一起清理。

## 构建与烧录

### 直接编译烧录（字体 bin 已提交，无需 Node/Python 字库依赖）

环境：ESP-IDF **v6.1.1**，target **`esp32s31`**，16MB Flash（DIO 80MHz），8 线 OCT PSRAM 200MHz。先在本机进入已激活的 ESP-IDF 环境（按你的安装方式，例如运行 `export.ps1` / `export.bat` 或 ESP-IDF 终端），然后在 **`demo/` 目录**执行：

```bash
idf.py set-target esp32s31      # 首次克隆或切换 target 时执行
idf.py build
idf.py -p <串口> flash          # <串口> 替换为实际端口，如 COM6
idf.py -p <串口> monitor
```

`main/idf_component.yml` 固定/约束依赖：`lvgl 9.4.*`、`espressif/esp_lvgl_port 2.8.*`、`esp_lcd_touch ^1.2.1`、`esp_lcd_axs15231b 2.1.*`、`esp_cam_sensor ^2.3.0`。首次构建时组件管理器会按 `dependencies.lock` 拉取依赖（仓库已随附 `dependencies.lock`）。分区表 `partitions.csv` 为 `nvs(0x9000, 0x6000) + phy_init(0xF000, 0x1000) + factory(0x10000, 8MB)`，无 OTA 分区，因此 `idf.py flash` 烧写的 app 包含全部内嵌字体与图标。

### 重新生成字体 / 图标 / 令牌（修改文案、设计令牌或图标后）

字体与图标源文件（`assets/ui/` 与 `assets/fonts/`）均已纳入版本管理，平时 `idf.py build` 不会调用任何 Python 生成脚本。只有当你改了界面文案或样式令牌并想让新字进 binfont 时才需要运行：

```bash
# Python 依赖（生成字体需 fonttools；生成图标需 Pillow；脚本通过 npx 调 lv_font_conv@1.5.3，需安装 Node.js）
python -m pip install fonttools Pillow

# 在 demo/ 目录执行（默认输入随仓 assets/fonts/NotoSansSC-VF.ttf，也可用 --source 指定其他 NotoSansSC VF 路径）：
python tools/gen_ui_fonts.py
python tools/gen_ui_fonts.py --check      # 校验缺字与 TARGETS / CMake / ui_embedded.cpp 三方一致性

python tools/gen_ui_icons.py             # 改图标矢量定义后重新生成 icons.bin（需 Pillow）
python tools/gen_ui_icons.py --check

python tools/gen_ui_tokens.py            # 改 themes/tokens.json 后重新生成 ui_tokens_gen.h
python tools/gen_ui_tokens.py --check
```

字库或图标 bin 更新后执行普通 `idf.py build flash` 即可（`target_add_binary_data` 会跟踪 bin 文件时间戳重新编译链接，若遇旧缓存未刷新可补一次 `idf.py reconfigure`）。

## 分区与构建大小参考

`partitions.csv` 中 `factory` 为 **8MB（`0x800000`）**，16MB Flash 无 OTA（剩余 8MB 当前未分配 app 槽位，可留给后续 OTA/文件系统扩展，改动前请先调整分区表注释与用途）。

以下为本次发布整理时在工程 `build/` 目录执行 `idf.py build` 与 `idf.py size`（IDF v6.1.1）得到的最新实测数据（编译选项或 IDF 小版本不同会有小幅差异）：

- 应用镜像：`s31_lcd.bin` = **2,306,560 字节（`0x233200`）**；8MB `factory`（`0x800000`）剩余 **6,082,048 字节（`0x5cce00`，约 72.50% 空闲）**。
- `idf.py size` 内存摘要（ASCII 化数值）：
  ```text
  Memory Type             Used [bytes]   Used [%]   Remain [bytes]   Total [bytes]
  Flash (.rodata+.text 等)   2212956        -          -                -
    .rodata                  1669720        -          -                -
    .text                    542668         -          -                -
  DIRAM                      116280         23.08%     387464           503744
  LP SRAM                    60             0.18%      32708            32768
  Total image size: 2306144 bytes (.bin may be padded larger)
  ```
- 链接体积说明：链接器 `--gc-sections` 已回收未被当前主流程引用的旧 `VOICE_AGENT` 字体符号，因此旧 `assets/fonts/*.bin` 并未把约 0.6MB 重复计入最终 `.bin`；当前 `.rodata` 主要是 12 个新内嵌字体（约 1.2MB）、图标库（约 0.21MB）与代码常量。
- 编译告警说明：全量构建仅有 1 处来自**未在主流程挂载的旧模块** `main/APP/LCD_TEST/lcd_test.cpp` 的 `esp_lcd_touch_get_coordinates` deprecated 提示（新版 `esp_lcd_touch` 推荐 `esp_lcd_touch_get_data`），不影响链接与运行；另有 IDF Kconfig 自身的十六进制字面量提示，属 SDK 正常输出。

## 上机验收清单

1. **烧录启动（含冷上电 POR）**：完全断电重新上电后串口无 panic / 看门狗重启，日志依次出现 `内嵌字体：12 个 binfont`、`LVGL 9.4.0 显示端口就绪 (172x640, RGB565_SWAPPED, FULL)`、`S31 LVGL 业务启动完成`；屏幕无白闪过渡（预刷黑帧 + 黑底）正常点亮（初始背光 50%），直接显示工作台首屏，无冷启动花屏、上下颠倒、偏色或明显缺字方框，也不应再出现 `on_color_trans_done ... overwritten` 回调覆盖告警。
2. **字体与字重**：工作台标题/正文/按钮中文正常显示，SemiBold/Medium/Regular 字重差异可辨，中英文混排基线正常（注意：Medium/SemiBold 档目前只含 548 字界面档，若新增了未在生成时被扫描到的汉字，这两档可能缺字，需重新生成字体）。
3. **切页与分页指示**：通过框架手势在 **工作台 ↔ 正在播放 ↔ UI 检视** 之间切换，`UiPager` 切页动画与底部/顶部页指示正确，页面内容不被状态栏/手势条遮挡；进入 `正在播放` 页再进入 `UI 检视` 不崩溃、堆不持续上涨。
4. **工作台交互与覆盖层**：点击各状态区/入口能弹出对应 `UiOverlay` Sheet 或 Toast/StatusBanner；模态 Sheet 打开期间禁用切页手势、下拉或点遮罩行为符合 `dismissible` 配置；待授权倒计时与空闲升级等本地状态推进正常（当前为模拟状态，不代表已连电脑）。
5. **正在播放交互**：播放/暂停按钮切换图标与进度推进，队列弹层/音量 Sheet 可正常打开关闭，切到暗/明主题（若入口开启）颜色令牌正确切换。
6. **UI 检视走查**：逐个翻看检视页各样本屏，字号轨道、字重、间距、颜色与磨砂材质与 `themes/tokens.json` 一致；无明显错位或文本溢出。
7. **稳定性**：连续切换页面、打开/关闭 Sheet 运行 5–10 分钟无异常重启；通过每 10s 的 `message_task` 日志观察内部堆、最大连续块与 PSRAM 剩余量基本稳定。

## 已知限制

- **未接真实后端**：电脑端 Agent 协议、音频编码/上传、真实音乐流解码播放未接入当前三页；工作台与正在播放中的文本、进度、Wi-Fi/蓝牙/电量图标状态来自本地视图模型/模拟预设。
- **字库覆盖边界**：12px/14px Regular 覆盖 GB2312 一级常用字（4019 字常用档）；Medium 500 与 SemiBold 600 档仅包含当前源码字符串中的 548 个界面字符，动态长文本若大量出现在这些字重下需要扩充字符集后重新生成。
- **外设未接入当前页**：SD、摄像头、Wi-Fi、经典蓝牙、PMIC、I2S 麦克风/扬声器驱动保留在 `components/BSP/` 中并已参与编译配置，但未在当前三页中初始化或接入真实数据链路。
- **构建期大小**：固件内嵌 12 个新字体（约 1.2MB）与图标库（约 0.21MB），实测 `s31_lcd.bin` 约 2.20MB；`factory` 已预留 8MB（剩余约 72.5%），余量充足。未引用的旧 `VOICE_AGENT` 字体符号会被链接器 GC 回收，但若后续彻底清理旧模块代码与 `main/CMakeLists.txt` 中的旧 bin 嵌入段，源码与构建步骤会更清爽。

## 开源许可

- 工程代码以 **Apache License 2.0** 授权（见上级目录 `../LICENSE`；若将 `demo/` 单独作为仓库根目录发布，请把该 LICENSE 复制到仓库根目录）。
- 内嵌与随仓的 **Noto Sans SC** 字体遵循 **SIL Open Font License 1.1**（`assets/fonts/LICENSE-NotoSansSC.txt`）。
- 第三方依赖组件（`lvgl`、`esp_lvgl_port`、`esp_lcd_axs15231b` 等，由组件管理器下载）与代码内引用的乐鑫/Middleware 组件遵循各自原始开源许可证。
