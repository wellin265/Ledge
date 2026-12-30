#pragma once

#include <cstdint>

#include "lvgl.h"
#include "ui_tokens_gen.h"

/*
 * 磨砂材质（S1 §6 / S2 §7.2、§7.4）。
 *
 * LVGL 9.4 没有 backdrop blur，这里用「暂时隐藏自身 -> 快照背后画面 -> 盒式模糊
 * -> 叠底色」实现：模糊结果直接作为覆盖层最底层的图片，模糊半径取 kFrostedBlur，
 * 底色不透明度夹在 kFrostedOpacityMinPermille ~ MaxPermille 之间。
 *
 * 快照与模糊都在 LVGL 线程同步执行，只在 Toast 出现、Sheet 打开、内容变化时调用，
 * 不做每帧重绘。快照不可用时 init() 返回 false，调用方必须报错，不允许静默降级。
 */
class UiMaterial {
public:
    static bool init();
    static void deinit();

    /* 给 obj 生成（或刷新）磨砂背景；backdrop 是包含 obj 的区域对象 */
    static bool frost(lv_obj_t *obj, lv_obj_t *backdrop, tok::Color tint);

    /* 撤掉 obj 的磨砂层。前提是 obj 还活着：图片是它的子对象，会被一并删掉。
       对象正在被删除时走 LV_EVENT_DELETE -> onObjDeleted，那条路只收缓冲。 */
    static void release(lv_obj_t *obj);

private:
    struct Entry {
        lv_obj_t *obj = nullptr;
        lv_obj_t *image = nullptr;
        lv_draw_buf_t *buf = nullptr;
        uint8_t *data = nullptr;
        uint32_t dataSize = 0;
        int32_t w = 0;
        int32_t h = 0;
    };

    static Entry *entryFor(lv_obj_t *obj);
    static bool ensureBuffer(Entry *entry, int32_t w, int32_t h);
    static void dropImage(Entry *entry);
    static void freeEntry(Entry *entry);
    static void onObjDeleted(lv_event_t *e);

    static constexpr uint8_t kMaxEntries = 4;

    static Entry s_entries[kMaxEntries];
    static lv_draw_buf_t *s_work;
    static uint8_t *s_workData;
    static uint32_t s_workSize;
    static uint8_t *s_tmp;
    static uint32_t s_tmpSize;
};
