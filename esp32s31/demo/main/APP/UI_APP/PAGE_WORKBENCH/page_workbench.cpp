/*
 * 工作台页面契约 + 控制器（S4 · 状态 + S5 · 交互）。
 * 视图（workbench_view）只读 workbench_vm；这里负责状态迁移、时序与覆盖层编排：
 * 待授权倒计时与 3000ms 空闲升级、额度预警、断网与离线队列重发、错误重试，
 * 以及语音键状态机、点击目标到 Sheet 的分发、切页拦截。
 */
#include "page_workbench.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "lvgl.h"
#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_frame.hpp"
#include "ui_lock.hpp"
#include "ui_icon.hpp"
#include "ui_overlay.hpp"
#include "ui_pager.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"
#include "voice_queue.hpp"
#include "workbench_ctl.hpp"
#include "workbench_sheets.hpp"
#include "workbench_view.hpp"
#include "workbench_vm.hpp"

WorkbenchVm &workbenchVm()
{
    static WorkbenchVm vm;
    return vm;
}

namespace {
VoiceQueue s_queue;
lv_timer_t *s_tick = nullptr;

/* 待授权时序（S4 §4.3） */
uint32_t s_pendingSecondMs = 0;
uint32_t s_lastInteractionMs = 0;
bool s_authSheetOpen = false;

/* 语音键时序（S5 §3.1 / §3.2） */
uint32_t s_voiceStartMs = 0;
uint32_t s_voiceDoneMs = 0;

/* 额度预警：只在跨过 80% 那一刻出一次 Toast */
int32_t s_lastQuotaTier = 0;

/* 加载态最短显示 300ms */
uint32_t s_skelStartMs = 0;
bool s_hasDeferred = false;
WorkbenchPageState s_deferredState = WorkbenchPageState::Normal;

/* StatusBanner 编排：同一时刻只有一条，error 优先于 pending */
struct BannerWant {
    bool show = false;
    UiBannerType type = UiBannerType::Pending;
    char text[48] = "";
    const char *action = nullptr;
    UiActionCb cb = nullptr;
};

BannerWant s_bannerApplied;
char s_agentErrorText[48] = "Agent 连接异常";
bool s_retrying = false;
bool s_forcedOfflineError = false;

/* 离线重发汇总：全部发完才出一次 Toast */
uint8_t s_sentInBatch = 0;
uint8_t s_dropSeen = 0;

workbench_ctl::CommandRunFn s_commandRun = nullptr;
void *s_commandRunUser = nullptr;

int32_t clampInt(int32_t value, int32_t lo, int32_t hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
}

int32_t quotaPercent(const WorkbenchVm &vm)
{
    if (vm.quotaTotal <= 0) {
        return 0;
    }
    return clampInt(vm.quotaUsed, 0, vm.quotaTotal) * 100 / vm.quotaTotal;
}

int32_t quotaTier(const WorkbenchVm &vm)
{
    if (vm.quotaTotal <= 0) {
        return 0;
    }
    if (vm.quotaUsed * 100 >= vm.quotaTotal * ui::workbench(tok::Workbench::QuotaWarnExhaustedPercent)) {
        return 2;
    }
    if (vm.quotaUsed * 100 >= vm.quotaTotal * ui::workbench(tok::Workbench::QuotaWarnPercent)) {
        return 1;
    }
    return 0;
}

void syncAll()
{
    workbench::refresh();
    UiFrame::requestLayout();
}

void onRetry(void *user);
void onCancelReconnect(void *user);

/* 状态 -> Banner：优先级 错误态 > 异常 > 额度耗尽 > 重试中 > 断网 */
void syncBanner()
{
    const WorkbenchVm &vm = workbenchVm();
    BannerWant want;

    if (vm.pageState == WorkbenchPageState::Error) {
        want.show = true;
        want.type = UiBannerType::Error;
        std::snprintf(want.text, sizeof(want.text), "Agent 连接异常");
        want.action = "重试";
        want.cb = onRetry;
    } else if (vm.agentState == WorkbenchAgentState::Error) {
        want.show = true;
        want.type = UiBannerType::Error;
        std::snprintf(want.text, sizeof(want.text), "%s", s_agentErrorText);
        want.action = "重试";
        want.cb = onRetry;
    } else if (quotaTier(vm) >= 2) {
        want.show = true;
        want.type = UiBannerType::Error;
        std::snprintf(want.text, sizeof(want.text), "额度已用尽");
    } else if (s_retrying) {
        want.show = true;
        want.type = UiBannerType::Pending;
        std::snprintf(want.text, sizeof(want.text), "正在重试…");
    } else if (!vm.networkOnline) {
        want.show = true;
        want.type = UiBannerType::Pending;
        std::snprintf(want.text, sizeof(want.text), "正在重连…");
        want.action = "取消";
        want.cb = onCancelReconnect;
    }

    if (want.show == s_bannerApplied.show && want.type == s_bannerApplied.type &&
        std::strcmp(want.text, s_bannerApplied.text) == 0 && want.action == s_bannerApplied.action) {
        return;
    }
    s_bannerApplied = want;
    if (want.show) {
        UiOverlay::banner(want.type, want.text, want.action, want.cb, nullptr);
    } else {
        UiOverlay::clearBanner();
    }
}

/* ---------- 待授权 Sheet（S4 §4.4） ---------- */
lv_obj_t *makeSheetText(lv_obj_t *parent, tok::Type level, UiWeight weight, tok::Color color)
{
    const lv_font_t *font = UiFont::get(level, weight);
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    UiTheme::applyTextColor(label, color);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(label, lv_font_get_line_height(font));
    return label;
}

void buildAuthContent(lv_obj_t *parent, void *user)
{
    (void)user;
    const WorkbenchVm &vm = workbenchVm();

    const int32_t itemH = ui::workbench(tok::Workbench::AuthSheetItemHeight);
    const int32_t padX = ui::workbench(tok::Workbench::AuthSheetItemPadX);
    const int32_t iconDu = ui::workbench(tok::Workbench::AuthSheetItemIcon);
    const int32_t gapDu = ui::workbench(tok::Workbench::AuthSheetItemGap);
    const int32_t parentW = lv_obj_get_width(parent);
    const int32_t textX = UiBoard::px(padX + iconDu + gapDu);
    const int32_t textW = parentW - textX - UiBoard::px(padX);

    for (uint8_t i = 0; i < vm.authItemCount; ++i) {
        lv_obj_t *row = lv_obj_create(parent);
        lv_obj_remove_style_all(row);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_pos(row, 0, UiBoard::px(itemH * static_cast<int32_t>(i)));
        lv_obj_set_size(row, parentW, UiBoard::px(itemH));

        lv_obj_t *icon = lv_image_create(row);
        lv_obj_set_style_pad_all(icon, 0, LV_PART_MAIN);
        UiTheme::applyTextColor(icon, tok::Color::TextSecondary);
        UiIcon::apply(icon, vm.authItems[i].icon, iconDu);
        lv_obj_align(icon, LV_ALIGN_LEFT_MID, UiBoard::px(padX), 0);

        lv_obj_t *name = makeSheetText(row, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
        lv_label_set_text(name, vm.authItems[i].name);
        lv_obj_set_width(name, textW > 0 ? textW : 0);
        lv_obj_align(name, LV_ALIGN_TOP_LEFT, textX, UiBoard::px(ui::workbench(tok::Workbench::AuthSheetTextOffsetY)));

        lv_obj_t *desc = makeSheetText(row, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
        lv_label_set_text(desc, vm.authItems[i].desc);
        lv_obj_set_width(desc, textW > 0 ? textW : 0);
        lv_obj_align(desc, LV_ALIGN_BOTTOM_LEFT, textX, -UiBoard::px(ui::workbench(tok::Workbench::AuthSheetTextOffsetY)));
    }
}

void onAuthAllow(void *user);
void onAuthDeny(void *user);

void openAuthSheet()
{
    const WorkbenchVm &vm = workbenchVm();
    if (s_authSheetOpen || vm.authItemCount == 0 || UiOverlay::sheetOpen()) {
        return;
    }

    UiSheetConfig cfg;
    cfg.title = "需要授权";
    cfg.contentHeightDu = ui::workbench(tok::Workbench::AuthSheetItemHeight) * static_cast<int32_t>(vm.authItemCount);
    cfg.buildContent = buildAuthContent;
    cfg.primaryLabel = "允许";
    cfg.secondaryLabel = "拒绝";
    cfg.onPrimary = onAuthAllow;
    cfg.onSecondary = onAuthDeny;
    cfg.dismissible = false; /* 授权必须显式选择：点遮罩与下拉收起都封死 */
    UiOverlay::sheet(cfg);
    s_authSheetOpen = true;
}

/* ---------- 覆盖层动作 ---------- */
void onRetry(void *user)
{
    (void)user;
    s_retrying = true;
    syncBanner();
}

void onCancelReconnect(void *user)
{
    (void)user;
    const uint8_t dropped = s_queue.size();
    s_queue.clear();
    s_sentInBatch = 0;
    /* clear() 会把队列内部的丢弃计数归零，页面的「上次看到的丢弃数」必须同步，
       否则之后每次 onQueueDrop 的差值都是负数，发送失败提示会被永久抑制 */
    s_dropSeen = 0;
    workbenchVm().queueCount = 0;
    if (dropped > 0) {
        char text[48];
        std::snprintf(text, sizeof(text), "已放弃 %d 条待发送语音", static_cast<int>(dropped));
        UiOverlay::toast(UiToastType::Warn, text);
    }
    syncAll();
}

void onAuthAllow(void *user)
{
    (void)user;
    s_authSheetOpen = false;
    workbench_ctl::resolveAuth(true);
}

void onAuthDeny(void *user)
{
    (void)user;
    s_authSheetOpen = false;
    workbench_ctl::resolveAuth(false);
}

void onQueueDrop(uint8_t droppedTotal, void *user)
{
    (void)user;
    const int32_t delta = static_cast<int32_t>(droppedTotal) - static_cast<int32_t>(s_dropSeen);
    s_dropSeen = droppedTotal;
    if (delta <= 0) {
        return;
    }
    char text[48];
    std::snprintf(text, sizeof(text), "%d 条语音发送失败", static_cast<int>(delta));
    UiOverlay::toast(UiToastType::Warn, text);
}

/* 异常发生：语音立即中断回待机，提示行清空（S4 §4.5） */
void forceVoiceIdle()
{
    WorkbenchVm &vm = workbenchVm();
    vm.voicePhase = WorkbenchVoicePhase::Idle;
    vm.voiceLevelPermille = 0;
    vm.voiceRingPermille = 0;
    std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
}

/* ---------- 语音键状态机（S5 §3.2） ---------- */
void startListening()
{
    WorkbenchVm &vm = workbenchVm();
    vm.voicePhase = WorkbenchVoicePhase::Listening;
    vm.voiceLevelPermille = 0;
    vm.voiceRingPermille = 0;
    vm.voiceHint[0] = '\0'; /* 提示行清空，等识别文本进来 */
    s_voiceStartMs = lv_tick_get();
    syncAll();
}

void sendVoice(int32_t durationMs)
{
    WorkbenchVm &vm = workbenchVm();
    const bool serviceDown = vm.agentState == WorkbenchAgentState::Error || vm.pageState == WorkbenchPageState::Error;

    if (!vm.networkOnline) {
        /* 断网：本地识别可用，录完入离线队列 */
        vm.voicePhase = WorkbenchVoicePhase::Idle;
        std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
        /* 入队失败（超限 / 队列已满）时 enqueueVoice 自己已经出提示，这里只需同步状态 */
        workbench_ctl::enqueueVoice(durationMs > 0 ? static_cast<uint32_t>(durationMs) : 0U);
        syncAll();
        return;
    }
    if (serviceDown) {
        vm.voicePhase = WorkbenchVoicePhase::Idle;
        std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
        UiOverlay::toast(UiToastType::Error, "语音发送失败");
        syncAll();
        return;
    }

    /* 理解：提示行锁定已识别文本，Agent 转思考中 */
    vm.voicePhase = WorkbenchVoicePhase::Understanding;
    vm.voiceLevelPermille = 0;
    workbench_ctl::setAgentState(WorkbenchAgentState::Thinking);
}

void finishListening(bool hitMax)
{
    const int32_t elapsed = static_cast<int32_t>(lv_tick_get() - s_voiceStartMs);
    WorkbenchVm &vm = workbenchVm();

    if (elapsed < ui::threshold(tok::Threshold::VoiceMinMs)) {
        /* 不足 300ms 视为误触：不发送 */
        vm.voicePhase = WorkbenchVoicePhase::Idle;
        vm.voiceLevelPermille = 0;
        std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
        UiOverlay::toast(UiToastType::Info, "说话时间太短");
        syncAll();
        return;
    }

    if (hitMax) {
        UiOverlay::toast(UiToastType::Info, "已达最长录音时间");
    }
    sendVoice(elapsed);
}

void cancelCurrentTask()
{
    WorkbenchVm &vm = workbenchVm();
    vm.voicePhase = WorkbenchVoicePhase::Idle;
    vm.voiceLevelPermille = 0;
    vm.voiceRingPermille = 0;
    std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
    if (s_authSheetOpen) {
        UiOverlay::closeSheet();
        s_authSheetOpen = false;
    }
    workbench_ctl::setAgentState(WorkbenchAgentState::Online);
    UiOverlay::toast(UiToastType::Info, "已取消");
    syncAll();
}

void runCommand(uint8_t index)
{
    const WorkbenchVm &vm = workbenchVm();
    if (index >= vm.commandCount) {
        workbench_sheets::openCommandConfig(); /* 空槽位：进配置 */
        return;
    }
    if (s_commandRun != nullptr) {
        s_commandRun(index, vm.commands[index], s_commandRunUser);
        return;
    }
    char text[48];
    std::snprintf(text, sizeof(text), "已发送「%s」", vm.commands[index]);
    UiOverlay::toast(UiToastType::Info, text);
}

/* 视图的点击目标 -> Sheet / 状态机（S5 §5.1） */
void onAction(workbench::Target target, uint8_t index, void *user)
{
    (void)user;
    workbench_ctl::noteInteraction();

    switch (target) {
    case workbench::Target::Pill:
    case workbench::Target::StatusLine:
        workbench_sheets::openAgentStatus();
        break;
    case workbench::Target::QuotaCard:
        workbench_sheets::openQuota();
        break;
    case workbench::Target::LogHeader:
        workbench_sheets::openAllActivity();
        break;
    case workbench::Target::LogRow:
        workbench_sheets::openActivityDetail(index);
        break;
    case workbench::Target::Tile:
        runCommand(index);
        break;
    case workbench::Target::TileLongPress:
        workbench_sheets::openCommandConfig();
        break;
    case workbench::Target::VoiceTap:
        workbench_ctl::voiceTap();
        break;
    case workbench::Target::VoiceCancel:
        workbench_ctl::voiceCancel();
        break;
    }
}

/* 待授权时切页手势升级为授权 Sheet（S5 §9.3）；返回 false 表示本次切页作废 */
bool navVeto(void *user)
{
    (void)user;
    const WorkbenchVm &vm = workbenchVm();
    if (vm.agentState != WorkbenchAgentState::PendingAuth) {
        return true;
    }
    workbench_ctl::noteInteraction();
    openAuthSheet();
    return false;
}

/* ---------- 心跳：倒计时 / 空闲升级 / 队列重发 / 语音时序 ---------- */
void onTick(lv_timer_t *timer)
{
    (void)timer;
    const uint32_t now = lv_tick_get();
    WorkbenchVm &vm = workbenchVm();

    /* 加载态最短显示到期后，才把延后的状态落下去 */
    if (s_hasDeferred && static_cast<int32_t>(now - s_skelStartMs) >= ui::threshold(tok::Threshold::SkeletonMinShowMs)) {
        s_hasDeferred = false;
        vm.pageState = s_deferredState;
        syncAll();
    }

    /* 离线队列：串行重发，一次心跳最多推进到队首失败为止 */
    if (vm.networkOnline && !s_queue.empty()) {
        for (uint8_t i = 0; i < VoiceQueue::kCapacity && !s_queue.empty(); ++i) {
            const uint8_t before = s_queue.size();
            s_queue.pump(now);
            if (s_queue.size() == before) {
                break;
            }
            ++s_sentInBatch;
        }
        if (s_queue.empty() && s_sentInBatch > 0) {
            char text[48];
            std::snprintf(text, sizeof(text), "已发送 %d 条", static_cast<int>(s_sentInBatch));
            UiOverlay::toast(UiToastType::Success, text);
            s_sentInBatch = 0;
        }
        vm.queueCount = s_queue.size();
        syncAll();
    }

    /* 语音：满 60s 自动结束并发送；回执 2000ms 后回待机 */
    if (vm.voicePhase == WorkbenchVoicePhase::Listening &&
        static_cast<int32_t>(now - s_voiceStartMs) >= ui::threshold(tok::Threshold::VoiceMaxMs)) {
        finishListening(true);
    } else if (vm.voicePhase == WorkbenchVoicePhase::Done &&
               static_cast<int32_t>(now - s_voiceDoneMs) >= ui::threshold(tok::Threshold::ReceiptCompleteMs)) {
        vm.voicePhase = WorkbenchVoicePhase::Idle;
        vm.voiceLevelPermille = 0;
        vm.voiceRingPermille = 0;
        std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
        syncAll();
    }

    if (vm.agentState != WorkbenchAgentState::PendingAuth) {
        return;
    }

    if (!s_authSheetOpen &&
        static_cast<int32_t>(now - s_lastInteractionMs) >= ui::threshold(tok::Threshold::PendingAuthEscalateMs)) {
        openAuthSheet();
    }

    if (static_cast<int32_t>(now - s_pendingSecondMs) < 1000) {
        return;
    }
    s_pendingSecondMs = now;

    if (vm.pendingAuthSeconds > 0) {
        --vm.pendingAuthSeconds;
    }
    if (vm.pendingAuthSeconds > 0) {
        syncAll();
        return;
    }

    /* 倒计时归零：胶囊转异常，Banner「授权超时」+「重试」，语音回待机 */
    vm.agentState = WorkbenchAgentState::Error;
    std::snprintf(vm.statusTask, sizeof(vm.statusTask), "授权超时");
    std::snprintf(s_agentErrorText, sizeof(s_agentErrorText), "授权超时");
    forceVoiceIdle();
    if (s_authSheetOpen) {
        UiOverlay::closeSheet();
        s_authSheetOpen = false;
    }
    syncAll();
}

/* ---------- 页面契约回调 ---------- */
int32_t opHeightDu(void *user)
{
    (void)user;

    /* opH = 24 + tilesH + 24 + voiceD（S2 §4.2），只由指令数决定 */
    const int32_t cols = ui::workbench(tok::Workbench::CommandTileCols);
    const int32_t count = clampInt(workbenchVm().commandCount, 0, ui::workbench(tok::Workbench::CommandTileMaxCount));
    const int32_t gridRows = cols > 0 ? (count + cols - 1) / cols : 0;
    const int32_t tileH = ui::workbench(tok::Workbench::CommandTileHeight);
    const int32_t rowGap = ui::workbench(tok::Workbench::CommandTileRowGap);
    const int32_t gridH = gridRows > 0 ? gridRows * tileH + (gridRows - 1) * rowGap : 0;

    return ui::workbench(tok::Workbench::OpAreaPadTop) + gridH + ui::workbench(tok::Workbench::VoiceHintHeight) +
           ui::workbench(tok::Workbench::VoiceButtonDiameter);
}

void build(lv_obj_t *root, void *user)
{
    (void)user;

    workbench::build(root);
    workbench::setRetryHandler(onRetry, nullptr);
    workbench::setActionHandler(onAction, nullptr);
    s_queue.setDropHandler(onQueueDrop, nullptr);
    UiPager::setNavVeto(navVeto, nullptr);

    if (s_tick == nullptr) {
        s_tick = lv_timer_create(onTick, ui::motion(tok::Motion::DurationFade), nullptr);
    }
}

void onFrame(const UiPageFrame &frame, void *user)
{
    (void)user;

    workbench::layout(frame);
    syncBanner();
}

void onThemeChanged(void *user)
{
    (void)user;

    workbench::refresh();
}
}  // namespace

UiPageContract pageWorkbenchContract()
{
    UiPageContract contract;
    contract.id = "workbench";
    contract.title = "工作台";
    contract.navOrder = 0;
    contract.opHeightDu = opHeightDu;
    contract.build = build;
    contract.onFrame = onFrame;
    contract.onThemeChanged = onThemeChanged;
    /* 预算见 docs/09 §5.1：工作台 96 KB；本页无位图解码 */
    contract.heapBytes = 96U * 1024U;
    contract.imageMaxPx = 0;
    return contract;
}

namespace workbench_ctl {

void setOnline(bool online)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    if (vm.networkOnline == online) {
        return;
    }
    vm.networkOnline = online;
    s_queue.setOnline(online, lv_tick_get());

    if (!online) {
        /* 断网前是「执行」则转异常；其余状态保持断网前的样子（S4 §7） */
        if (vm.agentState == WorkbenchAgentState::Executing) {
            vm.agentState = WorkbenchAgentState::Error;
            std::snprintf(s_agentErrorText, sizeof(s_agentErrorText), "网络中断");
            std::snprintf(vm.statusTask, sizeof(vm.statusTask), "网络中断，任务已暂停");
            forceVoiceIdle();
            s_forcedOfflineError = true;
        }
    } else if (s_forcedOfflineError) {
        s_forcedOfflineError = false;
        vm.agentState = WorkbenchAgentState::Online;
        s_retrying = false;
        UiOverlay::toast(UiToastType::Success, "已恢复");
    }

    syncAll();
}

void setAgentState(WorkbenchAgentState state, int32_t pendingSeconds)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    const bool wasError = vm.agentState == WorkbenchAgentState::Error;
    vm.agentState = state;

    if (state == WorkbenchAgentState::PendingAuth) {
        vm.pendingAuthSeconds = pendingSeconds;
        s_pendingSecondMs = lv_tick_get();
        s_lastInteractionMs = s_pendingSecondMs;
    } else {
        vm.pendingAuthSeconds = 0;
    }

    if (state == WorkbenchAgentState::Error) {
        forceVoiceIdle();
        std::snprintf(s_agentErrorText, sizeof(s_agentErrorText), "Agent 连接异常");
    } else if (wasError) {
        s_retrying = false;
        s_forcedOfflineError = false;
        UiOverlay::toast(UiToastType::Success, "已恢复");
    }

    syncAll();
}

void resolveAuth(bool allow)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    vm.pendingAuthSeconds = 0;
    vm.agentState = allow ? WorkbenchAgentState::Executing : WorkbenchAgentState::Online;
    vm.voicePhase = allow ? WorkbenchVoicePhase::Executing : WorkbenchVoicePhase::Idle;
    if (!allow) {
        vm.voiceLevelPermille = 0;
        vm.voiceRingPermille = 0;
        std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
    }
    UiOverlay::toast(allow ? UiToastType::Success : UiToastType::Info, allow ? "已授权" : "已拒绝");
    syncAll();
}

