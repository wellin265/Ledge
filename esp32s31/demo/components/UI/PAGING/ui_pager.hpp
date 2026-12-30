#pragma once

#include <cstdint>

#include "lvgl.h"
#include "ui_frame.hpp"

/*
 * 页面容器 + PageIndicator。
 *
 * 切页手势由 UiGesture 仲裁后回调进来（S2 §5.1 / §5.2）：
 *   - 位移 >= gesture.swipe 才进入判定，<= 30° 判横向，>= 60° 判纵向，30°~60° 死区不判定
 *   - 起点落在 consume: all 的控件上、或落在状态栏 / 指示器 / Banner 上时不切页
 *   - 提交条件：位移 >= 屏宽 × commitPermille，或速度 >= commitVelocity（松手前 80ms 平均）
 *   - 首尾页越界时位移按 edgeDamping 衰减，松手必定回弹
 *   - 切页过程中不响应新的切页手势；生命周期在动画完成后触发
 */
class UiPager {
public:
    static void init(lv_obj_t *indicatorBand, lv_obj_t *contentRoot);
    static void destroy();

    static void buildPages();                        /* 依据 UiPageRegistry 创建页面对象 */
    static void setActive(uint8_t index, bool animate);
    static uint8_t active();
    static uint8_t count();

    /* 跟手与动画期间连续插值：宽度与颜色各一条进度 */
    static void updateIndicator(float widthProgress, float colorProgress);

    /* 页面级拦截：返回 false 时本次切页手势作废（待授权时升级为 Sheet，S5 §9.3） */
    static void setNavVeto(bool (*veto)(void *user), void *user);

    /* 主题模式变更后重刷指示器（由 UiFramework 的模式广播调用） */
    static void reapplyTheme();

    /* 主题模式变更后广播给所有页面：页面自己重刷取色（契约的 onThemeChanged） */
    static void notifyThemeChanged();

private:
    static bool navCanBegin(void *user);
    static void navBegin(void *user);
    static void navMove(int32_t dx, void *user);
    static void navEnd(int32_t dx, int32_t velocityDuPerSec, void *user);

    static void onFrameChanged(const UiPageFrame &frame, void *user);
    static void applyOffset();
    static void animateTo(int32_t targetOffset, uint8_t targetIndex);
    static void animExec(void *var, int32_t value);
    static void animReady(lv_anim_t *anim);
    static void indicatorWidthStep(void *var, int32_t value);
    static void indicatorColorStep(void *var, int32_t value);
    static void animateIndicator(float from, float to);
    static void applyName(float progress);
    static void fireLifecycle(uint8_t from, uint8_t to);
    static void buildIndicator();

    static constexpr uint8_t kMaxPages = 4;

    static lv_obj_t *s_indicatorBand;
    static lv_obj_t *s_contentRoot;
    static lv_obj_t *s_pages[kMaxPages];
    static lv_obj_t *s_dots[kMaxPages];
    static lv_obj_t *s_name;   /* 分段形态（4 页）上行的当前页名 */
    static uint8_t s_count;
    static uint8_t s_active;
    static uint8_t s_lastNameIndex;

    static int32_t s_width;
    static int32_t s_height;
    static int32_t s_offset;
    static bool s_dragging;
    static bool s_animating;

    static float s_animFrom;
    static float s_animTo;
    static int32_t s_animFromOffset;
    static int32_t s_animToOffset;

    /* 指示器两条进度（千分比），切页提交后各自按 standard / fade 走完 */
    static int32_t s_indWidthPermille;
    static int32_t s_indColorPermille;

    static uint8_t s_pendingFrom;
    static uint8_t s_pendingTo;

    static bool (*s_veto)(void *user);
    static void *s_vetoUser;
};
