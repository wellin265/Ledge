/*
 * 正在播放页面控制器。
 * 只做三件事：持有视图模型、按 S7 §11 推进状态机、把操作区高度报给框架。
 * 几何归 playing_view（S6），状态表现归 S7 的视图层，交互链路归 S8。
 */
#include "page_playing.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "lvgl.h"
#include "playing_ctl.hpp"
#include "playing_input.hpp"
#include "playing_view.hpp"
#include "playing_vm.hpp"
#include "ui_frame.hpp"
#include "ui_lock.hpp"
#include "ui_overlay.hpp"
#include "ui_page.hpp"
#include "ui_pager.hpp"
#include "ui_tokens.hpp"

namespace {

lv_timer_t *s_tick = nullptr;
uint32_t s_lastTickMs = 0;
/* 本页是否可见。推进定时器常驻（播放必须在切走时继续，S8 §11.1），
   只有可见时才把状态推给视图与手势层。 */
bool s_active = false;

/* 骨架变化时框架给一次 onFrame；状态推进改的几何要靠控制器自己补调 layout() */
UiPageFrame s_frame;
bool s_hasFrame = false;

/* 加载态最短显示到期后才落下的目标状态 */
bool s_hasDeferred = false;
PlayingPageState s_pendingState = PlayingPageState::Normal;
uint32_t s_skelStartMs = 0;

/* v1 没有音频管线：切条后先进缓冲态，模拟下载完成才回到播放 */
uint32_t s_bufferUntilMs = 0;

/* v1 只有一份演示转写，切条时按新时长裁出可用句数 */
uint8_t s_fullLyricCount = 0;
bool s_lyricCountCaptured = false;

int32_t plDu(tok::Playing id)
{
    return ui::playing(id);
}

int32_t clampInt(int32_t value, int32_t lo, int32_t hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
}

/* "mm:ss" / "h:mm:ss" → 毫秒 */
int32_t parseDurationMs(const char *text)
{
    int32_t parts[3] = {0, 0, 0};
    int32_t count = 0;
    const char *cursor = text;
    while (*cursor != '\0' && count < 3) {
        if (*cursor < '0' || *cursor > '9') {
            break;
        }
        int32_t value = 0;
        while (*cursor >= '0' && *cursor <= '9') {
            value = value * 10 + (*cursor - '0');
            ++cursor;
        }
        parts[count++] = value;
        if (*cursor != ':') {
            break;
        }
        ++cursor;
    }
    if (count == 3) {
        return (parts[0] * 3600 + parts[1] * 60 + parts[2]) * 1000;
    }
    if (count == 2) {
        return (parts[0] * 60 + parts[1]) * 1000;
    }
    return 0;
}

bool loadTrack(uint8_t index)
{
    PlayingVm &vm = playingVm();
    if (index >= vm.queueCount) {
        return false;
    }
    const PlayingQueueItem &item = vm.queue[index];
    if (!item.available) {
        return false;
    }

    vm.queueIndex = index;
    std::snprintf(vm.trackTitle, sizeof(vm.trackTitle), "%s", item.title);
    std::snprintf(vm.trackSource, sizeof(vm.trackSource), "%s", item.subtitle);

    const int32_t durationMs = parseDurationMs(item.duration);
    vm.durationMs = durationMs > 0 ? durationMs : vm.durationMs;
    vm.positionMs = 0;
    vm.bufferedMs = 0;
    vm.manualScrollMs = 0;

    /* 只保留落在新时长内的句子；一句都不剩就退化为无歌词空态 */
    uint8_t count = 0;
    while (count < s_fullLyricCount && vm.lyrics[count].startMs < vm.durationMs) {
        ++count;
    }
    vm.lyricCount = count;
    vm.lyricStatus = count > 0 ? PlayingLyricStatus::Synced : PlayingLyricStatus::None;
    return true;
}

void enterBuffering()
{
    PlayingVm &vm = playingVm();
    vm.playerState = PlayingPlayerState::Buffering;
    s_bufferUntilMs = lv_tick_get() + static_cast<uint32_t>(plDu(tok::Playing::PlayerBufferSimMs));
}

PlayingPageState resolveLoadTarget()
{
    const PlayingVm &vm = playingVm();
    return vm.queueCount == 0 ? PlayingPageState::Empty : PlayingPageState::Normal;
}

/* 播完：有下一条就自动切并继续播，没有就落到已结束（S7 §2.4） */
void onReachedEnd()
{
    PlayingVm &vm = playingVm();
    const uint8_t next = static_cast<uint8_t>(vm.queueIndex + 1);
    if (next < vm.queueCount && loadTrack(next)) {
        enterBuffering();
        return;
    }
    vm.positionMs = vm.durationMs;
    vm.bufferedMs = vm.durationMs;
    vm.playerState = PlayingPlayerState::Ended;
    UiOverlay::toast(UiToastType::Info, "播放完毕");
}

void onTick(lv_timer_t *timer)
{
    (void)timer;
    const uint32_t now = lv_tick_get();
    const int32_t dt = static_cast<int32_t>(now - s_lastTickMs);
    s_lastTickMs = now;

    PlayingVm &vm = playingVm();

    if (s_hasDeferred && now - s_skelStartMs >= static_cast<uint32_t>(ui::threshold(tok::Threshold::SkeletonMinShowMs))) {
        s_hasDeferred = false;
        vm.pageState = s_pendingState;
    }

    /* 不变量 3：非 Normal 时播放器固定为暂停 */
    if (vm.pageState != PlayingPageState::Normal) {
        vm.playerState = PlayingPlayerState::Paused;
    } else if (vm.lyricStatus == PlayingLyricStatus::ManualScroll) {
        vm.manualScrollMs -= dt;
        if (vm.manualScrollMs <= 0) {
            vm.manualScrollMs = 0;
            vm.lyricStatus = PlayingLyricStatus::Synced;
        }
    }

    /* 位置推进与页面可见性无关：切到工作台时播放必须继续（S8 §11.1 / docs/09 §4.7-14） */
    if (vm.pageState == PlayingPageState::Normal) {
        if (vm.playerState == PlayingPlayerState::Buffering) {
            vm.bufferedMs = clampInt(vm.bufferedMs + dt * 4, 0, vm.durationMs);
            if (now >= s_bufferUntilMs) {
                vm.playerState = PlayingPlayerState::Playing;
            }
        } else if (vm.playerState == PlayingPlayerState::Playing) {
            vm.positionMs += dt;
            vm.bufferedMs = clampInt(vm.positionMs + plDu(tok::Playing::PlayerBufferAheadMs), 0, vm.durationMs);
            if (vm.positionMs >= vm.durationMs) {
                onReachedEnd();
            }
        }
    }

    /* 视图不订阅状态：只在可见时把变化推给视图，几何脏了才重排 */
    if (!s_active) {
        return;
    }
    playing::refresh();
    playing_input::sync(vm);
    if (s_hasFrame && playing::layoutDirty()) {
        playing::layout(s_frame);
    }
}

void onEnter(void *user)
{
    (void)user;
    PlayingVm &vm = playingVm();
    if (!s_lyricCountCaptured) {
        /* 只在第一次进入时记下完整句数：否则每次进入都拿「已被切条裁短过的」计数，
           反复切条会把尾部句子永久裁掉 */
        s_fullLyricCount = vm.lyricCount;
        s_lyricCountCaptured = true;
    }
    s_active = true;
    s_lastTickMs = lv_tick_get();
    if (s_tick == nullptr) {
        s_tick = lv_timer_create(onTick, plDu(tok::Playing::LyricTimestampPrecisionMs), nullptr);
    }
    /* 切回本页：进度 / 时间 / 当前句立即同步，歌词 300ms 回归居中（S8 §11.2） */
    playing::refresh();
    playing::requestCenter();
}

void onExit(void *user)
{
    (void)user;
    /* 只停视图推送，不删推进定时器：播放要在别的页面继续 */
    s_active = false;
}

int32_t opHeightDu(void *user)
{
    (void)user;
    return ui::playing(tok::Playing::OpHeight);
}

void build(lv_obj_t *root, void *user)
{
    (void)user;
    playing::build(root);

    PlayingInput input;
    playing::input(input);
    playing_input::attach(input);

    /* 推进定时器在页面创建时就建好并常驻：播放位置不能依赖页面可见性 */
    if (s_tick == nullptr) {
        s_lastTickMs = lv_tick_get();
        s_tick = lv_timer_create(onTick, plDu(tok::Playing::LyricTimestampPrecisionMs), nullptr);
    }
}

void onFrame(const UiPageFrame &frame, void *user)
{
    (void)user;
    s_frame = frame;
    s_hasFrame = true;
    /* 只重排：骨架每帧都可能变（Toast 推挤、Sheet 开合），全量 refresh() 交给
       推进定时器与 onThemeChanged */
    playing::layout(frame);
}

void onThemeChanged(void *user)
{
    (void)user;
    playing::refresh();
}

}  // namespace

