#include "ui_gesture.hpp"

#include <cmath>

#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_frame.hpp"
#include "ui_tokens.hpp"

namespace {
constexpr const char *TAG = "UI_GESTURE";
constexpr uint32_t kPollPeriodMs = 8;
constexpr float kDegToRad = 3.14159265358979F / 180.0F;

int32_t absOf(int32_t v)
{
    return v < 0 ? -v : v;
}
}  // namespace

lv_timer_t *UiGesture::s_timer = nullptr;
lv_indev_t *UiGesture::s_indev = nullptr;
UiGesture::Entry UiGesture::s_entries[UiGesture::kMaxEntries] = {};
UiNavCallbacks UiGesture::s_nav{};
bool UiGesture::s_modal = false;

bool UiGesture::s_pressed = false;
bool UiGesture::s_suppressUntilRelease = false;
bool UiGesture::s_swipeLatched = false;
bool UiGesture::s_navAllowed = false;
bool UiGesture::s_navActive = false;
UiGesture::Dir UiGesture::s_dir = UiGesture::Dir::Undecided;
int32_t UiGesture::s_startX = 0;
int32_t UiGesture::s_startY = 0;
int32_t UiGesture::s_dx = 0;
int32_t UiGesture::s_dy = 0;
const UiGesture::Entry *UiGesture::s_longPressEntry = nullptr;
const UiGesture::Entry *UiGesture::s_touchEntry = nullptr;
lv_obj_t *UiGesture::s_pressedObj = nullptr;
bool UiGesture::s_touchLive = false;
bool UiGesture::s_longPressFired = false;
int32_t UiGesture::s_pressStartMs = 0;

int32_t UiGesture::s_sampleTime[UiGesture::kMaxSamples] = {};
int32_t UiGesture::s_sampleX[UiGesture::kMaxSamples] = {};
uint8_t UiGesture::s_sampleCount = 0;
uint8_t UiGesture::s_sampleHead = 0;

void UiGesture::init()
{
    if (s_timer != nullptr) {
        return;
    }

    for (lv_indev_t *indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            s_indev = indev;
            break;
        }
    }
    if (s_indev == nullptr) {
        ESP_LOGE(TAG, "找不到指针输入设备，手势仲裁不可用");
        return;
    }

    /* LVGL 默认 10px 就判为滚动，框架要 GestureSwipe（24du）：两套阈值不同源时，
       同一根手指上会出现框架锁横向翻页、LVGL 同时纵向滚动。统一到框架阈值
       （接口收 uint8_t，夹一下）。 */
    const int32_t limitPx = UiBoard::px(ui::threshold(tok::Threshold::GestureSwipe));
    lv_indev_set_scroll_limit(s_indev, static_cast<uint8_t>(limitPx > 255 ? 255 : limitPx));

    s_timer = lv_timer_create(poll, kPollPeriodMs, nullptr);
}

void UiGesture::destroy()
{
    if (s_timer != nullptr) {
        lv_timer_delete(s_timer);
        s_timer = nullptr;
    }
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        s_entries[i] = Entry{};
    }
    s_indev = nullptr;
    s_nav = UiNavCallbacks{};
    s_modal = false;
    resetTouch();
    s_swipeLatched = false;
}

bool UiGesture::declare(lv_obj_t *obj, UiGestureConsume consume, int32_t longPressMs, UiLongPressCb onLongPress,
                        void *user)
{
    if (obj == nullptr) {
        return false;
    }

    int32_t slot = -1;
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            slot = i;
            break;
        }
        if (slot < 0 && s_entries[i].obj == nullptr) {
            slot = i;
        }
    }
    if (slot < 0) {
        ESP_LOGW(TAG, "手势声明表已满（上限 %u），本次声明被放弃", static_cast<unsigned>(kMaxEntries));
        return false;
    }

    const bool isNew = s_entries[slot].obj == nullptr;
    s_entries[slot].obj = obj;
    s_entries[slot].consume = consume;
    s_entries[slot].longPressMs = longPressMs;
    s_entries[slot].onLongPress = onLongPress;
    s_entries[slot].user = user;
    if (isNew) {
        lv_obj_add_event_cb(obj, onObjDeleted, LV_EVENT_DELETE, nullptr);
    }
    return true;
}

void UiGesture::revoke(lv_obj_t *obj)
{
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            s_entries[i] = Entry{};
        }
    }
    if (s_touchEntry != nullptr && s_touchEntry->obj == obj) {
        s_touchEntry = nullptr;
        s_touchLive = false;
    }
}

