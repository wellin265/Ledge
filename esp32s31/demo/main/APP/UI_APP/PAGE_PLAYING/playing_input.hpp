#pragma once

#include <cstddef>
#include <cstdint>

#include "lvgl.h"
#include "playing_vm.hpp"
#include "ui_tokens_gen.h"

/*
 * 正在播放 · 交互（S8）。
 * 手势声明、命中测试与事件回调都在这里；动作语义归 playing_ctl。
 * 视图对象归 playing_view，由它填好这份句柄表后交给本文件接管。
 */
struct PlayingInput {
    static constexpr std::size_t kLyricLines = PlayingVm::kMaxLyricLines;
    static constexpr std::size_t kQueueRows =
        static_cast<std::size_t>(tok::kPlaying[static_cast<std::size_t>(tok::Playing::QueueMaxRows)]);

    /* 槽位：整块声明 CONSUME_VERTICAL，行级点击靠命中测试分辨 */
    lv_obj_t *lyricView = nullptr;
    lv_obj_t *lyricLine[kLyricLines] = {};
    lv_obj_t *queueView = nullptr;
    lv_obj_t *queueRow[kQueueRows] = {};

    /* 进度条：CONSUME_ALL，横向拖拽永远不切页（S8 §5.4） */
    lv_obj_t *progressHit = nullptr;
    lv_obj_t *progressTrack = nullptr;

    /* 提示条：可选加速入口，命中区 24du（S8 §6.4） */
    lv_obj_t *lyricHint = nullptr;

    /* TransportBar 与辅助行 */
    lv_obj_t *playButton = nullptr;
    lv_obj_t *prevButton = nullptr;
    lv_obj_t *nextButton = nullptr;
    lv_obj_t *speakerButton = nullptr;
    lv_obj_t *lyricButton = nullptr;

    /* 空态「去工作台」/ 错误态「重试」 */
    lv_obj_t *stateButton[2] = {};
};

namespace playing_input {

/* 声明手势、挂事件回调；视图 build() 之后调用一次 */
void attach(const PlayingInput &in);

/* 页面重建前撤销全部声明 */
void detach();

/* 四态下的可点性：置灰的控件同时撤销手势声明（S8 §4.5） */
void sync(const PlayingVm &vm);

}  // namespace playing_input
