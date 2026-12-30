#pragma once

#include <cstdint>

#include "voice_queue.hpp"
#include "workbench_vm.hpp"

/*
 * 工作台控制器（S4 · 状态）。
 * 视图只读 workbench_vm；状态迁移、时序（倒计时 / 升级 / 重发）与覆盖层编排都在这里。
 * 覆盖层只有三个入口：StatusBanner / Toast / Sheet，页面不自建任何弹层（S2 §7）。
 */
namespace workbench_ctl {

/* 网络可达性：断网出 pending Banner，恢复后 300ms 起串行重发 */
void setOnline(bool online);

/* Agent 五态迁移：异常强制语音回待机，待授权冻结在理解并起倒计时 */
void setAgentState(WorkbenchAgentState state, int32_t pendingSeconds = 0);

/* 待授权结果：允许 → 执行 + Toast；拒绝 → 在线 + Toast */
void resolveAuth(bool allow);

/* 额度变化：跨 80% 出一次 warn Toast，≥ 100% 出常驻 error Banner */
void setQuota(int32_t used, int32_t total);

/* 页面级四态；加载态至少显示 300ms */
void setPageState(WorkbenchPageState state);

/* 错误态 / 异常态的「重试」：Banner 转 pending「正在重试…」 */
void retry();

/* 用户有交互：待授权的 3000ms 空闲计时从这里重新起算 */
void noteInteraction();

/* 离线语音入队；队列已满或时长超限时返回 false，由调用方出 warn Toast */
bool enqueueVoice(uint32_t durationMs);

/* 发送回调由服务侧注入；未注入时重发一律按失败处理 */
void setVoiceSender(VoiceQueue::SendFn fn, void *user);

/* 深色模式：令牌换色后整页重刷（S4 §8） */
void setDarkMode(bool dark);

/* ---------- S5 交互 ---------- */

/* 指令执行回调：tile 单击时交给服务侧；未注入时只出 info Toast */
using CommandRunFn = void (*)(uint8_t index, const char *name, void *user);
void setCommandRunner(CommandRunFn fn, void *user);

/* 语音键单击：待机开始录音 / 聆听结束并发送 / 理解与执行阶段取消当前任务（S5 §3.2） */
void voiceTap();

/* 语音键上滑取消：只在聆听阶段有效 */
void voiceCancel();

/* Agent 状态 Sheet 的「取消任务」 */
void cancelTask();

/* 指令配置：槽位有点指令就删、空槽位就从预设池里加；返回是否真的改了 */
bool toggleCommandSlot(uint8_t index);

/* 等当前 Sheet 收起后再开活动详情（同一时刻最多 1 个 Sheet） */
void openActivityDetailLater(uint8_t logIndex);

/* 服务侧注入：识别文本、音量、内环进度、阶段 */
void setVoiceHint(const char *text);
void setVoiceLevel(int32_t permille);
void setVoiceRing(int32_t permille);
void setVoicePhase(WorkbenchVoicePhase phase);

/* ---------- 验收测试接口 ----------
   仅供巡检页的「功能测试」使用，不参与产品逻辑；
   目的是让「丢弃计数同步」这类内部状态能被逐项核对。 */
uint8_t debugQueueSize();
uint8_t debugQueueDropped();
uint8_t debugDropSeen();
void debugSimulateDrop();
void debugClearQueue();

}  // namespace workbench_ctl
