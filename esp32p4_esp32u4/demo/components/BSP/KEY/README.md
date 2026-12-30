# KEY — 与 AXP2101 PWRON 共用的电源按键驱动（松开触发）

## 硬件连接

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| KEY（PWRON 复用） | GPIO13（业务层传入） | 按下接地为低（`active_low=true`），开启内部上拉 |
| AXP2101 硬件关机 | PMIC 内部 PWRON | 长按 **4s** 由 PMIC 硬件强制关机，软件无需也无法拦截 |

## 设计要点（为什么不按下触发）

1. **按下只记录时间戳，不发出任何业务事件**；只有消抖后的**松开**才触发 `KEY_EVENT_CLICK`。
2. 若按住时长 ≥ `long_press_guard_ms`（默认 **3500 ms**，小于 4s 硬件关机）才松开，返回 `KEY_EVENT_IGNORED_LONG` 而不触发业务动作——避免用户长按准备关机时先误触发一次功能切换。
3. 上电时若用户正按住按键开机，`init()` 进入 `WAIT_INITIAL_RELEASE`：必须稳定松开一次后才开始接受下一次按键，杜绝开机那次按压在松开时被误判成一次单击。
4. 驱动自身不建任务；本工程由 `freertos_demo()` 注册的 `key_test_task` 每 **10 ms** 调一次 `poll()`（优先级 4，钉在 CPU0）。业务层 `key_test_task` 在 `KEY_EVENT_CLICK` 之上再做 **500 ms 多击手势窗口**：窗口内单击 1 次且当前在仪表盘页 → 计数器 +1 并联动播放 DAC 1kHz 提示音与 MIC 测试（在 USB 磁盘模式 → 退出 USB，在播放器页 → 播放/暂停）；500 ms 内双击 → 切换仪表盘/播放器页；连击达到 3 次 → 立即进入/退出 USB 磁盘模式。因此短按松开后业务动作最多延迟约 500 ms 才执行，`KEY_EVENT_IGNORED_LONG` 会清空待处理多击计数。

## 用法示例

```cpp
KeyConfig cfg = {};
cfg.key_io = GPIO_NUM_13;
static Key key(cfg);
ESP_ERROR_CHECK(key.init());
/* 在 freertos_demo 注册的任务中： */
while (1) {
    KeyEvent ev = key.poll();
    if (ev == KEY_EVENT_CLICK) { /* 处理单击 */ }
    vTaskDelay(pdMS_TO_TICKS(10));
}
```

## 配置字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `key_io` | `GPIO_NUM_NC` | 按键 GPIO（业务层必填） |
| `active_low` | `true` | 按下为低电平 |
| `internal_pullup` | `true` | 启用内部上拉 |
| `debounce_ms` | `30` | 消抖时间 |
| `long_press_guard_ms` | `3500` | 超过该时长的按压在松开时不产生 CLICK |
| `stuck_reset_ms` | `15000` | 持续按住超时复位保护 |

## 方法

| 方法 | 说明 |
| --- | --- |
| `esp_err_t init()` | 配置 GPIO 并进入基线状态（幂等） |
| `KeyEvent poll()` | 周期调用；返回 `NONE` / `CLICK` / `IGNORED_LONG` |
| `rawPressed()` / `stablePressed()` | 原始/消抖后按下状态 |
| `lastPressDurationMs()` | 最近一次完成按压的毫秒时长 |
