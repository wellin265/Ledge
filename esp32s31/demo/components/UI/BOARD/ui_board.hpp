#pragma once

#include <cstdint>

/*
 * 板型描述：框架唯一认知的硬件差异。
 * 换屏只需要换 profile（分辨率 + 圆角 + 方向），框架内部不出现任何板级常量。
 */
struct UiBoardProfile {
    const char *name = "unknown";
    uint16_t hres = 0;        /* 物理分辨率（像素） */
    uint16_t vres = 0;
    uint16_t radiusDu = 0;    /* 屏幕圆角（du），0 = 直角面板并关闭圆角避让 */
    uint8_t orientation = 0;  /* 0 = 竖屏，1 = 横屏（v1.1） */
};

/*
 * 显示适配层：du 推导、du -> 像素换算、逻辑画布、视口模拟。
 * 几何一律以 du 表达，渲染时统一换算成物理像素，不做整体缩放变换
 * （整体缩放会把位图字体放大糊掉，违反「渲染像素 = round(du × 字号)」）。
 */
class UiBoard {
public:
    /* 传入真实屏 profile；分辨率非法时返回 false */
    static bool init(const UiBoardProfile &profile);

    /* 视口模拟：以另一块屏的 profile 渲染，用于在现有屏上验证换屏适配；传 nullptr 关闭 */
    static bool setSimulated(const UiBoardProfile *profile);
    static bool isSimulated();

    static const UiBoardProfile &profile();     /* 当前生效的（含模拟） */
    static const UiBoardProfile &realProfile(); /* 真实屏 */

    static int32_t duX100();   /* 缩放系数 ×100，取整到 0.01，用于上报与日志 */
    static int32_t duX1000();  /* 精确缩放系数 ×1000，用于像素换算，避免累计误差 */
    static int32_t px(int32_t du);  /* round(du × du) */
    static int32_t du(int32_t px);  /* 物理像素反算回 du，四舍五入 */
    /* 1du 对应的物理像素：给「以 du 表达、但要乘像素系数」的调用点用（如阴影偏移），避免写 px(1) 字面量 */
    static int32_t pxPerDu();
    static int32_t logicalW();      /* 逻辑画布宽（du） */
    static int32_t logicalH();      /* 逻辑画布高（du） */
    static bool isPortrait();

    /* 当前视口在真实屏上的矩形（物理像素）；模拟时为模拟板型的物理尺寸 */
    static void viewport(int32_t *x, int32_t *y, int32_t *w, int32_t *h);

private:
    static void derive(const UiBoardProfile &p);

    static UiBoardProfile s_real;
    static UiBoardProfile s_active;
    static bool s_simulated;
    static int32_t s_duX1000;
    static int32_t s_duX100;
    static int32_t s_logicalW;
    static int32_t s_logicalH;
};
