#pragma once

#include <cstdint>

#include "lvgl.h"

/*
 * 按压反馈（S5 §4）：手指落下的同一帧启动，抬起、丢失按压或手势被滑动接管时复原。
 * 缩放走 transform（圆心不动），行类只换底色，文字按钮只降透明度；全部 100ms linear。
 */
enum class UiPressStyle : uint8_t {
    Scale,      /* 控件：scale 0.96 */
    ScaleCard,  /* 大卡片：scale 0.98 */
    SoftBg,     /* 日志行 / 状态句 / 日志卡标题：底色 accent.soft */
    TextDim,    /* Banner / Toast 文字动作：文字透明度 0.5 */
};

class UiPress {
public:
    static void attach(lv_obj_t *obj, UiPressStyle style);
    static void detach(lv_obj_t *obj);
    /* 外部强制复原（控件失焦、页面重建前） */
    static void release(lv_obj_t *obj);

    /* 当前已挂载的按压反馈数量 / 上限：供 dump 与验收测试页核对容量 */
    static uint8_t attachedCount();
    static uint8_t capacity();
};
