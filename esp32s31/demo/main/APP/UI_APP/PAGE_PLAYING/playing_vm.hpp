#pragma once

#include <cstdint>

/*
 * 正在播放视图模型（S6 §6 .viewModel / S7 §11）：页面只读这份数据。
 * 本页播放的是会议录音回放 / Agent 语音摘要播报：封面是会议缩略图，歌词是转写文本，
 * 不出现专辑、歌手、歌单等音乐语汇（S6 §1）。
 */
enum class PlayingViewMode : uint8_t {
    Lyric,  /* 转写文本 */
    Queue,  /* 接下来播放 */
};

/* 播放四态（S7 §2.1） */
enum class PlayingPlayerState : uint8_t {
    Playing,
    Paused,
    Buffering,
    Ended,
};

/* 歌词四态（S7 §4） */
enum class PlayingLyricStatus : uint8_t {
    Synced,        /* 三档着色 + 当前句自动居中 */
    ManualScroll,  /* 用户滚走，顶部出倒计时提示条 */
    None,          /* 无歌词空态 */
    Loading,       /* 骨架行 */
};

/* 页面四态（S7 §7；待授权不适用） */
enum class PlayingPageState : uint8_t {
    Normal,
    Loading,
    Empty,
    Error,
};

/* 一句转写文本；startMs 供 S8 点击跳句使用 */
struct PlayingLyricLine {
    char text[96] = "";
    int32_t startMs = 0;
};

struct PlayingQueueItem {
    char title[48] = "";
    char subtitle[48] = "";
    char duration[16] = "";
    bool available = true; /* false = 云端未下载，置灰且时长显示「云端」（S7 §5.1） */
};

struct PlayingVm {
    static constexpr uint8_t kMaxLyricLines = 32;
    static constexpr uint8_t kMaxQueueItems = 8;

    PlayingPageState pageState = PlayingPageState::Normal;
    char errorReason[96] = "";

    /* 曲目信息（S6 §3.3） */
    char trackTitle[96] = "周会纪要：40 分钟压成 5 条要点";
    char trackSource[48] = "会议录音 · 09:38";
    /* 封面恒由程序化生成（渐变底 + 波形 + 时长角标），不再有「有无封面」两种形态 */

    /* 播放进度（S6 §5.1 / §5.2 / S7 §2） */
    PlayingPlayerState playerState = PlayingPlayerState::Paused;
    int32_t positionMs = 0;
    int32_t durationMs = 578000;
    int32_t bufferedMs = 0;

    /* 转写文本（S6 §3.4 / S7 §4） */
    PlayingLyricLine lyrics[kMaxLyricLines] = {
        {"大家好，今天的周会我们过三件事。", 0},
        {"第一，上周的发布按计划完成了。", 6800},
        {"第二，录音转写的准确率提升到百分之九十六。", 15200},
        {"第三，下周开始接入语音摘要。", 27400},
        {"剩下的时间留给提问。", 36000},
        {"关于语音摘要，我想补充一点。", 42500},
        {"摘要要保留结论和待办，不要照抄全文。", 51200},
        {"另外，导出格式要支持纯文本。", 63800},
        {"这个需求我记下来了。", 72100},
        {"还有一件事，纪要需要按议题分段。", 80500},
        {"分段之后检索会方便很多。", 91200},
        {"好，那我们下周看效果。", 101500},
        {"散会之前确认一下待办归属。", 110200},
        {"纪要整理由我来负责。", 118900},
        {"同步日历我来跟进。", 126300},
        {"那就到这里，谢谢大家。", 133800},
    };
    uint8_t lyricCount = 16;
    PlayingLyricStatus lyricStatus = PlayingLyricStatus::Synced;
    int32_t manualScrollMs = 0; /* 手动滚动剩余倒计时，5000 → 0（S7 §4.2） */

    /* 接下来播放（S6 §3.5 / S7 §5） */
    PlayingQueueItem queue[kMaxQueueItems] = {
        {"周会纪要：40 分钟压成 5 条要点", "会议录音 · 今天", "09:38", true},
        {"产品评审录音", "会议录音 · 昨天", "38:20", true},
        {"客户访谈纪要", "会议录音 · 12-05", "52:07", true},
        {"季度复盘摘要", "AI 摘要 · 12-03", "06:45", true},
        {"技术方案讨论", "会议录音 · 12-02", "41:33", false},
        {"设计走查记录", "会议录音 · 12-01", "27:18", false},
        {"招聘面试复盘", "会议录音 · 11-28", "33:50", false},
        {"月度经营分析", "AI 摘要 · 11-26", "08:24", false},
    };
    uint8_t queueCount = 8;
    uint8_t queueIndex = 0;

    PlayingViewMode viewMode = PlayingViewMode::Lyric;

    /* 辅助行（S6 §5.4 / S7 §6） */
    int32_t volumePermille = 700;
    bool muted = false;

    /* 断网：本地音频照常播放，歌词退化为空态、队列云端条目置灰（S7 §8） */
    bool offline = false;
};

/* 全局唯一实例；改数据后调 UiFrame::requestLayout() 让页面重排 */
PlayingVm &playingVm();

/*
 * 当前句下标：永远由 positionMs 推导，不独立存储（S7 §11 不变量 1）。
 * 判定粒度 = lyric.timestampPrecisionMs，精度内不重复触发切换。
 */
uint8_t playingCurrentLyric(const PlayingVm &vm);

/* 同上，但按任意位置推导：进度条拖拽预览用（S8 §5.1 拖拽中当前句跟手指位置） */
uint8_t playingLyricIndexAt(const PlayingVm &vm, int32_t positionMs);
