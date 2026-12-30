#pragma once

#include <cstddef>
#include <cstdint>

#include "lvgl.h"
#include "ui_tokens_gen.h"

/*
 * 覆盖层：页面唯一的 Toast / StatusBanner / Sheet 入口（S2 §7）。
 *
 * Toast 与 StatusBanner 一律推挤内容区，绝不覆盖；Sheet 是唯一的模态覆盖层。
 * 页面不得自建任何弹窗、遮罩或提示容器（lint L13 / L14）。
 */
enum class UiToastType : uint8_t {
    Success,
    Info,
    Warn,
    Error,
};

enum class UiBannerType : uint8_t {
    Error,    /* 优先级高 */
    Pending,  /* 优先级低 */
};

using UiActionCb = void (*)(void *user);

/* Sheet 配置：框架负责高度、遮罩、动画与手势，页面只提供内容构建 */
struct UiSheetConfig {
    const char *title = nullptr;
    const char *info = nullptr;   /* 标题行右侧的胶囊 / 计数文案，可空；没有关闭按钮 */
    bool infoPill = false;        /* 右侧信息按状态胶囊渲染（S5 §5.2），与页面胶囊同色 */
    tok::Color infoPillBg = tok::Color::PillOnline;
    tok::Color infoPillText = tok::Color::StateTextOnline;
    tok::Color infoPillDot = tok::Color::StateOnline;
    int32_t contentHeightDu = 0;  /* 内容区高度（du），Sheet 总高按公式夹在 [200du, 0.6 屏高] */
    void (*buildContent)(lv_obj_t *parent, void *user) = nullptr;
    void *user = nullptr;
    const char *primaryLabel = nullptr;
    const char *secondaryLabel = nullptr;
    int32_t secondaryWidthDu = 0;   /* > 0 时次按钮定宽，主按钮吃掉剩余宽度（S5 §5.2 的 105du「取消任务」） */
    bool primaryEnabled = true;
    bool secondaryEnabled = true;  /* 不可用时置灰且不响应点击 */
    UiActionCb onPrimary = nullptr;
    UiActionCb onSecondary = nullptr;
    void *actionUser = nullptr;
    bool dismissible = true;      /* 待授权 Sheet：点遮罩与下拉收起都封死 */
};

class UiOverlay {
public:
    static void init();
    static void destroy();

    /* StatusBanner：常驻，直到 clearBanner；error 优先于 pending，低优先级请求会被忽略 */
    static void banner(UiBannerType type, const char *text, const char *actionLabel = nullptr,
                       UiActionCb onAction = nullptr, void *user = nullptr);
    static void clearBanner();
    static bool bannerVisible();

    /* Toast：同时最多 1 条，同类型同文案只刷新时长 */
    static void toast(UiToastType type, const char *text);

    /* Sheet：同时最多 1 个，打开期间禁用切页手势；关闭只有下拉收起与点遮罩两条路。
       若在「上一个 Sheet 正在收起」时调用，本次请求会排队，收起完成后自动打开
       （此时字符串会被拷贝，回调返回后调用方的栈缓冲失效也不影响）。
       若已有 Sheet 处于打开（非收起）状态，本次请求被忽略。 */
    static void sheet(const UiSheetConfig &cfg);
    static void closeSheet();
    static bool sheetOpen();
    static bool sheetPending();
    /* Sheet 内容变化后重绘磨砂（模糊是快照出来的，不会自己跟着变） */
    static void refreshSheetMaterial();

    /* 主题模式变更后重刷覆盖层（由 UiFramework 的模式广播调用） */
    static void reapplyTheme();

private:
    /* StatusBanner */
    static void buildBanner();
    static void applyBannerLook();
    static void onBannerAction(lv_event_t *e);
    static void bannerOpaStep(void *var, int32_t value);
    static void onBannerHideTimer(lv_timer_t *timer);

    /* Toast */
    static void buildToast();
    static void applyToastLook();
    static void showToast(UiToastType type, const char *text);
    static void hideToast();
    static void restartToastTimer();
    static void onToastTimer(lv_timer_t *timer);
    static void onToastAction(lv_event_t *e);
    static void toastOpaStep(void *var, int32_t value);
    static void toastYStep(void *var, int32_t value);
    static void toastHideReady(lv_anim_t *anim);
    static uint8_t measureToastLines(const char *text, int32_t maxTextWidthPx, int32_t *textWidthPx);