void UiGesture::setTouchHandler(lv_obj_t *obj, UiTouchCb cb, void *user)
{
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            s_entries[i].onTouch = cb;
            s_entries[i].touchUser = user;
            return;
        }
    }
    ESP_LOGE(TAG, "跟手回调只能挂在已声明的控件上");
}

bool UiGesture::isSwiping()
{
    /* 不看输入设备的实时状态：点击在 LVGL 的输入周期里发出，那时设备已经松开，
       实时状态必然是 RELEASED，判据永远为假。锁存由 beginTouch() 清、
       方向锁定并作废按压时置位，覆盖「松手之后、点击发出之前」这段空窗。 */
    return s_swipeLatched;
}

void UiGesture::setNavCallbacks(const UiNavCallbacks &cb)
{
    s_nav = cb;
}

void UiGesture::setModal(bool modal)
{
    s_modal = modal;
}

bool UiGesture::isModal()
{
    return s_modal;
}

lv_indev_t *UiGesture::pointer()
{
    return s_indev;
}

uint8_t UiGesture::declaredCount()
{
    uint8_t count = 0;
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj != nullptr) {
            ++count;
        }
    }
    return count;
}

uint8_t UiGesture::capacity()
{
    return kMaxEntries;
}

void UiGesture::poll(lv_timer_t *timer)
{
    (void)timer;

    if (s_indev == nullptr) {
        return;
    }

    lv_point_t point{};
    lv_indev_get_point(s_indev, &point);
    const bool pressed = lv_indev_get_state(s_indev) == LV_INDEV_STATE_PRESSED;

    if (pressed) {
        if (s_suppressUntilRelease) {
            return;
        }
        if (!s_pressed) {
            beginTouch(point);
        } else {
            moveTouch(point);
        }
        return;
    }

    if (s_pressed) {
        endTouch();
    } else {
        /* 空闲轮询才清锁存：此时 LVGL 已经把这次松手的 CLICKED 派发完了
           （indev->state 在 lv_indev_read 里先于 indev_pointer_proc 写入，
           轮询看到 RELEASED 说明整个读取与派发都已结束），
           再等一轮是为了连「按下-抬起都落在两次轮询之间」的漏检也覆盖掉 */
        s_swipeLatched = false;
    }
    s_suppressUntilRelease = false;
}

void UiGesture::beginTouch(const lv_point_t &point)
{
    s_pressed = true;
    s_dir = Dir::Undecided;
    s_swipeLatched = false;
    s_navActive = false;
    s_dx = 0;
    s_dy = 0;
    s_startX = point.x;
    s_startY = point.y;
    s_pressStartMs = static_cast<int32_t>(lv_tick_get());
    s_longPressEntry = nullptr;
    s_longPressFired = false;
    s_touchEntry = nullptr;
    s_touchLive = false;
    s_sampleCount = 0;
    s_sampleHead = 0;
    pushSample(s_pressStartMs, point.x);

    /* 分区判定：状态栏 / 指示器 / Banner 吞掉所有手势；Toast 与底部安全区放行 */
    bool navAllowed = !s_modal;
    const UiZone zone = UiFrame::zoneAt(point.x, point.y);
    switch (zone) {
    case UiZone::Statusbar:
    case UiZone::Indicator:
    case UiZone::Banner:
        navAllowed = false;
        break;
    case UiZone::Content: {
        /* Sheet 打开期间遮罩盖住整页：页面控件的声明一律不生效，否则会隔着遮罩点穿 */
        lv_obj_t *hit = nullptr;
        const Entry *entry = s_modal ? nullptr : entryAt(point, &hit);
        s_pressedObj = hit;
        if (entry != nullptr) {
            if (entry->consume == UiGestureConsume::All) {
                navAllowed = false;
            }
            if (entry->longPressMs > 0 && entry->onLongPress != nullptr) {
                s_longPressEntry = entry;
            }
            if (entry->onTouch != nullptr) {
                s_touchEntry = entry;
                s_touchLive = true;
                entry->onTouch(entry->obj, UiTouchPhase::Down, 0, 0, entry->touchUser);
            }
        }
        break;
    }
    case UiZone::Toast:
    case UiZone::SafeBottom:
    default:
        break;
    }
    s_navAllowed = navAllowed;
}

