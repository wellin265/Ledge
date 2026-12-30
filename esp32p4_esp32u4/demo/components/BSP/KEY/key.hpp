#pragma once

#include <cstdint>

#include "driver/gpio.h"
#include "esp_err.h"

enum KeyEvent {
    KEY_EVENT_NONE = 0,
    KEY_EVENT_CLICK = 1,          /* 松开触发的有效单击（业务动作只响应此事件） */
    KEY_EVENT_IGNORED_LONG = 2,   /* 按住时长达到长按门限后松开，不触发单击，仅供调试统计 */
};

/**
 * @brief 按键配置（与 AXP2101 PWRON 共用物理按键）
 *
 * 硬件约束：PMIC PWRON 长按 4s 会硬件关机，因此 Key 绝不在按下时触发业务动作，
 * 必须经历「按下消抖 → 稳定释放消抖」且总时长小于 long_press_guard_ms 才发 KEY_EVENT_CLICK。
 */
struct KeyConfig {
    gpio_num_t key_io = GPIO_NUM_NC;  /* 本板由业务层传入 GPIO13 */
    bool active_low = true;           /* 按下接地为低电平 */
    bool internal_pullup = true;      /* 启用内部上拉（按下低有效时） */
    uint32_t debounce_ms = 30;        /* 电平消抖时间 */
    uint32_t long_press_guard_ms = 3500; /* 小于 PMIC 4s 关机时间，超过则不视为短按单击 */
    uint32_t stuck_reset_ms = 15000;  /* 异常卡死保护：单次按住超过该时间强制复位到等待释放 */
};

/**
 * @brief GPIO 按键（松开触发）驱动
 *
 * 由外部任务以固定周期（建议 10ms）调用 poll()；驱动自身不创建任务。
 * 上电或重启后若按键正处于按住状态，必须先稳定松开一次建立基线，之后按动才有效。
 */
class Key {
public:
    explicit Key(const KeyConfig &cfg = {});
    ~Key() = default;
    Key(const Key &) = delete;
    Key &operator=(const Key &) = delete;

    esp_err_t init();
    /* 非阻塞轮询，返回本轮产生的事件；按下过程只记状态，不产生 CLICK */
    KeyEvent poll();

    bool initialized() const { return m_inited; }
    bool rawPressed() const;
    bool stablePressed() const { return m_stable_down; }
    uint32_t lastPressDurationMs() const { return m_last_duration_ms; }

private:
    enum class State : uint8_t {
        WAIT_INITIAL_RELEASE = 0,  /* 上电基线未建立：必须先读到释放 */
        IDLE,
        PRESSING,
    };

    uint64_t nowMs() const;
    bool updateDebounce(bool raw_down, uint64_t now);

    KeyConfig m_cfg;
    State m_state = State::WAIT_INITIAL_RELEASE;
    bool m_raw_down = false;
    bool m_stable_down = false;
    uint64_t m_last_raw_change_ms = 0;
    uint64_t m_press_start_ms = 0;
    uint32_t m_last_duration_ms = 0;
    bool m_inited = false;
};
