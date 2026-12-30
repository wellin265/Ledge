#pragma once

#include <cstdint>

/* 1bpp 位图字体：ASCII 固定半角宽度，汉字固定全角宽度；汉字码点按 Unicode 升序排列供二分查找 */
struct UiFont {
    uint8_t ascii_w;
    uint8_t zh_w;
    uint8_t height;
    uint8_t bytes_per_row_zh;
    const uint8_t *ascii_bits;   /* 95 个字形，对应 ASCII 32..126 */
    uint16_t zh_count;
    const uint16_t *zh_codes;
    const uint8_t *zh_bits;
};

extern const UiFont g_font_16;
extern const UiFont g_font_24;
