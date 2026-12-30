/* 由 tools/gen_fonts.py 生成，请勿手改。 */
#pragma once

#include <cstdint>

namespace agent_fonts_data {

struct Entry {
    const char *name;
    const uint8_t *start;
    const uint8_t *end;
};

extern "C" const uint8_t _binary_ui_12_400_full_bin_start[];
extern "C" const uint8_t _binary_ui_12_400_full_bin_end[];
extern "C" const uint8_t _binary_ui_12_500_bin_start[];
extern "C" const uint8_t _binary_ui_12_500_bin_end[];
extern "C" const uint8_t _binary_ui_14_500_bin_start[];
extern "C" const uint8_t _binary_ui_14_500_bin_end[];
extern "C" const uint8_t _binary_ui_14_600_bin_start[];
extern "C" const uint8_t _binary_ui_14_600_bin_end[];
extern "C" const uint8_t _binary_ui_16_600_bin_start[];
extern "C" const uint8_t _binary_ui_16_600_bin_end[];
extern "C" const uint8_t _binary_ui_22_600_bin_start[];
extern "C" const uint8_t _binary_ui_22_600_bin_end[];

inline const Entry kEntries[] = {
    {"ui_12_400_full", _binary_ui_12_400_full_bin_start, _binary_ui_12_400_full_bin_end},
    {"ui_12_500", _binary_ui_12_500_bin_start, _binary_ui_12_500_bin_end},
    {"ui_14_500", _binary_ui_14_500_bin_start, _binary_ui_14_500_bin_end},
    {"ui_14_600", _binary_ui_14_600_bin_start, _binary_ui_14_600_bin_end},
    {"ui_16_600", _binary_ui_16_600_bin_start, _binary_ui_16_600_bin_end},
    {"ui_22_600", _binary_ui_22_600_bin_start, _binary_ui_22_600_bin_end},
};
inline constexpr size_t kCount = sizeof(kEntries) / sizeof(kEntries[0]);

} // namespace agent_fonts_data
