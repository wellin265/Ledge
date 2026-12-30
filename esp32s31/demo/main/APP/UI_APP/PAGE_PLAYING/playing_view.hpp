#pragma once

#include <cstdint>

#include "lvgl.h"
#include "playing_input.hpp"
#include "ui_frame.hpp"

/*
 * 正在播放视图。
 * S6 · 布局：每个元素放在哪、多大，几何全部取令牌，弹性按 S6 §4.1 的公式算出来。
 * S7 · 状态：同一套几何在每种状态下长什么样、怎么变（播放四态 / 视图两态 / 歌词四态 /
 *            队列三态 / 音量两态 / 页面四态 / 断网 / 深色）。
 * 视图不持有业务状态：全部从 playing_vm 读，写回由 page_playing 控制器负责。
 * 手势声明与事件回调归 playing_input（S8），本文件只提供对象句柄与反馈动效。
 */
namespace playing {
void build(lv_obj_t *root);
void refresh();
void layout(const UiPageFrame &frame);

/* TransportBar 三个键：缩放只有视图这一个写入点，UiPress 无法与脉冲 / 回弹共存 */
enum class PlayingKey : uint8_t { Play, Prev, Next };

/* 几何依赖的状态变了（切条 / 切视图 / 换状态 / 断网 / 句数变化），需要控制器补调一次 layout() */
bool layoutDirty();

/* 请求把当前句滚回歌词区垂直中心（点歌词行 / seek / 切回本页），300ms standard */
void requestCenter();

/* 把视图对象交给 S8 接管手势 */
void input(PlayingInput &out);

/* 用户开始纵向滚动歌词 / 队列时调用，打断正在跑的回归动画（S8 §6） */
void stopScrollAnim();

/* 视图自己发起的滚动（回归当前句 / 进入队列）期间为 true，S8 用它区分用户滚动 */
bool programmaticScroll();

/* 用户手指正按着歌词 / 队列区拖动。期间 layout() 不得把容器往当前句中心拉，
   否则会跟手指抢位置，并砍掉 LVGL 自己的滚动 / 回弹动画 */
void setUserScrolling(bool on);
bool userScrolling();

/* 进度条拖拽预览：跟手期间填充 / 时间行 / 当前句都跟手指位置走，音频不暂停（S8 §5.1） */
void setProgressPreview(bool active, int32_t permille);

/* 边界被拒：侧键 300ms spring 回弹（S8 §4.2 / §4.3） */
void bounceSideKey(bool next);

/* 按压缩放 0.96 ↔ 1.0，100ms linear（S8 §13） */
void pressKey(PlayingKey key, bool down);

/* 音量 Sheet：S7 §6.1 的几何与两态表现都在这里，打开入口归 S8 */
void openVolumeSheet();
bool volumeSheetOpen();

/* 行级按压期间告诉视图「这一行正在被按压」：
   视图每 50ms 会重画队列行底色，不打招呼就会把按压动画（100ms）盖掉 */
void setPressedRow(lv_obj_t *row);
}  // namespace playing
