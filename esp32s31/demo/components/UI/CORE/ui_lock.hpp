#pragma once

#include <cstdint>

#include "esp_lvgl_port.h"

/*
 * LVGL 锁的 RAII 守卫。
 *
 * 业务侧对外接口（workbench_ctl / playing_ctl）会直接改 LVGL 对象，必须与 LVGL 任务互斥：
 *   - LVGL 任务在跑 lv_timer_handler() 时全程持锁（见 esp_lvgl_port.c 的 lvgl_port_task）；
 *   - lvgl_port_lock 用的是递归互斥，所以在 LVGL 上下文里嵌套加锁是安全的、不会自锁；
 *   - 从其它任务调用时，这里提供的互斥才是真正生效的那一层。
 *
 * 超时给有限上限：lvgl_port_lock(0) 是无限等待，调用方会被永久挂住。
 * 极小概率超时时只记一条错误日志、继续执行（与加锁前的行为一致，不会更差）。
 */
class UiLock {
public:
    explicit UiLock(uint32_t timeoutMs = 1000) : m_locked(lvgl_port_lock(timeoutMs))
    {
    }

    ~UiLock()
    {
        if (m_locked) {
            lvgl_port_unlock();
        }
    }

    UiLock(const UiLock &) = delete;
    UiLock &operator=(const UiLock &) = delete;

    bool locked() const
    {
        return m_locked;
    }

private:
    bool m_locked;
};
