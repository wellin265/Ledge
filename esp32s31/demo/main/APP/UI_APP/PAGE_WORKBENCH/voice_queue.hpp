#pragma once

#include <cstdint>

/*
 * 离线语音队列（S4 §7.1）。
 * 断网期间录制的语音入队，网络恢复后串行重发；队列只通过提示行「待发送 N 条」与 Toast 表达，
 * 不新增任何常驻 UI。发送本身由外部注入的回调完成，本类只管顺序、退避、重试与过期。
 */
class VoiceQueue {
public:
    /* 发送回调：在 pump() 里**同步**调用，而 pump() 跑在 LVGL 定时器上下文。
       因此回调必须立即返回（非阻塞）：要么把请求丢给服务侧任务，要么直接返回失败。
       在回调里等网络会把整个 UI 卡住。返回 true = 已受理，false = 失败并进入退避重试。 */
    using SendFn = bool (*)(const char *uuid, uint32_t durationMs, void *user);
    /* 丢弃回调：某条重试用尽后触发，droppedTotal 是累计丢弃数 */
    using DropFn = void (*)(uint8_t droppedTotal, void *user);

    static constexpr uint8_t kCapacity = 20;   /* 容量上限，超出拒绝新入队 */
    static constexpr uint8_t kMaxRetries = 5;  /* 单条最大重试次数 */
    static constexpr uint32_t kExpireMs = 24U * 60U * 60U * 1000U;

    void setSender(SendFn fn, void *user);
    void setDropHandler(DropFn fn, void *user);

    /* 网络状态变化；恢复后延迟 300ms 才开始重发 */
    void setOnline(bool online, uint32_t nowMs);

    /* 入队；队列已满或时长超限时返回 false，由调用方出 warn Toast */
    bool push(uint32_t durationMs, uint32_t nowMs);

    /* 推进重发：串行、按退避间隔、过期条目静默丢弃。
       nowMs 传 lv_tick_get()；内部一律按 int32 差值比较，tick 回绕（49.7 天）不会误判。 */
    void pump(uint32_t nowMs);

    /* 清空队列；累计丢弃数一并归零（调用方必须同步重置自己记的「上次丢弃数」） */
    void clear();
    uint8_t size() const;
    bool empty() const;
    uint8_t dropped() const;

    /* 验收测试用：强制丢弃队首一条（与「重试用尽」等价），会触发丢弃回调 */
    void debugDropOne();

private:
    struct Entry {
        char uuid[37] = "";
        uint32_t durationMs = 0;
        uint32_t enqueueMs = 0;
        uint32_t nextTryMs = 0;
        uint8_t retries = 0;
    };

    static uint32_t backoffMs(uint8_t retries);
    static void makeUuid(char *out, std::size_t outSize);

    Entry m_items[kCapacity] = {};
    uint8_t m_head = 0;
    uint8_t m_count = 0;
    uint8_t m_dropped = 0;
    bool m_online = true;
    bool m_sending = false;
    SendFn m_send = nullptr;
    void *m_sendUser = nullptr;
    DropFn m_drop = nullptr;
    void *m_dropUser = nullptr;
};