void UiGesture::cancelTouch()
{
    if (s_touchLive && s_touchEntry != nullptr) {
        s_touchLive = false;
        /* 按压不再属于该控件：按压反馈与点击都必须收掉 */
        lv_obj_send_event(s_touchEntry->obj, LV_EVENT_PRESS_LOST, nullptr);
        if (s_touchEntry->onTouch != nullptr) {
            s_touchEntry->onTouch(s_touchEntry->obj, UiTouchPhase::Cancel, s_dx, s_dy, s_touchEntry->touchUser);
        }
    }

    /* LVGL 进滚动态时只摘掉 PRESSED 状态、不发 PRESS_LOST（lv_indev_scroll.c），
       按压反馈（UiPress）要等松手的 RELEASED 才回弹，整个拖动过程控件都停在按下态。
       这里按命中对象补发一次；已经随 s_touchEntry 发过的对象不重复发。 */
    if (s_pressedObj != nullptr && (s_touchEntry == nullptr || s_pressedObj != s_touchEntry->obj)) {
        lv_obj_send_event(s_pressedObj, LV_EVENT_PRESS_LOST, nullptr);
    }
    s_pressedObj = nullptr;
}

void UiGesture::moveTouch(const lv_point_t &point)
{
    const int32_t dx = point.x - s_startX;
    const int32_t dy = point.y - s_startY;
    const int32_t adx = absOf(dx);
    const int32_t ady = absOf(dy);
    s_dx = dx;
    s_dy = dy;
    pushSample(static_cast<int32_t>(lv_tick_get()), point.x);

    if (s_dir == Dir::Undecided) {
        const int32_t threshold = UiBoard::px(ui::threshold(tok::Threshold::GestureSwipe));
        if (adx >= threshold || ady >= threshold) {
            const float tanH = std::tan(static_cast<float>(ui::threshold(tok::Threshold::GestureAngleHorizontalDeg)) *
                                        kDegToRad);
            const float tanV = std::tan(static_cast<float>(ui::threshold(tok::Threshold::GestureAngleVerticalDeg)) *
                                        kDegToRad);
            if (static_cast<float>(ady) <= static_cast<float>(adx) * tanH) {
                s_dir = Dir::Horizontal;
            } else if (static_cast<float>(ady) >= static_cast<float>(adx) * tanV) {
                s_dir = Dir::Vertical;
            }
            /* 30°–60° 死区：不判定，继续累积位移后重算 */
        }

        if (s_dir == Dir::Horizontal && s_navAllowed && s_nav.canBegin != nullptr && s_nav.canBegin(s_nav.user)) {
            s_navActive = true;
            if (s_nav.begin != nullptr) {
                s_nav.begin(s_nav.user);
            }
        }

        /* 方向锁定后，只有 consume: all 的控件继续跟手，其余控件的按压到此为止 */
        if (s_dir != Dir::Undecided && (s_navActive || s_touchEntry == nullptr ||
                                        s_touchEntry->consume != UiGestureConsume::All)) {
            s_swipeLatched = true;
            cancelTouch();
        }
    }

    if (s_navActive && s_nav.move != nullptr) {
        s_nav.move(dx, s_nav.user);
    }

    if (s_touchLive && s_touchEntry != nullptr && s_touchEntry->onTouch != nullptr) {
        s_touchEntry->onTouch(s_touchEntry->obj, UiTouchPhase::Move, dx, dy, s_touchEntry->touchUser);
    }

    /* 长按：方向未锁定且位移在容差内；触发后本次触摸不再产生点击 */
    if (s_longPressEntry != nullptr && !s_longPressFired && s_dir == Dir::Undecided) {
        const int32_t slop = UiBoard::px(ui::threshold(tok::Threshold::GestureLongPressSlop));
        const int32_t elapsed = static_cast<int32_t>(lv_tick_get()) - s_pressStartMs;
        if (adx < slop && ady < slop && elapsed >= s_longPressEntry->longPressMs) {
            s_longPressFired = true;
            s_longPressEntry->onLongPress(s_longPressEntry->obj, s_longPressEntry->user);
            lv_indev_reset(s_indev, nullptr);
            lv_indev_wait_release(s_indev);
            s_suppressUntilRelease = true;
        }
    }
}

void UiGesture::endTouch()
{
    if (s_navActive && s_nav.end != nullptr) {
        s_nav.end(s_dx, velocityDuPerSec(), s_nav.user);
    }
    if (s_touchLive && s_touchEntry != nullptr && s_touchEntry->onTouch != nullptr) {
        s_touchEntry->onTouch(s_touchEntry->obj, UiTouchPhase::Up, s_dx, s_dy, s_touchEntry->touchUser);
    }
    resetTouch();
}

