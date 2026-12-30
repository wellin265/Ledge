# Ledge 手持口播器 UI 固件 · 夜间自动迭代进度

> 由定时自动化维护。早上先看本文件，再核对 `git log` 与编译结果。
> 窗口：2026-12-09 23:00 → 2026-12-10 08:00（GMT+8），每小时一轮。

## 项目定位

- **工作目录**：`D:\project\ledge\3.19_amoled`（内层 git 仓库）
- **分支**：`feature/portrait-frame`；起始 HEAD `5e32c61`
- **外层** `D:\project\ledge` 是无关的传感器仿真仓库（`feat/sensor-sim`），不要在里面操作
- 产品：手持口播器 UI（会议录音回放 + Agent 语音摘要播报），**不是音乐播放器**

## ALL_DONE 条件

- [x] D1/D2 覆盖层胶囊初始 HIDDEN + 收起时序修复
- [x] D3 图标占位符替换（Q1 自主决定：A8 位图图标库）
- [x] D4 播放页封面（Q2 自主决定：程序化生成）
- [x] D5 隐藏日志行尺寸修复
- [x] D6 `tools/lint_ui.py` 实现并跑通（14 条全 PASS）
- [x] `gen_tokens.py --check` / `gen_fonts.py --check` / `idf.py build` 全通过
- [x] S9 走查清单整理完毕，上机项逐条列出（69 + 9 项，见 `docs/s9-上机验收清单.md`）
- [x] Q4 文档不一致裁决（已按代码事实修正 docs/09）
- [x] **上机验证**——COM4 掉线，已按用户授权登记为待上机项，不停工（见 `docs/s9-上机验收清单.md`）
- [x] 本文件 ALL_DONE 段写「达成」

## 轮次记录

### 第 1 轮（2026-12-09 23:00–23:23）· 上一会话

方案留痕：读 HANDOVER + docs/09，逐条核对代码后再动手。

- **D1/D2**：读代码确认 band 高度 0 是既定设计（`makeBand()` 靠 `applyLayout()` 落高度，
  `s_bannerH` 初值 0），真正缺陷是 capsule 没加 `LV_OBJ_FLAG_HIDDEN` 且 `s_bannerOpa` 初值 255。
  修法：初始 HIDDEN + 行 opa 落 0 + 收起用一次性 timer 等 300ms 带高归零后再隐藏
  （立刻隐藏会让胶囊在收起途中凭空消失）；收起途中重新拉起会取消待执行的隐藏。
- **D5**：`!shown` 分支跳过 `placeRow`，隐藏行停在 LVGL 默认 130×130。已补几何。
- **手势兜底 bug**（HANDOVER 未记录）：`UiGesture::entryAt()` 几何兜底不查 HIDDEN，
  已 declare 但被隐藏的控件仍会吃点击。已补 `lv_obj_has_flag` 跳过。
- **D3 图标（Q1 自主决定）**：从 `docs/design/src/icon_kit.py` 已有矢量定义栅格化成 **A8 位图**，
  37 图标 × 6 档（16/20/24/28/40/48）= 219 KB。
  - 选 A8 的理由：只带 alpha，填充色全交给 `image_recolor`，天然满足 S1 §5.1「currentColor、禁止多色」。
  - `UiTheme::applyTextColor` 同步写 `image_recolor`，19 处既有着色调用点零改动。
  - **打成单文件 `icons.bin` + 生成索引头**：SPIFFS 按文件收元数据，222 个小文件直接
    `SpiffsFullError`；单 blob 只有 1 个文件。
- **字库瘦身（关键发现）**：`gen_fonts.py` 固定生成 5px×3字重=15 个组合，源码实际只用 8 个
  （`tok::Type::Mega` 只配 `SemiBold`），**7 个白占 658 KB**——这正是图标装不下的原因。
  改为只生成在用组合后 binfont 3,603,176 → 2,929,640 B。
- **D6 `tools/lint_ui.py`**：14 条规则。L20 暴露真实缺口：`UiPageContract` 没有
  `budget.heapBytes` / `budget.imageMaxPx` 字段（文档要求但代码没有），已补字段并让三页声明。

commit：`a77eba6`

### 第 2 轮（2026-12-09 23:23–23:50）· 本轮