    static lv_obj_t *s_bannerCapsule;
    static lv_obj_t *s_bannerRow;
    static lv_obj_t *s_bannerIcon;
    static lv_obj_t *s_bannerText;
    static lv_obj_t *s_bannerAction;
    static lv_obj_t *s_bannerActionLabel;
    static lv_timer_t *s_bannerHideTimer;
    static bool s_bannerShown;
    static UiBannerType s_bannerType;
    static UiActionCb s_bannerCb;
    static void *s_bannerUser;
    static int32_t s_bannerOpa;

    static lv_obj_t *s_toastCapsule;
    static lv_obj_t *s_toastRow;
    static lv_obj_t *s_toastIcon;
    static lv_obj_t *s_toastText;
    static lv_obj_t *s_toastAction;
    static lv_obj_t *s_toastActionLabel;
    static lv_timer_t *s_toastTimer;
    static bool s_toastShown;
    static bool s_toastPending;
    static UiToastType s_toastType;
    static UiToastType s_pendingToastType;
    static char s_toastTextBuf[96];
    static char s_pendingToastText[96];
    static int32_t s_toastOpa;
    static int32_t s_toastY;

    /* Sheet */
    static void buildSheet(const UiSheetConfig &cfg);
    static void openSheetNow(const UiSheetConfig &cfg);
    static void destroySheet();
    static void layoutSheetGeometry(const UiSheetConfig &cfg);
    static void copyUtf8(char *dst, std::size_t dstSize, const char *src);
    static void onScrimClicked(lv_event_t *e);
    static void onSheetPrimary(lv_event_t *e);
    static void onSheetSecondary(lv_event_t *e);
    static void sheetYStep(void *var, int32_t value);
    static void scrimOpaStep(void *var, int32_t value);
    static void sheetExpandReady(lv_anim_t *anim);
    static void sheetCollapseReady(lv_anim_t *anim);
    static void sheetPoll(lv_timer_t *timer);
    static void setHandleActive(bool active);
    static void handleWStep(void *var, int32_t value);
    static void pushSheetSample(int32_t timeMs, int32_t y);
    static int32_t sheetVelocityDuPerSec();

    static lv_obj_t *s_sheetLayer;
    static lv_obj_t *s_sheetScrim;
    static lv_obj_t *s_sheetPanel;
    static lv_obj_t *s_sheetHandle;
    static lv_obj_t *s_sheetHeader;
    static lv_obj_t *s_sheetTitle;
    static lv_obj_t *s_sheetInfo;
    static lv_obj_t *s_sheetHairline;
    static lv_obj_t *s_sheetContent;
    static lv_obj_t *s_sheetButtons;
    static lv_timer_t *s_sheetTimer;
    static bool s_sheetOpen;
    static bool s_sheetClosing;
    static bool s_sheetAnimating;
    static bool s_sheetDismissible;
    static UiActionCb s_sheetOnPrimary;
    static UiActionCb s_sheetOnSecondary;
    static void *s_sheetActionUser;
    static void (*s_sheetBuildContent)(lv_obj_t *parent, void *user);
    static void *s_sheetBuildUser;
    static int32_t s_sheetY;
    static int32_t s_sheetRestY;
    static int32_t s_sheetLayerH;
    static int32_t s_scrimOpa;
    static int32_t s_handleW;

    /* 下拉收起：自己轮询输入设备，起点落在内容区子控件上也能拖 */
    static bool s_dragActive;
    static bool s_pressInside;
    static bool s_pressInContent;
    static int32_t s_pressY;
    static int32_t s_dragOriginY;
    static int32_t s_dragDy;

    static constexpr uint8_t kSheetSampleCount = 8;
    static int32_t s_sheetSampleTime[kSheetSampleCount];
    static int32_t s_sheetSampleY[kSheetSampleCount];
    static uint8_t s_sheetSampleHead;
    static uint8_t s_sheetSampleUsed;

    /* 排队中的 Sheet：收起完成后自动打开。字符串必须自带拷贝——
       调用方常传栈上缓冲（如「共 N 条」），回调返回后就失效了。 */
    static bool s_hasPendingSheet;
    static UiSheetConfig s_pendingCfg;
    static char s_pendingTitle[64];
    static char s_pendingInfo[32];
    static char s_pendingPrimary[24];
    static char s_pendingSecondary[24];
};
