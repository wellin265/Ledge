#pragma once

#include "lvgl.h"
#include "ui_frame.hpp"
#include "ui_overlay.hpp"

/*
 * 工作台视图（S3 几何 + S4 状态表现 + S5 交互反馈）。
 * 只负责「长什么样、怎么变」：几何取令牌，状态取 workbench_vm，动作一律回调给 page_workbench。
 */
namespace workbench {

/* 点击目标（S5 §5.1）；index 对日志行 / 指令 tile 有意义 */
enum class Target : uint8_t {
    Pill,
    StatusLine,
    QuotaCard,
    LogHeader,
    LogRow,
    Tile,
    TileLongPress,
    VoiceTap,
    VoiceCancel,
};

using ActionCb = void (*)(Target target, uint8_t index, void *user);

void build(lv_obj_t *root);

/* 主题与视图模型变化后重刷文本、颜色与动画 */
void refresh();

/* 按框架给的内容区几何重排（S3 §3–§5 + S4 §5 骨架 / 空态 / 错误态） */
void layout(const UiPageFrame &frame);

/* 错误态「重试」按钮 */
void setRetryHandler(UiActionCb cb, void *user);

/* 全部点击 / 长按 / 语音键手势 */
void setActionHandler(ActionCb cb, void *user);

}  // namespace workbench
