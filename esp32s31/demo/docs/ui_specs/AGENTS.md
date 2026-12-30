# AGENTS

**# 协作约定 (AI Agent / 开发者必读)**

所有代码改动必须遵守本文件与 [ESP-IDF 项目代码风格指南.md](ESP-IDF%20项目代码风格指南.md)。

**\*\*改代码前必须先按第 2 章向用户确认方案，确认后才开分支动手。\*\***

**## 1. 代码风格 (硬性)**

<span style="color:#d9730d">-</span> 写驱动前先完整阅读 [ESP-IDF 项目代码风格指南.md](ESP-IDF%20项目代码风格指南.md)，逐条遵守。


**## 2. 修改流程与 Git 工作流 (硬性)**

<span style="color:#0f7b6c">&gt; 总流程: </span>**\*\*① 给方案 → 用户确认 → ② 开功能分支实现 → ③ 用户实测确认 → 合并 main\*\***<span style="color:#0f7b6c">。</span>

<span style="color:#0f7b6c">&gt; 任何一步未得到用户</span>**\*\*明确确认\*\***<span style="color:#0f7b6c">，都不得进入下一步。</span>

**### 2.1 闸门①: 改代码前必须先确认方案**

<span style="color:#d9730d">-</span> 除只读操作 (读代码、构建、查文档、跑仿真/预览) 外，**\*\*修改任何源文件之前必须先给出方案与框架\*\***，

等用户确认后才能动手。用户没确认时，最多只做只读分析和给方案。

<span style="color:#d9730d">-</span> 方案至少包含:

<span style="color:#d9730d">1.</span> 目标与范围 (做什么 / 明确不做什么)；

<span style="color:#d9730d">2.</span> 交互、时序或视觉设计 (UI/显示类改动建议附预览图、仿真波形等可视化结果)；

<span style="color:#d9730d">3.</span> 模块划分与文件清单 (新增 / 修改 / 删除)、数据结构与对外 API；

<span style="color:#d9730d">4.</span> 关键算法、资源预算 (Flash / RAM)、风险与兜底方案；

<span style="color:#d9730d">5.</span> 实施顺序与提交拆分计划；

<span style="color:#d9730d">6.</span> 可验收的验证清单、需要用户拍板的待确认点。

<span style="color:#d9730d">-</span> 用户明确回复 "确认 / 没问题 / 按这个来" 之后才进入 2.2；

实施途中方案发生变化，**\*\*重新确认\*\***后再继续。

**### 2.2 闸门①通过后: 从 main 切功能分支**

<span style="color:#d9730d">1.</span> **\*\*不直接在 main 上修改\*\***。任何功能开发、重构、新增驱动、演示代码，

都从 main 切出功能分支: \`feature/\<主题\>\`，例如 \`feature/spi-oled\`；

分支名要在实施前告知用户。

<span style="color:#d9730d">2.</span> 会话开始已有未提交改动时，先确认其归属 (提交 / 保留 / 丢弃)，再确定分支基线。

<span style="color:#d9730d">3.</span> 分支上按逻辑单元拆分提交 (基线工程 / 单个驱动 / 演示与构建 / 文档各自独立)，

不混成一个巨型 commit。

**### 2.3 闸门②: 实现完成后自检 + 汇报，等待用户实测**

<span style="color:#d9730d">1.</span> 本地构建 (\`cmake --preset Debug\` / \`Release\` + \`cmake --build\`)、静态自检，

记录 Flash / RAM 占用变化。

<span style="color:#d9730d">2.</span> 向用户汇报: 改动摘要、构建结果、已知限制、**\*\*烧录后的逐条验收清单\*\***。

<span style="color:#d9730d">3.</span> 此阶段**\*\*禁止\*\*** \`git merge\` / \`git push\` / 删除分支。

**### 2.4 闸门③: 用户实测确认后才合并主线**

<span style="color:#d9730d">1.</span> **\*\*用户实测并明确确认 "没问题" 之后\*\***才允许合并:

\`git switch main && git merge --no-ff feature/\<主题\>\`

<span style="color:#d9730d">2.</span> 用户确认之前 main 一律保持不动。"Agent 自测通过" 不等于 "可以合并"，

合并条件是用户确认，不是 Agent 自测。

<span style="color:#d9730d">3.</span> 合并后是否删除功能分支、是否 push，需用户另行同意。

**### 2.5 其它硬性约定**

<span style="color:#d9730d">-</span> \`git push\`、删除分支、改写历史 (rebase/reset) 等操作需用户明确同意。

<span style="color:#d9730d">-</span> 会话开始时的建议顺序: 读 `ESP-IDF 项目代码风格指南.md` / 本文件 → 查看 \`git status\` 与当前分支 →

确认未提交改动归属 → **\*\*给方案等确认 (2.1)\*\*** → 再动手。

<span style="color:#d9730d">-</span> **\*\*禁止\*\***: 未经用户确认方案就直接改代码；未切分支就直接改 main；

用户未实测确认就合并 / push。

<span style="color:#d9730d">-</span> 单项任务明显超出预期耗时（构建、下载、批量分析、长耗时脚本等长时间没有结果）时，**暂停执行并询问用户**：说明卡在哪一步、已经花了多久，让用户在「继续等待 / 换方案 / 中止」之间选，不要无限重试或闷头硬扛。

<span style="color:#d9730d">-</span> 未经过用户允许不改 链接脚本、startup 等。

<span style="color:#d9730d">-</span> 构建产物 \`build/\` 已在 \`.gitignore\` 中，不提交。

**## 4. 提交信息约定**

<span style="color:#d9730d">-</span> 简洁英文祈使句前缀：\`add\` / \`fix\` / \`refactor\` / \`docs\` / \`feat\`，例：

<span style="color:#d9730d">-</span> \`add spi\_oled cube project baseline\`

<span style="color:#d9730d">-</span> \`feat: add SSD1306 OLED SPI driver\`

<span style="color:#d9730d">-</span> \`docs: add agent collaboration workflow\`
