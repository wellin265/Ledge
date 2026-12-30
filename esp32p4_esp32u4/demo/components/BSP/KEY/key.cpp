/*
 * GPIO 按键（松开触发）实现
 * 时序：原始电平变化 → 持续 debounce_ms 后更新 stable 状态 → 稳定按下只记录时刻 →
 *       稳定松开时才判定：按住时长 < long_press_guard_ms 发 CLICK，否则忽略。
 */
#include "key.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"

static constexpr const char *TAG = "KEY";

Key::Key(const KeyConfig &cfg) : m_cfg(cfg)
{
}

uint64_t Key::nowMs() const
{
    return static_cast<uint64_t>(esp_timer_get_time() / 1000LL);
}

bool Key::rawPressed() const
{
    if (m_cfg.key_io == GPIO_NUM_NC) {
        return false;
    }
    const int level = gpio_get_level(m_cfg.key_io);
    return m_cfg.active_low ? (level == 0) : (level != 0);
}

esp_err_t Key::init()
{
    if (m_inited) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(m_cfg.key_io != GPIO_NUM_NC, ESP_ERR_INVALID_ARG, TAG, "key_io 未配置");
    ESP_RETURN_ON_FALSE(m_cfg.debounce_ms > 0 && m_cfg.long_press_guard_ms > m_cfg.debounce_ms,
                        ESP_ERR_INVALID_ARG, TAG, "消抖或长按保护参数非法");

    gpio_config_t io_cfg = {};
    io_cfg.pin_bit_mask = (1ULL << static_cast<int>(m_cfg.key_io));
    io_cfg.mode = GPIO_MODE_INPUT;
    io_cfg.pull_up_en = (m_cfg.internal_pullup && m_cfg.active_low) ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    io_cfg.pull_down_en = (m_cfg.internal_pullup && !m_cfg.active_low) ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
    io_cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_RETURN_ON_ERROR(gpio_config(&io_cfg), TAG, "按键 GPIO 配置失败");

    /* 初始化当前电平但不立即判定为稳定状态，交给首次消抖处理 */
    m_raw_down = rawPressed();
    m_stable_down = m_raw_down;
    m_last_raw_change_ms = nowMs();
    m_press_start_ms = m_last_raw_change_ms;
    m_last_duration_ms = 0;
    m_state = State::WAIT_INITIAL_RELEASE;
    m_inited = true;
    ESP_LOGI(TAG, "按键就绪: IO=%d, active_%s, debounce=%ums, 长按保护=%ums (<4s PMIC 关机)",
             static_cast<int>(m_cfg.key_io), m_cfg.active_low ? "low" : "high",
             static_cast<unsigned>(m_cfg.debounce_ms), static_cast<unsigned>(m_cfg.long_press_guard_ms));
    return ESP_OK;
}

bool Key::updateDebounce(bool raw_down, uint64_t now)
{
    if (raw_down != m_raw_down) {
        m_raw_down = raw_down;
        m_last_raw_change_ms = now;
        return false;
    }
    if (raw_down != m_stable_down && (now - m_last_raw_change_ms) >= m_cfg.debounce_ms) {
        m_stable_down = raw_down;
        return true; /* 消抖后的稳定状态发生跳变 */
    }
    return false;
}

KeyEvent Key::poll()
{
    if (!m_inited) {
        return KEY_EVENT_NONE;
    }
    const uint64_t now = nowMs();
    const bool changed = updateDebounce(rawPressed(), now);

    switch (m_state) {
    case State::WAIT_INITIAL_RELEASE:
        /* 上电若按住电源键开机，松开时不报错也不触发单击，松开消抖后才进入 IDLE */
        if (!m_stable_down) {
            m_state = State::IDLE;
        }
        break;

    case State::IDLE:
        if (changed && m_stable_down) {
            m_press_start_ms = now;
            m_state = State::PRESSING;
        }
        break;

    case State::PRESSING: {
        const uint64_t held_ms = now - m_press_start_ms;
        if (held_ms >= m_cfg.stuck_reset_ms) {
            /* 异常保护：长时间未收到释放只重置状态机，不发 CLICK */
            ESP_LOGW(TAG, "按键持续按住超过 %u ms，状态机复位等待重新释放", static_cast<unsigned>(held_ms));
            m_state = State::WAIT_INITIAL_RELEASE;
            break;
        }
        if (changed && !m_stable_down) {
            m_last_duration_ms = static_cast<uint32_t>(held_ms);
            m_state = State::IDLE;
            if (m_last_duration_ms < m_cfg.long_press_guard_ms) {
                return KEY_EVENT_CLICK;
            }
            return KEY_EVENT_IGNORED_LONG;
        }
        break;
    }
    }
    return KEY_EVENT_NONE;
}