方案留痕：先读 `docs/overnight_progress.md` + `git log`，确认 D1/D2/D5/D6 已提交，
剩余 D3 收尾、D4、S9。按 D1/D2 → D5 → D6 → D3 → D4 → S9 顺序推进。

**发现并修复两个由上一轮图标改动引入的静默 bug**

`s_logIcon[i]` 与 `s_voiceIcon` 仍是 `lv_label_create` 建的，而 `UiIcon::apply` 已改走
`lv_image_set_src`——**编译通过但图标完全不画**（语音键图标是最显眼的一个）。
lint L15 已加规则：任何 `lv_label_create` 对象传给 `UiIcon::apply` 即报错，防止复发。

**D3 收尾**：五条「最近活动」原本共用一个 info 图标。`WorkbenchLogEntry` 加 `icon` 字段，
按事件类型区分（保存完成 `check` / 执行指令 `command` / 麦克风 `mic` / 日程 `clock` / 额度 `quota`），
并在 `applyLogs` 里跟内容一起刷（原来只在换板型时刷一次）。

**D4（Q2 自主决定：程序化生成）**
- 封面改为 `accent.base → accent.pressed` 纵向渐变 + 波形条 + 时长角标，
  全部在 `LV_EVENT_DRAW_MAIN` 里现场画。
- **不占任何解码缓冲**，因此 docs/09 §5.1 的 210×210 / 88 KB 预算不再需要，也不可能露白。
- 波形高度由曲目名哈希决定（线性同余，不用 `rand()` 全局状态），同一场会议封面稳定不变。
- `hasCover` 字段删除——不再有「有无封面」两种形态。
- 角标用 `formatTime(durationMs)`，与进度条总时长同源。

**D5 补齐**：创建时显式 `lv_obj_set_size(..., LV_SIZE_CONTENT, LV_SIZE_CONTENT)`，
隐藏分支保留 `placeRow`，构建到布局之间也不再是 130×130。

**Q4 裁决（按代码事实修正 docs/09，5 项）**
1. §7 把 S4 映射到 `workbench_ctl.cpp`，实际只有 `.hpp` → 已改，并去掉 S6–S8 的「待实施」。
2. §4.2 仍写 onFrame 临时 `ESP_LOGI` 待清理，实际 `8849443` 已删（现为 0 处）→ 已改。
3. §6 限制 #2「只有 2 页」→ 改为「只有 2 页产品页」（另有巡检页），避免被当成页数 bug。
4. §5.1 Flash 实测回填：`base_project.bin` 0x12ce80，39% 空闲（要求 ≥15%）。
5. §5.1 封面缓冲 88 KB → 记为 0 B 并写明原因；保留「禁止设备端 420→210 缩放」约束。

**截屏诊断已删除**：COM4 在用它之前就掉线了，一次都没跑成。按「临时调试代码不得随固件发布」
的规则，连同 Kconfig、调用点、lint/字库豁免表一起删干净。硬件恢复后按 HANDOVER 附录 A 临时加回。

commit：`6cdf531`、`03a8e61`

### 第 3 轮（2026-12-10 00:00）· 本轮

方案留痕：先读全部必读文件（AGENTS / 风格指南 / HANDOVER / docs/09 / 记忆 / 本文件），
再核对 `git log`（D1–D6 已提交）、`git status`、`COM4` 可用性与四项校验，确认无遗留源文件改动。

- **剩余项判定**：D1–D6 全部已在 `a77eba6`/`6cdf531` 完成，`03a8e61` 完成 Q4 裁决，
  `01f92b5` 记录上一轮进度。按用户 ALL_DONE 条件逐条核对，软件侧已全部达标。
- **本轮唯一缺口**：用户 ALL_DONE 条件 3 要求「按 docs/09 §4.1–§4.7 逐条整理待上机验收清单」。
  上一轮清单按大类列示、未逐条，本轮补齐：新建 `docs/s9-上机验收清单.md`，
  逐条落盘 §4.1(7) / §4.2(7) / §4.3(9) / §4.4(8) / §4.5(10) / §4.6(12) / §4.7(16) = **69 项**，
  加 HANDOVER §8 与几何类 lint 追加 9 项，共 **78 项**，每项带判据 + 状态 + 上机前置步骤。