PlayingVm &playingVm()
{
    static PlayingVm vm;
    return vm;
}

/*
 * 当前句下标：永远由 positionMs 推导，不独立存储（S7 §11 不变量 1）。
 * 判定粒度 = lyric.timestampPrecisionMs：一句要过了起点一个精度窗口才算「当前」，
 * 播放推进与拖拽回退都不会在边界上反复跳。
 */
uint8_t playingLyricIndexAt(const PlayingVm &vm, int32_t positionMs)
{
    if (vm.lyricCount == 0) {
        return 0;
    }
    const int32_t precisionMs = ui::playing(tok::Playing::LyricTimestampPrecisionMs);
    uint8_t index = 0;
    for (uint8_t i = 0; i < vm.lyricCount; ++i) {
        if (vm.lyrics[i].startMs + precisionMs <= positionMs) {
            index = i;
        } else {
            break;
        }
    }
    return index;
}

uint8_t playingCurrentLyric(const PlayingVm &vm)
{
    return playingLyricIndexAt(vm, vm.positionMs);
}

namespace playing_ctl {

void toggle()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (vm.pageState != PlayingPageState::Normal) {
        return;
    }
    switch (vm.playerState) {
        case PlayingPlayerState::Playing:
        case PlayingPlayerState::Buffering:
            vm.playerState = PlayingPlayerState::Paused;
            break;
        case PlayingPlayerState::Paused:
            vm.playerState = PlayingPlayerState::Playing;
            break;
        case PlayingPlayerState::Ended:
            vm.positionMs = 0;
            vm.bufferedMs = 0;
            vm.playerState = PlayingPlayerState::Playing;
            playing::requestCenter();
            break;
    }
}