void setQuota(int32_t used, int32_t total)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    vm.quotaUsed = used;
    vm.quotaTotal = total;

    const int32_t tier = quotaTier(vm);
    if (tier >= 1 && s_lastQuotaTier < 1) {
        char text[48];
        std::snprintf(text, sizeof(text), "本月额度仅剩 %d%%", static_cast<int>(100 - quotaPercent(vm)));
        UiOverlay::toast(UiToastType::Warn, text);
    }
    s_lastQuotaTier = tier;
    syncAll();
}

void setPageState(WorkbenchPageState state)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    if (state == vm.pageState) {
        return;
    }

    /* 骨架至少显示 300ms，避免闪一下就消失 */
    if (vm.pageState == WorkbenchPageState::Loading && state != WorkbenchPageState::Loading &&
        static_cast<int32_t>(lv_tick_get() - s_skelStartMs) < ui::threshold(tok::Threshold::SkeletonMinShowMs)) {
        s_deferredState = state;
        s_hasDeferred = true;
        return;
    }

    if (state == WorkbenchPageState::Loading) {
        s_skelStartMs = lv_tick_get();
    }
    vm.pageState = state;
    if (state != WorkbenchPageState::Error) {
        s_retrying = false;
    }
    syncAll();
}

void retry()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    s_retrying = true;
    syncBanner();
}

