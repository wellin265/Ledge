# UI 框架组件

与板型无关的竖屏 UI 框架：设计令牌、du 缩放、字号求解、骨架、状态栏、页面容器与切页。
框架不出现任何板级常量；换屏只需要换一个 `UiBoardProfile`。

## 目录

| 目录 | 职责 |
| --- | --- |
| `CORE` | 装配入口 `UiFramework`，初始化顺序与视口模拟 |
| `BOARD` | 板型 profile、du 推导、du→像素、逻辑画布、视口 |
| `TOKENS` | 令牌只读访问；`ui_tokens_gen.h` 由 `tools/gen_ui_tokens.py` 从 `themes/tokens.json` 生成 |
| `THEME` | 明暗模式下的令牌色值落到 LVGL 样式 |
| `FONT` | 字号轨道求解 + 字体装配（主流程使用 Flash 内嵌 binfont 拷入 PSRAM，缺失组合回退内置 Montserrat 拉丁字体） |
| `ICON` | 图标：Flash 内嵌的 `icons.bin` A8 位图 blob 拷入 PSRAM，着色走 `image_recolor` 跟随 currentColor |
| `FRAME` | 竖屏骨架：状态栏 / 指示器带 / StatusBanner / Toast 带 / 内容区 / 底部安全边距 |
| `STATUSBAR` | 状态栏：时间 + 信号 / WiFi / 蓝牙 / 电量，1000ms 采样，信号去抖 |
| `GESTURE` | 手势仲裁（分区判定 + 控件声明，tap 归控件、swipe 归导航、Sheet 模态）与按压反馈 `UiPress` |
| `MATERIAL` | 磨砂材质：快照背后画面 + 软件盒式模糊 + 叠底色（LVGL 9.4 没有 backdrop blur） |
| `OVERLAY` | 覆盖层唯一入口：Toast / StatusBanner 推挤内容，Sheet 是唯一覆盖内容的模态层 |
| `PAGING` | 页面容器、切页手势、PageIndicator |
| `PAGE` | 页面契约 `UiPageContract` 与注册表 |

## 换屏适配

1. 业务层传入 `UiBoardProfile{hres, vres, radiusDu, orientation}`。
2. `UiBoard` 推导 `duX1000 = min(hres/refW, vres/refH)`（横屏时基准长宽互换），
   逻辑画布 = 物理分辨率 / du，因此 262×928 与 172×640 两块板共用同一套 du 数值。
3. 所有几何以 du 表达，渲染时 `UiBoard::px(du)` 换算；**不做整体缩放变换**，
   否则位图字体会被放大糊掉。
4. 字号由 `UiFont` 求解：`round(du × 字号)` → 可读性下限 12px → 相邻层级差 ≥2px（尾部 3 级允许合并）。
   262×928（du=1.00）得到 `34/22/17/14/12/12`，172×640（du=0.66）得到 `22/16/14/12/12/12`。
5. 没有第二块屏时，用 `UiFramework::simulate(&profile)` 在现有屏上按另一块板的 profile 渲染，
   视口居中，四周露出真实屏底色，用于验证适配是否成立。

## 字体与图标

本工程 `partitions.csv` **没有 `storage` 分区**，字体与图标全部**内嵌进 app 固件**：
- 字体：`components/UI/CMakeLists.txt` 通过 `target_add_binary_data` 把 `assets/ui/fonts/uia_<px>_<weight>.bin` 链接进固件，链接符号在 `FONT/ui_embedded.cpp` 中登记。
- 图标：`assets/ui/icons/icons.bin` 同样内嵌进固件，运行时装配调用的是 `UiIcon::initEmbedded()`（`UiFramework::init` 内部调用），拷贝 blob 到 PSRAM 后按 `ui_icons_gen.h` 偏移取图。

字体运行逻辑：
- `UiFramework::init` 调用 `UiFont::init(nullptr)`（`nullptr` 表示使用内嵌字体表 `listEmbedded()`；`loadExternal(dir)` 支持外部目录路径的接口保留为预留能力，当前主流程不调用）。
- `UiFont` 按板型 `du` 求解 6 级像素 `s_px` 并保证非合并级 ≥2px 层级差，随后对每一级预取 400 / 500 / 600 三种字重。若目标像素+字重在内嵌表中没有，会**按同字重先向下、再向上找最接近的已内嵌像素**；全部缺失时降级到内置 Montserrat 拉丁字体并在日志中声明（此时无中文字形、字重无法区分）。字重必须真实提供，禁止合成加粗。

### 字体生成与校验

使用 `tools/gen_ui_fonts.py`（不要用旧的 `tools/gen_fonts.py`——后者只服务保留的 `VOICE_AGENT` 旧模块，扫描的目录也是旧目录）：

