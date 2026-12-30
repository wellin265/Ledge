#pragma once

#include <cstdint>

#include "esp_err.h"
#include "lvgl.h"

/*
 * 竖屏骨架：状态栏 / PageIndicator 带 / StatusBanner / Toast 带 / 内容区 / 底部安全边距。
 * 自上而下依次排列，条件出现的区**推挤**下方内容，不覆盖（S2 §2.2）。
 * 所有几何以 du 表达，由 BOARD 层换算成物理像素。
 */
struct UiPageFrame {
    int16_t x = 0;          /* 内容区左上角（物理像素，相对视口） */
    int16_t y = 0;
    int16_t w = 0;          /* 内容区尺寸（物理像素） */
    int16_t h = 0;
    int16_t insetLeft = 0;  /* 内容区内边距（物理像素），页面据此排版 */
    int16_t insetRight = 0;
    int16_t opHeightDu = 0;   /* 操作区高度（du），由页面契约提供 */
    int16_t infoHeightDu = 0; /* 信息区高度（du）= 内容区高 − 操作区高 − 区间距 */
    int16_t radiusDu = 0;     /* 屏幕圆角（du），0 = 直角面板并关闭避让 */
    int32_t duX100 = 100;     /* 当前缩放系数 ×100 */
    uint8_t orientation = 0;
    uint8_t fillLevel = 1;    /* 信息区高度对应的填充档位 L1..L5 */
};

using UiFrameChangedCb = void (*)(const UiPageFrame &frame, void *user);
using UiOpHeightFn = int32_t (*)(void *user);

/* 屏幕分区，手势仲裁按起点所在分区决定是否放行导航（S2 §5.1 / S5 §2.2） */
enum class UiZone : uint8_t {
    Statusbar,   /* 吞掉所有手势 */
    Indicator,   /* 吞掉所有手势 */
    Banner,      /* 吞掉所有手势 */
    Toast,       /* 不消费手势，横向滑动照常切页 */
    Content,     /* 按控件声明仲裁 */
    SafeBottom,  /* 空白，横向滑动切页 */
};

class UiFrame {
public:
    static esp_err_t init(lv_obj_t *parent);

    static void setPageCount(uint8_t count);
    static void setBannerVisible(bool visible);
    static void setToastLines(uint8_t lines);   /* 0 / 1 / 2 */

    /* 操作区高度由页面契约提供：页面内容变化（指令数等）时调 requestLayout() */
    static void setOpHeightProvider(UiOpHeightFn fn, void *user);
    static void requestLayout();

    static void pageFrame(UiPageFrame *out);
    static void onFrameChanged(UiFrameChangedCb cb, void *user);
    static UiZone zoneAt(int32_t x, int32_t y);

    static lv_obj_t *chromeRoot();
    static lv_obj_t *statusbarRoot();
    static lv_obj_t *indicatorRoot();
    static lv_obj_t *bannerRoot();
    static lv_obj_t *toastRoot();
    static lv_obj_t *contentRoot();
    static lv_obj_t *root();

    /* 销毁骨架（视口模拟切换板型时重建用） */
    static void destroy();

    /* 重新计算骨架并通知页面；条件区变化时由框架内部调用 */
    static void layout();

    /* 主题模式变更后重刷骨架底色（由 UiFramework 的模式广播调用） */
    static void reapplyTheme();

private:
    static void applyLayout(bool forceNotify);
    static void animateBands(int32_t bannerTarget, int32_t toastTarget);
    static void bannerStep(void *var, int32_t value);
    static void toastStep(void *var, int32_t value);
    static void checkCornerSafety();

    static lv_obj_t *s_root;
    static lv_obj_t *s_chrome;
    static lv_obj_t *s_statusbar;
    static lv_obj_t *s_indicator;
    static lv_obj_t *s_banner;
    static lv_obj_t *s_toast;
    static lv_obj_t *s_content;

    static uint8_t s_pageCount;
    static bool s_bannerVisible;
    static uint8_t s_toastLines;

    /* 条件区当前高度（物理像素），出现 / 消失时按 300ms standard 动画过渡 */
    static int32_t s_bannerH;
    static int32_t s_toastH;

    static UiOpHeightFn s_opHeightFn;
    static void *s_opHeightUser;

    static UiFrameChangedCb s_cb;
    static void *s_cbUser;
    static UiPageFrame s_frame;
};