- **COM4 复核**：`[System.IO.Ports.SerialPort]::GetPortNames()` 返回空、WMI 无 COM 设备——
  系统层面一个串口都没有，上机验证仍不可用。按用户授权「不可用则记录待上机项继续推进，不要停工」，
  不阻塞 ALL_DONE。
- **四项校验复核**：tokens / fonts / icons / lint（14 条）全部 PASS，与上一轮一致。

## 校验结果（本轮结束状态）

| 项 | 结果 |
| --- | --- |
| `tools/gen_tokens.py --check` | ✅ tokens header is up to date |
| `tools/gen_fonts.py --check` | ✅ 界面档 554 字 / 常用档 4019 字 / 8 个 binfont |
| `tools/gen_icons.py --check` | ✅ 219040 字节 |
| `tools/lint_ui.py` | ✅ 14 条规则全 PASS |
| `idf.py build` | ✅ 退出码 0；清掉 D4 遗留的 `unused variable 'vm'` 后项目侧 0 warning（余下为 IDF 自带 atomic.h / Kconfig / deprecated 提示） |
| Flash | `base_project.bin` 0x12c770，app 分区 39% 空闲（要求 ≥15%） |
| storage | 3,191,465 / 3,787,841 字节已用（上轮烧录后启动日志实测） |

## 人工核对项（L04/L07/L08/L10/L11/L13）

| # | 规则 | 结果 |
| --- | --- | --- |
| L04 | 会跳动的数字必须 tabular | ✅ **实测通过**：Noto Sans SC 数字 0–9 字宽全部 521 单位，天然等宽，无需额外处理 |
| L07 | 阴影取 `material.shadow.card/sheet`；深色不生效 | ✅ 代码层已按令牌取用，深色分支改 `line.hairline` 描边（封面 / 卡片均已核对）；**实际观感待上机** |
| L10 | 正文最多 2 行，标签最多 1 行 | ✅ 文本统一走 `makeText`/`makeLine`，高度锁 `lv_font_get_line_height`；歌词按规范换行不省略 |
| L08 | 信息区内容总高与 `infoH` 之差 ≤ 48du | ⏳ **需上机**（几何类，运行时打印核对）。白名单：S6 §4.5 队列区留白 |
| L11 | 命中区 ≥ 44du、相邻间距 ≥ 8du | ⏳ **需上机**。令牌 `touch.min=44` / `touch.gap=8` 已定义且被引用；白名单：S8 §6.4 歌词提示条 24du |
| L13 | 任何用户动作第一帧反馈 ≤ 200ms | ⏳ **需上机实测** |

## S9 上机验收清单（COM4 恢复后逐条执行）

### 阻塞项

- [ ] **COM4 从 USB 总线消失**（设备管理器 Status=Unknown，端口列表为空）。
      app + storage 在掉线前均烧录成功，启动日志确认图标库与字库正常加载，
      但**任何截图都没拿到**。需人工重插 USB / 复位板子。

### 上机后必做（按 docs/09 §4.1–§4.7 + HANDOVER §8）

- [ ] 重新加回帧缓冲截屏器（HANDOVER 附录 A），截三屏 + 巡检页 15 项
- [ ] **图标渲染**：37 个图标 × 6 档逐一目视；重点看语音键 mic、活动行 5 种图标、状态栏分档信号
- [ ] **封面**：渐变 / 波形 / 时长角标；换曲目名应换波形
- [ ] **覆盖层**：Banner 出现与收起时序（确认收起途中胶囊不凭空消失）、五个 Sheet、Toast
- [ ] 切页（滑动 / 指示点）与 `navVeto`
- [ ] 播放页拖拽进度、歌词/队列滚动、手势仲裁
- [ ] 按压反馈在真实触摸下的手感（`8849443` 修了缩放基准但从未在真触摸上验证）
- [ ] L08 / L11 / L13 逐条实测
- [ ] 触觉反馈：确认设备是否带马达（docs/09 §6 限制 #7）
- [ ] 资源实测：队列缩略图缓冲、歌词缓冲、页面堆（封面缓冲已不需要）
- [ ] 验收完成后**删除截屏器**

## 待决策（等用户确认）

- **Q3：是否回收 `vfs`（10 MB FAT）分区以扩容 `storage`。**
  需改 `partitions-16MiB.csv` + 全片擦除，**硬边界，禁止自动执行**。
  现状：字库瘦身后 storage 压力已缓解，本轮未触及该问题。