void UiGesture::resetTouch()
{
    s_pressed = false;
    s_navActive = false;
    s_navAllowed = false;
    s_dir = Dir::Undecided;
    s_dx = 0;
    s_dy = 0;
    s_longPressEntry = nullptr;
    s_touchEntry = nullptr;
    s_pressedObj = nullptr;
    s_touchLive = false;
    s_longPressFired = false;
    s_sampleCount = 0;
    s_sampleHead = 0;
}

const UiGesture::Entry *UiGesture::entryAt(const lv_point_t &point, lv_obj_t **hitOut)
{
    lv_point_t p = point;
    lv_obj_t *hit = lv_indev_search_obj(UiFrame::root(), &p);
    if (hitOut != nullptr) {
        *hitOut = hit;
    }
    if (hit != nullptr) {
        const Entry *entry = findEntry(hit);
        if (entry != nullptr) {
            return entry;
        }
    }

    /* 声明对象未开启 CLICKABLE 时命中测试拿不到，退回按注册表几何判定 */
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == nullptr) {
            continue;
        }
        /* 几何兜底必须自己排除隐藏对象：lv_indev_search_obj 会跳过 HIDDEN，
           这里不查就会让「已 declare 但被隐藏」的控件继续吃掉点击。
           页面目前靠显式 revoke 规避，但那是易漏的手工约定。 */
        if (lv_obj_has_flag(s_entries[i].obj, LV_OBJ_FLAG_HIDDEN)) {
            continue;
        }
        lv_area_t area{};
        lv_obj_get_coords(s_entries[i].obj, &area);
        if (p.x >= area.x1 && p.x <= area.x2 && p.y >= area.y1 && p.y <= area.y2) {
            return &s_entries[i];
        }
    }
    return nullptr;
}

const UiGesture::Entry *UiGesture::findEntry(lv_obj_t *obj)
{
    for (lv_obj_t *cur = obj; cur != nullptr; cur = lv_obj_get_parent(cur)) {
        for (uint8_t i = 0; i < kMaxEntries; ++i) {
            if (s_entries[i].obj == cur) {
                return &s_entries[i];
            }
        }
    }
    return nullptr;
}

void UiGesture::onObjDeleted(lv_event_t *e)
{
    lv_obj_t *obj = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            s_entries[i] = Entry{};
        }
    }
    if (s_longPressEntry != nullptr && s_longPressEntry->obj == obj) {
        s_longPressEntry = nullptr;
    }
    if (s_touchEntry != nullptr && s_touchEntry->obj == obj) {
        s_touchEntry = nullptr;
        s_touchLive = false;
    }
    if (s_pressedObj == obj) {
        s_pressedObj = nullptr;
    }
}

void UiGesture::pushSample(int32_t timeMs, int32_t x)
{
    s_sampleTime[s_sampleHead] = timeMs;
    s_sampleX[s_sampleHead] = x;
    s_sampleHead = static_cast<uint8_t>((s_sampleHead + 1) % kMaxSamples);
    if (s_sampleCount < kMaxSamples) {
        s_sampleCount++;
    }
}

int32_t UiGesture::velocityDuPerSec()
{
    if (s_sampleCount < 2) {
        return 0;
    }

    const int32_t now = static_cast<int32_t>(lv_tick_get());
    const int32_t window = ui::threshold(tok::Threshold::GestureCommitVelocityWindowMs);
    const uint8_t newest = static_cast<uint8_t>((s_sampleHead + kMaxSamples - 1) % kMaxSamples);
    if (now - s_sampleTime[newest] > window) {
        return 0; /* 松手前手指已经停住 */
    }

    uint8_t oldest = newest;
    for (uint8_t i = 1; i < s_sampleCount; ++i) {
        const uint8_t idx = static_cast<uint8_t>((newest + kMaxSamples - i) % kMaxSamples);
        if (now - s_sampleTime[idx] > window) {
            break;
        }
        oldest = idx;
    }

    const int32_t dt = s_sampleTime[newest] - s_sampleTime[oldest];
    if (dt <= 0) {
        return 0;
    }
    const int32_t velocityPx = (s_sampleX[newest] - s_sampleX[oldest]) * 1000 / dt;
    return velocityPx * 1000 / UiBoard::duX1000();
}