- 默认使用随仓库分发的 **Noto Sans SC 可变字体 `assets/fonts/NotoSansSC-VF.ttf`**（SIL OFL 1.1，许可证在 `assets/fonts/LICENSE-NotoSansSC.txt`），无需系统安装字体。
- 当前 `TARGETS` 为 **12 组**：`12/14/16/22` 四个像素各配 `400/500/600` 三种字重（对应 172×640 板型 `s_px = [22,16,14,12,12,12]` 去重后的全部组合）；其中 `12_400`、`14_400` 包含 UI 字符 ∪ GB2312 一级常用字（约 4019 字），其余 10 档包含 UI 源码字面量扫描出的界面档字符（当前 548 字，含 ASCII 与固定中文标点）。
- 生成物为 `assets/ui/fonts/uia_*.bin` 与 `manifest.json`，已提交进仓库（`.gitignore` 已用 `!assets/ui/fonts/*.bin` 放行），构建期由 CMake 内嵌到 `factory` app 镜像中，`idf.py flash` 一次烧录即可，无需单独烧 storage 分区。

```bash
python -m pip install fonttools   # 冻结可变字体字重；另需本机有 Node.js / npx（lv_font_conv 由 npx 自动拉取，默认走 npmmirror）
python tools/gen_ui_fonts.py                         # 用随仓默认字体重新生成全部 12 个 binfont + manifest.json
python tools/gen_ui_fonts.py --source /path/to.ttf   # 或指定自己的 Noto Sans SC VF 字体文件
python tools/gen_ui_fonts.py --check                 # 校验字符覆盖 + TARGETS/CMake/ui_embedded.cpp 三方一致
```

字符集扫描目录为 `main/APP/UI_APP`、`components/UI` 和 `themes/tokens.json`：只收源码**字符串字面量**里的非 ASCII 字符（注释不参与）+ `BASE_PUNCT`。所以修改界面文案后请重新运行生成脚本，并用 `--check` 确认不缺字。修改字重档位时务必同步保持 `TARGETS`、`components/UI/CMakeLists.txt` 的 `ui_font_files` 与 `ui_embedded.cpp` 的 `kFonts` 一致（`--check` 也会检查这三处及 `_binary_..._bin_start/end` 链接符号声明）。

图标与令牌修改后同理重新生成：

```bash
python -m pip install Pillow
python tools/gen_ui_icons.py        # 从 docs/ui_specs/design/src/icon_kit.py 栅格化到 assets/ui/icons/icons.bin + ui_icons_gen.h
python tools/gen_ui_icons.py --check
python tools/gen_ui_tokens.py       # themes/tokens.json -> components/UI/TOKENS/ui_tokens_gen.h
python tools/gen_ui_tokens.py --check
```

## 使用

```cpp
UiPageRegistry::add(workbenchContract);   /* 先注册页面 */
UiPageRegistry::add(playingContract);

UiFrameworkConfig cfg;
cfg.board = {.name = "B-262x928", .hres = 262, .vres = 928, .radiusDu = 0, .orientation = 0};
ESP_ERROR_CHECK(UiFramework::init(cfg));
UiFramework::start();                     /* 状态栏采样任务 */
```

页面通过 `UiPageContract` 接入：`build()` 建内容，`onFrame()` 在骨架变化（条件区出现、换板型）时重排。

## 覆盖层

页面不得自建弹窗、遮罩或提示容器，只能走 `UiOverlay`：

```cpp
UiOverlay::toast(UiToastType::Warn, "电量低于 20%");          /* 推挤内容区，同时最多 1 条 */
UiOverlay::banner(UiBannerType::Error, "存储已满", "清理", onClean, user);  /* 常驻，推挤内容区 */
UiOverlay::clearBanner();

UiSheetConfig sheet;
sheet.title = "Agent 状态";
sheet.info = "共 28 条";
sheet.contentHeightDu = 240;
sheet.buildContent = buildAgentList;   /* 框架给容器，内容由页面填 */
sheet.primaryLabel = "允许";
sheet.secondaryLabel = "拒绝";
sheet.onPrimary = onAllow;
sheet.onSecondary = onDeny;
sheet.dismissible = false;             /* 待授权 Sheet：下拉与点遮罩都封死 */
UiOverlay::sheet(sheet);
```

Sheet 同时最多 1 个，打开期间禁用切页手势，页面内容区不重排；
高度按 `12 + 44 + 1 + 内容 + 16 + 48 + 20` 计算并夹在 [200du, 0.6 屏高]。
关闭只有下拉收起与点遮罩两条路（没有关闭按钮）；内容变化后调 `UiOverlay::refreshSheetMaterial()`
重绘磨砂——模糊结果是快照，不会自己跟着变。