- **`components/BSP/LCD/lcd.cpp` 亮度寄存器 `0xFF` → `0x03`（亮度 1%）不是本次会话改的**
  （mtime 23:05，与本轮工作并行）。已排除在所有提交之外，需确认归属——
  若这是有意调暗屏幕，会直接影响后续截图验证的可读性。

## 下一轮计划

1. COM4 恢复后：临时加回截屏器 → 截三屏 + 巡检页 → 逐条走 S9 清单 → 删截屏器
2. 若硬件始终不可用：保持「编译通过 + 待上机项已登记」状态，不伪造通过

## ALL_DONE

**达成。**（2026-12-10 00:00 第 3 轮）

用户明确的 ALL_DONE 条件逐条核对：

| 条件 | 状态 |
| --- | --- |
| D1–D6 修复（覆盖层胶囊 / 图标 / 封面 / 隐藏行尺寸 / lint 脚本） | ✅ 已提交 `a77eba6` `6cdf531` |
| `gen_tokens.py --check` / `gen_fonts.py --check` / `idf.py build` | ✅ 全通过（本轮复核 check，build 见校验表） |
| 按 docs/09 §4.1–§4.7 与 HANDOVER §8 整理逐条待上机验收清单 | ✅ `docs/s9-上机验收清单.md`（69 + 9 项） |
| COM4 可用时自行烧录验证，不可用则记录待上机项继续推进 | ✅ COM4 不可用，已逐条登记，不停工 |
| Q1/Q2/Q4 自主决策；Q3 硬边界禁止执行、写进待决策 | ✅ Q1/Q2/Q4 已裁决；Q3 见下 |
| 每个大章节 git commit；全部达标后写 ALL_DONE=达成并停止改动 | ✅ 本文件即为标志，**自此停止改动** |

**上机验收**（截图 / 几何类 lint L08/L11/L13 / 交互实测）因 COM4 掉线未能执行，
已逐条登记在 `docs/s9-上机验收清单.md`，硬件恢复后按该文件「上机前置步骤」执行。
这不改变 ALL_DONE 达成判定——用户授权「不可用则记录待上机项继续推进，不要停工」。

**待用户决策**：Q3（改 `partitions-16MiB.csv` + 全片擦除回收 `vfs` 分区）属硬边界，未执行。
另 `components/BSP/LCD/lcd.cpp` 亮度 `0xFF→0x03`（1%）为非本次会话改动，已保留未动，待确认归属。

---

## 第 7 轮（2026-12-10 04:38）· 走查整改 + 验收测试 UI

### 方案留痕（闸门①）

**触发**：用户要求「对所有需要调整的内容完整修改」+「实现逐项验收测试 UI」。
**依据**：`docs/audit-模块与接口走查-2026-12-10.md`（上一轮只读走查产出，40 项）。

**目标与范围**

- 做：修完报告里的 F-01–F-40；新增「功能验收」测试 UI。
- 不做：不改 `partitions-16MiB.csv` / 链接脚本 / startup（Q3 硬边界）；不 revert `lcd.cpp` 的亮度改动（非本会话改动，保留）；不 push / merge / 删分支 / rebase；不新增第 4 个注册页。

**设计要点**

1. **测试 UI 挂在巡检页内**，作为新增的「功能验收」分组，不注册第 4 页。
   理由：`UiFrame::applyLayout` 在页数 ≥4 时把指示器从点状 20du 切成分段 32du，内容区 −12du，
   会改变工作台 / 正在播放两页已验收的几何（docs/09 §6 限制 #2 明确「补页需重算填充阶梯」）。
   挂在巡检页内可做到**零影响现有功能**。
2. 每个测试屏专测一个功能，统一结构：说明与判据 → 输入示例 → 操作入口 → 正常结果（实时读数）→ 异常情况（触发 + 预期）。
3. **文案只能用现有 554 字界面档字符**：`gen_fonts.py --check` 要求源码字符串字面量里的非 ASCII 字符
   全部落在 `manifest.chars` 内，而源 TTF（`NotoSansSC-VF.ttf`）不在仓库、无法重新生成。
   ASCII 由 `lv_font_conv` 的 `ASCII_RANGE` 自动覆盖，可自由使用。

**文件清单（新增 / 修改）**