void noteInteraction()
{
    s_lastInteractionMs = lv_tick_get();
}

bool enqueueVoice(uint32_t durationMs)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    if (durationMs > static_cast<uint32_t>(ui::threshold(tok::Threshold::VoiceMaxMs))) {
        /* 超限不能静默丢：这条语音已经录完了，用户必须知道它没进队列 */
        UiOverlay::toast(UiToastType::Warn, "语音过长，未能加入待发送队列");
        return false;
    }
    if (!s_queue.push(durationMs, lv_tick_get())) {
        UiOverlay::toast(UiToastType::Warn, "待发送队列已满");
        return false;
    }
    workbenchVm().queueCount = s_queue.size();
    UiOverlay::toast(UiToastType::Info, "已加入待发送队列");
    syncAll();
    return true;
}

void setVoiceSender(VoiceQueue::SendFn fn, void *user)
{
    s_queue.setSender(fn, user);
}

void setDarkMode(bool dark)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    UiTheme::setMode(dark ? UiThemeMode::Dark : UiThemeMode::Light);
    syncAll();
}

void setCommandRunner(CommandRunFn fn, void *user)
{
    s_commandRun = fn;
    s_commandRunUser = user;
}

void voiceTap()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    if (s_authSheetOpen) {
        return; /* 待授权 Sheet 打开时语音键被遮罩覆盖 */
    }

    switch (vm.voicePhase) {
    case WorkbenchVoicePhase::Idle:
    case WorkbenchVoicePhase::Done:
        /* 上一条任务还在跑：开始新录音前先取消它 */
        if (vm.agentState == WorkbenchAgentState::Thinking || vm.agentState == WorkbenchAgentState::Executing) {
            vm.agentState = WorkbenchAgentState::Online;
            s_retrying = false;
            s_forcedOfflineError = false;
            UiOverlay::toast(UiToastType::Info, "已取消上一条任务");
        }
        startListening();
        break;
    case WorkbenchVoicePhase::Listening:
        finishListening(false);
        break;
    case WorkbenchVoicePhase::Understanding:
    case WorkbenchVoicePhase::Executing:
        cancelCurrentTask();
        break;
    }
}

