#pragma once

#include <cstdint>

/*
 * 正在播放控制器动作（S7 §11 状态迁移表）。
 * 动作只改 playing_vm，视图在下一帧 refresh() 时读走；手势与点击链路归 S8。
 */
namespace playing_ctl {

/* player.toggle：Playing ↔ Paused；Ended → Playing（从头） */
void toggle();

/* player.prev：positionMs > prevRestartMs → seek 0；否则切到上一条。返回 false = 被边界拒绝 */
bool prev();

/* player.next：切到下一条。返回 false = 被边界拒绝 */
bool next();

/* player.seek(ms)：定位并把歌词拉回同步态 */
void seek(int32_t ms);

/* lyric.seek(index)：跳到第 index 句的起点 */
void lyricSeek(uint8_t index);

/* view.toggle：转写文本 ↔ 接下来播放 */
void viewToggle();

/* queue.play(index)：切条、从头播放、强制回歌词态（不变量 2） */
void queuePlay(uint8_t index);

/* 队列条目点击（S8 §7.1）：后续条目切条；当前条目回到开头；云端条目只出 Toast */
void queueTap(uint8_t index);

/* 点击歌词提示条：立即回归当前句，不等倒计时（S8 §6.4） */
void lyricReturnNow();

/* player.retry：错误态重新加载 */
void retry();

/* 空态动作：回工作台 */
void gotoWorkbench();

/* volume：静音切换与音量 Sheet */
void toggleMute();
void openVolume();

/* 纵向滚动歌词松手：进手动滚动态并起 5000ms 倒计时（S7 §4.2） */
void onLyricManualScroll();

/* 纵向滚动队列松手：队列没有自动回归，只打断正在跑的回归动画（S7 §5.4） */
void onQueueManualScroll();

}  // namespace playing_ctl