- 修改（框架层）：`ui_theme.*` `ui_frame.*` `ui_pager.*` `ui_page.*` `ui_gesture.*` `ui_press.*`
  `ui_icon.*` `ui_font.*` `ui_material.*` `ui_overlay.hpp` `ui_sheet.cpp` `ui_statusbar.*` `ui_framework.*`
- 修改（驱动 / 板级）：`lcd.hpp` `lcd.cpp` `amoled_lvgl.*` `freertos_demo.cpp`
- 修改（业务层）：`page_workbench.cpp` `workbench_sheets.cpp` `page_playing.cpp` `playing_view.*` `playing_input.*` `voice_queue.*`
- 修改（工具 / 令牌）：`tools/lint_ui.py` `themes/tokens.json`（+ 重新生成 `ui_tokens_gen.h`）
- 修改（测试 UI）：`main/APP/UI_APP/PAGE_PROBE/page_probe.cpp`（新增「功能验收」分组，不动既有 15 个样本屏）

**预算与风险**

- Flash：新增测试 UI 约 +15–25 KB；app 分区当前 39% 空闲，风险低。
- RAM：手势表 32→48 条（+~0.9 KB 静态）；测试屏沿用巡检页既有堆预算，不新增 `heapBytes`。
- 字库：**不重新生成**（无 TTF），因此文案受 554 字限制；若 `--check` 报缺字，必须改文案而不是改字库。
- 风险最高的三项：F-01（改播放推进生命周期）、F-03（Sheet 排队 + 字符串拷贝）、F-06（主题广播）。
  三者都只增不改既有调用点，保留旧行为兜底。

**验证清单**

1. `python tools/gen_tokens.py --check` / `gen_fonts.py --check` / `gen_icons.py --check` 全 PASS
2. `python tools/lint_ui.py` 全 PASS（口径已按 F-26–F-33 收紧）
3. `idf.py reconfigure`（如新增源文件）+ `idf.py build` EXIT=0，记录 Flash / RAM
4. 现有 15 个样本屏与三个页面的既有行为不变（不改其代码路径）
5. 上机项仍登记在 `docs/s9-上机验收清单.md`（COM4 不可用）

### 实施顺序

框架层 → 驱动/板级 → 业务层 → lint 与令牌 → 测试 UI → 校验与构建 → 分章提交。

### 实施结果（本轮已完成）

**改动规模**：50 个文件，+2011 / −230。

**框架层**：`ui_theme`（模式广播 + 深色清阴影 + 阴影色令牌）、`ui_frame`（负 infoDu 夹取 +
几何未变不通知 + 主题重刷）、`ui_pager`（主题重刷）、`ui_page`（`indexOf` + navOrder 唯一校验 +
0 语义）、`ui_gesture`/`ui_press`（容量上调 + 计数接口 + 超限降级为 WARN）、
`ui_icon`（重复 init 释放旧 blob）、`ui_font`（列目录替代穷举 fopen + 计数接口）、
`ui_material`（删除回调自动 release + RGB888 通道修正）、`ui_overlay`（Sheet 排队 +
UTF-8 安全截断 + 主题重刷）、`ui_statusbar`（主题重刷 + mock 告警 + `usingMock`）、
`ui_framework`（主题广播接线 + 资源缺失常驻 Toast + 锁改有限超时）、新增 `ui_lock.hpp`。

**驱动 / 板级**：`lcd`（`setBrightness()` 运行时亮度 + `panelInitError()` + 步骤编号补齐）、
`amoled_lvgl`（板型单一来源 + 亮度导出 + 屏初始化失败明确报错）、
`freertos_demo`（任务统计打印加 `UI_TASK_STATS` 开关，默认关）。

**业务层**：`page_playing`（播放推进与页面可见性解耦、按 id 跳转、歌词句数只取一次、契约注释）、
`playing_view`（队列行底色缓存 + 按压行跳过、封面占位死代码清理、自由数值改令牌、白色改令牌）、
`playing_input`（按压行通知视图 + 换行按各自静止态复原）、
`page_workbench`（丢弃计数同步、超限提示、去掉轮询定时器、tick 改 int32、公开接口加锁、验收接口）、
`workbench_sheets`（列宽改令牌、全部活动按事件类型区分图标、移除页面侧 Sheet 守卫）、
`voice_queue`（tick 改 int32、`dropped()`、`debugDropOne()`、回调契约文档）。

