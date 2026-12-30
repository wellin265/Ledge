#pragma once

#include <cstdint>

#include "lvgl.h"

/*
 * 手势仲裁（S2 §5.1 / §5.2，S5 §2.1–§2.3）。
 *
 * 触摸起点先按屏幕分区判定（状态栏 / 指示器 / Banner 吞掉，Toast 与安全区放行），
 * 内容区再按控件声明判定：consume: all 的控件独占本次触摸，consume: tap / vertical
 * 的控件只吃掉自己声明的类型，横向滑动继续交给导航器（「tap 归控件，swipe 归导航」）。
 *
 * 事件来源是 LVGL 输入设备的轮询（lv_indev_get_state / lv_indev_get_point），
 * 而不是对象事件：LVGL 只把 PRESSING 发给被按下的对象，起点落在控件上的滑动
 * 永远到不了容器，仲裁无从谈起。
 */
enum class UiGestureConsume : uint8_t {
    None,      /* 不声明：点击与滑动都不归控件 */
    Tap,       /* 只消费点击，横向滑动照常切页 */
    Vertical,  /* 只消费纵向滑动，横向滑动照常切页 */
    All,       /* 点击与滑动全部归控件 */
};

using UiLongPressCb = void (*)(lv_obj_t *obj, void *user);

/* 跟手回调：语音键上滑取消这类需要实时位移的控件用（S5 §3.3） */
enum class UiTouchPhase : uint8_t {
    Down,
    Move,
    Up,
    Cancel, /* 手势被滑动接管，按压不再属于该控件 */
};

using UiTouchCb = void (*)(lv_obj_t *obj, UiTouchPhase phase, int32_t dx, int32_t dy, void *user);

/* 导航器（页面容器）接入点：方向锁定为横向后开始跟手 */
struct UiNavCallbacks {
    bool (*canBegin)(void *user) = nullptr;                             /* 动画中 / 页数不足时返回 false */
    void (*begin)(void *user) = nullptr;
    void (*move)(int32_t dx, void *user) = nullptr;                     /* dx：相对起点的横向位移（px） */
    void (*end)(int32_t dx, int32_t velocityDuPerSec, void *user) = nullptr;
    void *user = nullptr;
};

class UiGesture {
public:
    static void init();
    static void destroy();

    /* 控件声明；longPressMs > 0 时由框架在「位移 < longPressSlop 且持续 longPressMs」后回调，
     * 触发后本次触摸不再产生点击（长按与 tap 互斥） */
    static bool declare(lv_obj_t *obj, UiGestureConsume consume, int32_t longPressMs = 0,
                        UiLongPressCb onLongPress = nullptr, void *user = nullptr);
    static void revoke(lv_obj_t *obj);

    /* 跟手回调：只在已声明的控件上生效，位移相对触摸起点（px） */
    static void setTouchHandler(lv_obj_t *obj, UiTouchCb cb, void *user);

    /* 本次触摸是否已被判为滑动；点击回调据此丢弃「滑动末尾误触的点击」。
       锁存到下一次按下才清：点击由 LVGL 在松手那一拍发出，晚于框架的松手判定，
       按实时状态或按「已松手」判断都会漏掉滑动末尾的误触 */
    static bool isSwiping();

    static void setNavCallbacks(const UiNavCallbacks &cb);

    /* Sheet 打开期间吞掉所有导航手势 */
    static void setModal(bool modal);
    static bool isModal();

    /* 覆盖层复用同一个指针设备做下拉判定，避免重复找设备 */
    static lv_indev_t *pointer();

    /* 当前声明数 / 上限：供 dump 与验收测试页核对容量 */
    static uint8_t declaredCount();
    static uint8_t capacity();

private:
    enum class Dir : uint8_t { Undecided, Horizontal, Vertical };

    struct Entry {
        lv_obj_t *obj = nullptr;
        UiGestureConsume consume = UiGestureConsume::None;
        int32_t longPressMs = 0;
        UiLongPressCb onLongPress = nullptr;
        void *user = nullptr;
        UiTouchCb onTouch = nullptr;
        void *touchUser = nullptr;
    };

    static void poll(lv_timer_t *timer);
    static void beginTouch(const lv_point_t &point);
    static void moveTouch(const lv_point_t &point);
    static void endTouch();
    static void resetTouch();
    static void cancelTouch();
    static const Entry *entryAt(const lv_point_t &point, lv_obj_t **hitOut);
    static const Entry *findEntry(lv_obj_t *obj);
    static void onObjDeleted(lv_event_t *e);
    static int32_t velocityDuPerSec();
    static void pushSample(int32_t timeMs, int32_t x);

    static constexpr uint8_t kMaxEntries = 48;
    static constexpr uint8_t kMaxSamples = 16;

    static lv_timer_t *s_timer;
    static lv_indev_t *s_indev;
    static Entry s_entries[kMaxEntries];
    static UiNavCallbacks s_nav;
    static bool s_modal;

    static bool s_pressed;
    static bool s_suppressUntilRelease;
    static bool s_swipeLatched;
    static bool s_navAllowed;
    static bool s_navActive;
    static Dir s_dir;
    static int32_t s_startX;
    static int32_t s_startY;
    static int32_t s_dx;
    static int32_t s_dy;
    static const Entry *s_longPressEntry;
    static const Entry *s_touchEntry;
    static lv_obj_t *s_pressedObj;
    static bool s_touchLive;
    static bool s_longPressFired;
    static int32_t s_pressStartMs;

    static int32_t s_sampleTime[kMaxSamples];
    static int32_t s_sampleX[kMaxSamples];
    static uint8_t s_sampleCount;
    static uint8_t s_sampleHead;
};
