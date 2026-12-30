#pragma once

#include <cstdint>

#include "ui_icon.hpp"

/*
 * 工作台视图模型（S3 §6 .viewModel）：页面只读这份数据，状态表现归 S4，交互与动效归 S5。
 * 状态词与胶囊文案由 Agent 五态推导（S4 §2.1 / §2.2），这里只放服务侧提供的真实文本。
 */
enum class WorkbenchAgentState : uint8_t {
    Online,
    Thinking,
    Executing,
    PendingAuth,
    Error,
};

enum class WorkbenchVoicePhase : uint8_t {
    Idle,
    Listening,
    Understanding,
    Executing,
    Done,
};

/* 页面级四态（S4 §5）：空态由 logCount == 0 推导，待授权由 agentState 表达 */
enum class WorkbenchPageState : uint8_t {
    Normal,
    Loading,
    Error,
};

struct WorkbenchLogEntry {
    char text[64] = "";
    char time[16] = "";
    char desc[96] = "";  /* 活动详情 Sheet 的描述，最多 4 行 */
    int32_t cost = 0;    /* 额度消耗点数，0 = 元信息里不显示 */
    /* 按事件类型给图标：五条活动不该长一个样（S3 §6 / HANDOVER D3） */
    UiIconId icon = UiIconId::Info;
};

/* Agent 状态 Sheet 的步骤行（S5 §5.2） */
struct WorkbenchAgentStep {
    char name[32] = "";
    char cost[16] = ""; /* 右侧耗时，tabular */
    UiIconId icon = UiIconId::Info;
};

/* 额度明细 Sheet 的近 7 日消耗（S5 §5.3） */
struct WorkbenchQuotaDay {
    char date[16] = "";
    int32_t points = 0;
};

struct WorkbenchAuthItem {
    char name[32] = "";
    char desc[64] = "";
    UiIconId icon = UiIconId::Info;
};

struct WorkbenchVm {
    static constexpr uint8_t kMaxLogs = 10;      /* logCard.rowsMax */
    static constexpr uint8_t kMaxCommands = 4;   /* commandTile.maxCount */
    static constexpr uint8_t kMaxAuthItems = 2;  /* authSheet 两项起步 */
    static constexpr uint8_t kMaxSteps = 5;      /* Agent 状态 Sheet 步骤上限 */
    static constexpr uint8_t kMaxQuotaDays = 7;  /* 额度明细近 7 日 */
    static constexpr uint8_t kMaxCommandPool = 8; /* 指令配置可添加的名字池 */

    /* 页面级状态 */
    WorkbenchPageState pageState = WorkbenchPageState::Normal;
    char errorTitle[48] = "Agent 服务不可用";
    char errorReason[64] = "连接失败，请检查网络后重试";

    /* Agent 五态 */
    WorkbenchAgentState agentState = WorkbenchAgentState::Executing;
    char statusTask[96] = "整理今天的会议纪要并同步到日历";
    int32_t progressPermille = 420; /* > 0 确定进度；< 0 不确定进度；0 空轨道 */
    int32_t pendingAuthSeconds = 0;  /* 待授权倒计时，0 = 不显示后缀 */

    /* Agent 状态 Sheet */
    WorkbenchAgentStep steps[kMaxSteps] = {
        {"读取日历日程", "1.2s", UiIconId::Info},
        {"整理会议纪要", "3.8s", UiIconId::Check},
        {"生成摘要", "2.1s", UiIconId::Info},
        {"同步到日历", "0.9s", UiIconId::Check},
    };
    uint8_t stepCount = 4;
    uint8_t stepTotal = 7; /* > stepCount 时 Sheet 里显示「…还有 N 步」 */

    /* 额度 */
    int32_t quotaUsed = 5720;
    int32_t quotaTotal = 10000;
    WorkbenchQuotaDay quotaDays[kMaxQuotaDays] = {
        {"今天", 1320}, {"昨天", 980}, {"12-05", 860}, {"12-04", 1240},
        {"12-03", 640},  {"12-02", 420}, {"12-01", 260},
    };
    uint8_t quotaDayCount = 7;

    /* 日志 */
    WorkbenchLogEntry logs[kMaxLogs] = {
        {"已保存纪要到「会议」", "09:41", "纪要已按议题分段保存，并同步到「会议」文件夹。", 320, UiIconId::Check},
        {"正在生成摘要", "09:40", "正在把 40 分钟的录音压缩成 5 条要点。", 180, UiIconId::Command},
        {"已连接麦克风", "09:32", "麦克风已就绪，噪音水平正常。", 0, UiIconId::Mic},
        {"同步日历完成", "09:20", "未来 7 天的 12 个日程已写入日历。", 240, UiIconId::Clock},
        {"上次任务：整理纪要", "08:57", "上一轮整理已完成，共 3 个议题。", 560, UiIconId::Quota},
    };
    uint8_t logCount = 5;

    /* 快捷指令 */
    char commands[kMaxCommands][24] = {"总结", "翻译", "润色", "提纲"};
    uint8_t commandCount = 4;
    /* 指令配置可添加的名字池：设备没有输入法，v1 只做增删与改名 */
    char commandPool[kMaxCommandPool][24] = {"总结", "翻译", "润色", "提纲", "改写", "摘要", "问答", "待办"};
    uint8_t commandPoolCount = 8;

    /* 语音 */
    WorkbenchVoicePhase voicePhase = WorkbenchVoicePhase::Idle;
    char voiceHint[64] = "点击说话"; /* 聆听 / 理解 / 执行阶段放识别文本 */
    int32_t voiceLevelPermille = 0;  /* 音量 → 波形环半径 */
    int32_t voiceRingPermille = 0;   /* 语音内环确定进度 */

    /* 网络与离线队列 */
    bool networkOnline = true;
    uint8_t queueCount = 0; /* 离线待发送条数 → 提示行 */

    /* 待授权 Sheet */
    WorkbenchAuthItem authItems[kMaxAuthItems] = {
        {"读取日历", "允许访问未来 7 天的日程", UiIconId::Info},
        {"写入纪要", "把整理结果保存到「会议」", UiIconId::Check},
    };
    uint8_t authItemCount = 2;
};

/* 全局唯一实例；改数据后调 UiFrame::requestLayout() 让页面重排 */
WorkbenchVm &workbenchVm();
