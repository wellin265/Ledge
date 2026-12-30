#pragma once

#include <cstdint>

#include "ui_tokens_gen.h"

/*
 * 设计令牌只读访问。
 * 数值唯一来源是 themes/tokens.json（生成头 ui_tokens_gen.h），
 * 页面与组件禁止写自由数值；动效时长、间距、圆角一律从这里取。
 */
namespace ui {

/* 尺寸令牌，单位 du */
int32_t size(tok::Size id);
const char *sizeName(tok::Size id);

/* 阈值令牌，单位见令牌名（du / ms / deg / 千分比） */
int32_t threshold(tok::Threshold id);
const char *thresholdName(tok::Threshold id);

/* 动效令牌：时长类为 ms，比例类为千分比 */
int32_t motion(tok::Motion id);
const char *motionName(tok::Motion id);

/* 工作台页面令牌，单位见令牌名（du / ms / 个） */
int32_t workbench(tok::Workbench id);
const char *workbenchName(tok::Workbench id);

/* 正在播放页面令牌，单位见令牌名（du / ms / 个） */
int32_t playing(tok::Playing id);
const char *playingName(tok::Playing id);

/* 字号层级：sizeDu 为逻辑单位，渲染像素由 UiFont 求解 */
const tok::TypeLevel &type(tok::Type id);

/* 信息区高度（du）-> 填充档位 L1..L5 */
uint8_t fillLevel(int32_t infoHeightDu);

}  // namespace ui