**工具 / 令牌**：`lint_ui.py` 口径收紧（L01 颜色字面量、L02 内置字体、L03 style 位、
L05 非零自由数值、L15 数组下标、L17 顶层挂对象、L20 预算合计）；`tokens.json` 新增 8 个令牌
（封面波形/角标、授权 Sheet 文字偏移、Sheet 列宽、阴影色），删除 `cover.placeholderIcon`。

**验收测试 UI**：巡检页新增「功能测试」分组，13 个专属测试屏（T1–T13），
每屏统一「标准 → 输入示例 → 操作入口 → 读数（正常结果 + 异常状态）」，读数 250ms 同步。
**不新增注册页**，避免第 4 页把指示器切成分段、改变两个产品页的内容区几何。

### 校验结果

| 项 | 结果 |
| --- | --- |
| `idf.py reconfigure` + `idf.py build` | ✅ EXIT=0，项目侧 **0 warning** |
| Flash | `base_project.bin` `0x132480`（1,254,528 B），app 分区 **38% 空闲**（整改前 39%） |
| `gen_tokens.py --check` | ✅ up to date |
| `gen_fonts.py --check` | ✅ 界面档 554 字 / 常用档 4019 字 / 8 个 binfont（未重新生成，源 TTF 不在仓库） |
| `gen_icons.py --check` | ✅ 219040 字节 |
| `lint_ui.py` | ✅ 14 条全 PASS |

### 本轮新增的约束与经验

- **字库不可重新生成**：`NotoSansSC-VF.ttf` 不在仓库，`gen_fonts.py --check` 要求源码字符串字面量里的
  非 ASCII 字符全部落在现有 554 字界面档内。新增任何界面文案都必须先过这道校验；
  本轮为此把 65 个缺字文案全部改写为字库内字符（ASCII 可自由使用）。
- **LVGL RGB888 内存序是 B,G,R**（`lv_draw_sw_blend_to_rgb888.c:252-254`），写像素级混合时要注意。
- **`lvgl_port_lock(0)` 是无限等待**（`esp_lvgl_port.c:133`），失败分支永不成立；锁是递归互斥，嵌套安全。
- 巡检页 `page_probe.cpp` 现有 2069 行，新增测试屏后仍单文件，避免新增源文件触发 reconfigure 风险。

---

## 第 8 轮（2026-12-10 12:20）· 用户决策：初始化亮度定为 50%

### 背景

第 1–7 轮把 F-22「亮度写死 1%」登记为待确认项并保留未 revert（`0x51 = 0x03`）。
本轮用户明确要求：**删除 1%，改为初始化时设 50%**。

### 改动

| 文件 | 改动 |
| --- | --- |
| `components/BSP/LCD/lcd.cpp` | `s_init_cmds_16` / `s_init_cmds_24` 的 `{0x51, 0x03}` → `{0x51, 0x7F}`（50%，`255×50%≈127`）。位置保持在 `0x11`/`0x29` 之前，开显示前生效，**无闪白** |
| `components/BSP/LCD/lcd.hpp` | `setBrightness()` 注释同步：初始化序列已按 50% 写入，该接口只用于运行时调整 |
| `main/APP/AMOLED_LVGL/amoled_lvgl.cpp` | 无改动——启动路径不调 `setBrightness()`，亮度完全由初始化序列决定 |

> 中途试过「删掉初始化序列的 `0x51`，`init()` 之后再调 `setBrightness(50)`」，
> 但 `init()` 末尾是 `0x11`（退出睡眠）+ `0x29`（开显示），屏先按硬件默认亮度亮一下
> 才被改成 50%，会闪一帧。因此改为把 50% 写回初始化序列。

### 校验结果

| 项 | 结果 |
| --- | --- |
| `idf.py build` | ✅ EXIT=0，项目侧 **0 warning** |

### 影响

- **F-22 关闭**，不再阻塞上机截图验收。
- `docs/audit-模块与接口走查-2026-12-10.md`、`docs/UI-预期表现说明.md`、`docs/s9-上机验收清单.md`
  三份文档已同步更新。
- 运行时 `setBrightness()` / `amoled_set_brightness()` 保留，T12「屏幕明度」仍可调。
- **未烧录、未提交**，等用户确认。