void voiceCancel()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    if (vm.voicePhase != WorkbenchVoicePhase::Listening) {
        return; /* 上滑取消只在聆听阶段有效 */
    }
    vm.voicePhase = WorkbenchVoicePhase::Idle;
    vm.voiceLevelPermille = 0;
    vm.voiceRingPermille = 0;
    std::snprintf(vm.voiceHint, sizeof(vm.voiceHint), "点击说话");
    UiOverlay::toast(UiToastType::Info, "已取消");
    syncAll();
}

void cancelTask()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    cancelCurrentTask();
}

bool toggleCommandSlot(uint8_t index)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    if (index >= WorkbenchVm::kMaxCommands) {
        return false;
    }

    if (index < vm.commandCount) {
        /* 删除：后面的指令前移，末尾槽位回到空 */
        for (uint8_t i = index; i + 1 < vm.commandCount; ++i) {
            std::memmove(vm.commands[i], vm.commands[i + 1], sizeof(vm.commands[i]));
        }
        --vm.commandCount;
        vm.commands[vm.commandCount][0] = '\0';
        char text[48];
        std::snprintf(text, sizeof(text), "已删除指令");
        UiOverlay::toast(UiToastType::Info, text);
        syncAll();
        return true;
    }

    if (vm.commandCount >= WorkbenchVm::kMaxCommands) {
        UiOverlay::toast(UiToastType::Warn, "最多 4 个快捷指令");
        return false;
    }

    /* 从预设池里取第一个还没被占用的名字 */
    const char *picked = nullptr;
    for (uint8_t i = 0; i < vm.commandPoolCount && picked == nullptr; ++i) {
        bool used = false;
        for (uint8_t j = 0; j < vm.commandCount; ++j) {
            if (std::strcmp(vm.commands[j], vm.commandPool[i]) == 0) {
                used = true;
                break;
            }
        }
        if (!used) {
            picked = vm.commandPool[i];
        }
    }
    if (picked == nullptr) {
        UiOverlay::toast(UiToastType::Warn, "没有更多预设指令");
        return false;
    }
    if (std::strlen(picked) > static_cast<std::size_t>(ui::workbench(tok::Workbench::SheetsCommandNameMaxChars))) {
        UiOverlay::toast(UiToastType::Warn, "指令名最多 5 个字");
        return false;
    }

    std::snprintf(vm.commands[vm.commandCount], sizeof(vm.commands[vm.commandCount]), "%s", picked);
    ++vm.commandCount;
    syncAll();
    return true;
}

