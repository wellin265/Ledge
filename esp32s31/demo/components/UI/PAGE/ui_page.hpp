#pragma once

#include <cstdint>

#include "lvgl.h"
#include "ui_frame.hpp"

/*
 * 页面契约：框架只认这组字段，页面内部排版自便。
 * 页序由 navOrder 决定（v1：0 = workbench，1 = playing）。
 */
struct UiPageContract {
    const char *id = nullptr;
    const char *title = nullptr;
    uint8_t navOrder = 0;
    /* 操作区高度（du）：随指令数等运行时变化，框架据此算信息区高度与填充档位 */
    int32_t (*opHeightDu)(void *user) = nullptr;
    void (*build)(lv_obj_t *root, void *user) = nullptr;           /* 创建页面内容 */
    void (*onFrame)(const UiPageFrame &frame, void *user) = nullptr; /* 骨架变化时重排，只动几何 */
    /* 主题模式变更后重刷取色。几何与取色分开：骨架变化可能每帧都发生（Toast 推挤、Sheet 开合），
       页面不能在 onFrame 里顺带做一次全量 refresh() */
    void (*onThemeChanged)(void *user) = nullptr;
    void (*onEnter)(void *user) = nullptr;
    void (*onExit)(void *user) = nullptr;
    void *user = nullptr;

    /* 资源预算（docs/09 §3 L20 / §5.1）。页面必须**显式**赋值，字段缺省才算未声明。
       heapBytes  ：本页允许占用的堆字节数（产品页合计 ≤ 160 KB，lint 校验）
       imageMaxPx ：本页允许解码的最大图片边长；写 0 表示「本页不解码任何位图」
                    （封面已改程序化生成，但保留 210 作为将来改回位图时的上限） */
    uint32_t heapBytes = 0;
    uint32_t imageMaxPx = 0;
};

class UiPageRegistry {
public:
    static constexpr uint8_t kMaxPages = 4;  /* layout.navMaxPages */

    static bool add(const UiPageContract &page);
    static uint8_t count();
    static const UiPageContract *at(uint8_t index);  /* 按 navOrder 升序 */
    static const UiPageContract *find(const char *id);
    /* id -> 注册表下标（即页序）；未注册返回 -1。跳转一律走这里，不要拿 navOrder 当下标用 */
    static int32_t indexOf(const char *id);
    static void clear();

private:
    static UiPageContract s_pages[kMaxPages];
    static uint8_t s_count;
};
