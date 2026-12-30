#include "agent_fonts.hpp"

#include <cstring>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "fonts_gen.h"

namespace {

constexpr const char *TAG = "AGENT_FONT";
constexpr size_t kFontCount = static_cast<size_t>(AgentFont::Count);

const lv_font_t *s_fonts[kFontCount] = {};
void *s_buffers[kFontCount] = {};

void *allocFontBuffer(size_t size)
{
    void *buf = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf == nullptr) {
        buf = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    return buf;
}

} // namespace

bool agentFontsInit()
{
    bool ok = true;
    for (size_t i = 0; i < agent_fonts_data::kCount && i < kFontCount; ++i) {
        const auto &entry = agent_fonts_data::kEntries[i];
        const size_t size = static_cast<size_t>(entry.end - entry.start);
        void *buf = allocFontBuffer(size);
        if (buf == nullptr) {
            ESP_LOGE(TAG, "字体缓冲分配失败 %s (%u B)", entry.name, static_cast<unsigned>(size));
            ok = false;
            continue;
        }
        std::memcpy(buf, entry.start, size);
        lv_font_t *font = lv_binfont_create_from_buffer(buf, static_cast<uint32_t>(size));
        if (font == nullptr) {
            ESP_LOGE(TAG, "binfont 解析失败 %s", entry.name);
            heap_caps_free(buf);
            ok = false;
            continue;
        }
        s_buffers[i] = buf;
        s_fonts[i] = font;
        ESP_LOGI(TAG, "载入字体 %s (%u B)", entry.name, static_cast<unsigned>(size));
    }
    return ok;
}

const lv_font_t *agentFont(AgentFont role)
{
    const size_t idx = static_cast<size_t>(role);
    if (idx >= kFontCount) {
        return nullptr;
    }
    return s_fonts[idx];
}