void openActivityDetailLater(uint8_t logIndex)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    /* 框架已支持「上一个 Sheet 收起途中排队」，这里直接开即可，不再需要轮询等收起 */
    workbench_sheets::openActivityDetail(logIndex);
}

void setVoiceHint(const char *text)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    std::snprintf(workbenchVm().voiceHint, sizeof(workbenchVm().voiceHint), "%s", text != nullptr ? text : "");
    syncAll();
}

void setVoiceLevel(int32_t permille)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    workbenchVm().voiceLevelPermille = clampInt(permille, 0, 1000);
    workbench::refresh();
}

void setVoiceRing(int32_t permille)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    workbenchVm().voiceRingPermille = clampInt(permille, 0, 1000);
    workbench::refresh();
}

void setVoicePhase(WorkbenchVoicePhase phase)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    WorkbenchVm &vm = workbenchVm();
    vm.voicePhase = phase;
    if (phase == WorkbenchVoicePhase::Done) {
        s_voiceDoneMs = lv_tick_get();
    }
    syncAll();
}

/* ---------- 验收测试接口（见 workbench_ctl.hpp） ---------- */

uint8_t debugQueueSize()
{
    return s_queue.size();
}

uint8_t debugQueueDropped()
{
    return s_queue.dropped();
}

uint8_t debugDropSeen()
{
    return s_dropSeen;
}

void debugSimulateDrop()
{
    /* 队列空时先补一条，否则没有东西可丢 */
    if (s_queue.empty()) {
        s_queue.push(1000U, lv_tick_get());
    }
    s_queue.debugDropOne();
    workbenchVm().queueCount = s_queue.size();
    syncAll();
}

void debugClearQueue()
{
    s_queue.clear();
    /* 与 onCancelReconnect 一致：丢弃计数同步归零，否则后续差值为负、提示被抑制 */
    s_dropSeen = 0;
    s_sentInBatch = 0;
    workbenchVm().queueCount = 0;
    syncAll();
}

}  // namespace workbench_ctl
