#pragma once

#include <cstdint>

#include "lvgl.h"
#include "ui_tokens_gen.h"

/*
 * 字号求解与字体装配。
 *
 * 渲染像素规则（S1 §4.2 / §4.3）：
 *   1. px = round(字号 du × du)
 *   2. 可读性下限：CJK 渲染像素 >= minRenderPx，只升不降
 *   3. 层级差补偿：相邻层级差 >= minLevelDeltaPx，不足时向上补足
 *   4. 低于下限的尾部层级允许合并（mergeBelowFloor 级），合并后只能靠字重与颜色区分
 *
 * 字体来源优先级：外部 binfont（storage 分区）-> 内置拉丁字体回退。
 * 字重必须真实提供 400 / 500 / 600，禁止合成加粗；外部字体缺失时降级并在日志中声明。
 */
enum class UiWeight : uint8_t {
    Regular = 0,  /* 400 */
    Medium = 1,   /* 500 */
    SemiBold = 2, /* 600 */
};

class UiFont {
public:
    /* 求解当前板型的字号轨道，并装配字体；外部字体目录为空则只用回退字体 */
    static void init(const char *externalDir = nullptr);

    static int32_t renderPx(tok::Type level);
    static const lv_font_t *get(tok::Type level);                        /* 令牌字重 */
    static const lv_font_t *get(tok::Type level, UiWeight weight);
    static const lv_font_t *nearest(int32_t px);                         /* 按像素取最接近的可用字体 */

    static bool hasExternal();
    static void dump();

    /* 诊断：storage 里实际存在的 binfont 组合数 / 已载入内存的字体数（验收测试页用） */
    static uint8_t availableCount();
    static uint8_t loadedCount();

private:
    static void solve();
    static void resolveFallback();
    static bool loadExternal(const char *dir);

    static constexpr std::size_t kLevelCount = static_cast<std::size_t>(tok::Type::Count);
    static constexpr std::size_t kWeightCount = 3;

    static int32_t s_px[kLevelCount];
    static const lv_font_t *s_font[kLevelCount][kWeightCount];
    static const lv_font_t *s_latin[16];  /* 按像素升序的内置拉丁字体 */
    static int32_t s_latinPx[16];
    static std::size_t s_latinCount;
    static bool s_hasExternal;
};
