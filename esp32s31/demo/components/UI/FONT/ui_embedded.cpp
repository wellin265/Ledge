#include "ui_embedded.hpp"

/* 链接器符号来自 components/UI/CMakeLists.txt 的 target_add_binary_data；组合须与 tools/gen_ui_fonts.py 的 TARGETS 一致 */
extern "C" {
extern const uint8_t _binary_uia_12_400_bin_start[];
extern const uint8_t _binary_uia_12_400_bin_end[];
extern const uint8_t _binary_uia_12_500_bin_start[];
extern const uint8_t _binary_uia_12_500_bin_end[];
extern const uint8_t _binary_uia_12_600_bin_start[];
extern const uint8_t _binary_uia_12_600_bin_end[];
extern const uint8_t _binary_uia_14_400_bin_start[];
extern const uint8_t _binary_uia_14_400_bin_end[];
extern const uint8_t _binary_uia_14_500_bin_start[];
extern const uint8_t _binary_uia_14_500_bin_end[];
extern const uint8_t _binary_uia_14_600_bin_start[];
extern const uint8_t _binary_uia_14_600_bin_end[];
extern const uint8_t _binary_uia_16_400_bin_start[];
extern const uint8_t _binary_uia_16_400_bin_end[];
extern const uint8_t _binary_uia_16_500_bin_start[];
extern const uint8_t _binary_uia_16_500_bin_end[];
extern const uint8_t _binary_uia_16_600_bin_start[];
extern const uint8_t _binary_uia_16_600_bin_end[];
extern const uint8_t _binary_uia_22_400_bin_start[];
extern const uint8_t _binary_uia_22_400_bin_end[];
extern const uint8_t _binary_uia_22_500_bin_start[];
extern const uint8_t _binary_uia_22_500_bin_end[];
extern const uint8_t _binary_uia_22_600_bin_start[];
extern const uint8_t _binary_uia_22_600_bin_end[];
extern const uint8_t _binary_icons_bin_start[];
extern const uint8_t _binary_icons_bin_end[];
}

namespace {

#define UI_FONT_ENTRY(px, weight)                                                          \
    {                                                                                      \
        px, weight, _binary_uia_##px##_##weight##_bin_start,                               \
            static_cast<uint32_t>(_binary_uia_##px##_##weight##_bin_end -                  \
                                  _binary_uia_##px##_##weight##_bin_start)                 \
    }

const ui_embed::FontEntry kFonts[] = {
    UI_FONT_ENTRY(12, 400),
    UI_FONT_ENTRY(12, 500),
    UI_FONT_ENTRY(12, 600),
    UI_FONT_ENTRY(14, 400),
    UI_FONT_ENTRY(14, 500),
    UI_FONT_ENTRY(14, 600),
    UI_FONT_ENTRY(16, 400),
    UI_FONT_ENTRY(16, 500),
    UI_FONT_ENTRY(16, 600),
    UI_FONT_ENTRY(22, 400),
    UI_FONT_ENTRY(22, 500),
    UI_FONT_ENTRY(22, 600),
};

#undef UI_FONT_ENTRY

}  // namespace

const ui_embed::FontEntry *ui_embed::fonts(std::size_t *count)
{
    if (count != nullptr) {
        *count = sizeof(kFonts) / sizeof(kFonts[0]);
    }
    return kFonts;
}

extern const uint8_t *ui_embed::iconsData(uint32_t *size)
{
    if (size != nullptr) {
        *size = static_cast<uint32_t>(_binary_icons_bin_end - _binary_icons_bin_start);
    }
    return _binary_icons_bin_start;
}