bool prev()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (vm.pageState != PlayingPageState::Normal) {
        return false;
    }
    if (vm.positionMs > ui::threshold(tok::Threshold::PlayingPrevRestartMs) || vm.queueIndex == 0) {
        /* 已在首条且刚起播：仍然算生效——回到本条开头 */
        if (vm.positionMs > ui::threshold(tok::Threshold::PlayingPrevRestartMs)) {
            seek(0);
            return true;
        }
        UiOverlay::toast(UiToastType::Info, "已经是第一条");
        return false;
    }
    if (!loadTrack(static_cast<uint8_t>(vm.queueIndex - 1))) {
        UiOverlay::toast(UiToastType::Info, "云端内容尚未下载");
        return false;
    }
    enterBuffering();
    return true;
}

bool next()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (vm.pageState != PlayingPageState::Normal) {
        return false;
    }
    const uint8_t target = static_cast<uint8_t>(vm.queueIndex + 1);
    if (target >= vm.queueCount) {
        UiOverlay::toast(UiToastType::Info, "已经是最后一条");
        return false;
    }
    if (!loadTrack(target)) {
        UiOverlay::toast(UiToastType::Info, "云端内容尚未下载");
        return false;
    }
    enterBuffering();
    return true;
}

void seek(int32_t ms)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (vm.pageState != PlayingPageState::Normal) {
        return;
    }
    vm.positionMs = clampInt(ms, 0, vm.durationMs);
    vm.bufferedMs = clampInt(vm.positionMs + plDu(tok::Playing::PlayerBufferAheadMs), 0, vm.durationMs);
    vm.manualScrollMs = 0;
    if (vm.lyricStatus == PlayingLyricStatus::ManualScroll) {
        vm.lyricStatus = PlayingLyricStatus::Synced;
    }
    /* 位置变了：歌词 300ms standard 回归新当前句居中（S8 §4.2 / §5.2 / §6.1） */
    playing::requestCenter();
}

