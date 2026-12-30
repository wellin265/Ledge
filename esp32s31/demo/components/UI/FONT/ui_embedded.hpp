#pragma once

#include <cstddef>
#include <cstdint>

/*
 * 内嵌资源表：本工程没有 storage 分区，UI 字体 binfont 与图标 blob 通过
 * target_add_binary_data 直接链接进 app 镜像（Flash 只读映射），
 * 运行时由 UiFont / UiIcon 拷入 PSRAM 交给 LVGL。
 */
namespace ui_embed {

struct FontEntry {
    int32_t px;
    int32_t weight;
    const uint8_t *data;
    uint32_t size;
};

const FontEntry *fonts(std::size_t *count);
const uint8_t *iconsData(uint32_t *size);

}  // namespace ui_embed