void lyricSeek(uint8_t index)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (index >= vm.lyricCount) {
        return;
    }
    seek(vm.lyrics[index].startMs);
    vm.lyricStatus = PlayingLyricStatus::Synced;
}

void viewToggle()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    vm.viewMode = vm.viewMode == PlayingViewMode::Lyric ? PlayingViewMode::Queue : PlayingViewMode::Lyric;
}

void queuePlay(uint8_t index)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (vm.pageState != PlayingPageState::Normal) {
        return;
    }
    if (!loadTrack(index)) {
        UiOverlay::toast(UiToastType::Info, "云端内容尚未下载");
        return;
    }
    enterBuffering();
    /* 不变量 2：切条后强制回歌词态 */
    vm.viewMode = PlayingViewMode::Lyric;
}

void queueTap(uint8_t index)
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (vm.pageState != PlayingPageState::Normal || index >= vm.queueCount) {
        return;
    }
    if (!vm.queue[index].available) {
        UiOverlay::toast(UiToastType::Info, "该内容在云端，联网后可播放");
        return;
    }
    if (static_cast<int32_t>(index) == vm.queueIndex) {
        /* 点当前条目 = 从头再听一遍，播放状态不变（S8 §7.1） */
        seek(0);
        return;
    }
    queuePlay(index);
}

void lyricReturnNow()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    vm.manualScrollMs = 0;
    if (vm.lyricStatus == PlayingLyricStatus::ManualScroll) {
        vm.lyricStatus = PlayingLyricStatus::Synced;
    }
}

void retry()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    s_pendingState = resolveLoadTarget();
    s_hasDeferred = true;
    s_skelStartMs = lv_tick_get();
    vm.pageState = PlayingPageState::Loading;
    vm.playerState = PlayingPlayerState::Paused;
}

void gotoWorkbench()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    /* 一律按 id 查注册表下标：navOrder 与下标只在「连续且唯一」时才相等，不能混用 */
    const int32_t index = UiPageRegistry::indexOf("workbench");
    if (index < 0) {
        return;
    }
    UiPager::setActive(static_cast<uint8_t>(index), true);
}

void toggleMute()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    vm.muted = !vm.muted;
}

void openVolume()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    playing::openVolumeSheet();
}

void onLyricManualScroll()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    PlayingVm &vm = playingVm();
    if (vm.pageState != PlayingPageState::Normal || vm.lyricStatus == PlayingLyricStatus::None) {
        return;
    }
    playing::stopScrollAnim();
    vm.lyricStatus = PlayingLyricStatus::ManualScroll;
    vm.manualScrollMs = plDu(tok::Playing::LyricManualHintSeconds) * 1000;
}

void onQueueManualScroll()
{
    /* 对外接口可能被服务侧从其它任务调用：与 LVGL 任务互斥（递归锁，LVGL 上下文里安全） */
    UiLock lock;
    playing::stopScrollAnim();
}

}  // namespace playing_ctl

UiPageContract pagePlayingContract()
{
    UiPageContract contract;
    contract.id = "playing";
    contract.title = "正在播放";
    contract.navOrder = 1;
    contract.opHeightDu = opHeightDu;
    contract.build = build;
    contract.onFrame = onFrame;
    contract.onThemeChanged = onThemeChanged;
    contract.onEnter = onEnter;
    contract.onExit = onExit;
    /* 预算见 docs/09 §5.1：正在播放 64 KB。
       封面已改为程序化生成（渐变 + 波形 + 时长角标），不解码位图；
       imageMaxPx 保留 210 作为「若将来改回真实位图」的上限声明（docs/09 §5.1 约束）。 */
    contract.heapBytes = 64U * 1024U;
    contract.imageMaxPx = 210;
    return contract;
}
