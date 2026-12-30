#include "ui_page.hpp"

#include <cstring>

#include "esp_log.h"

namespace {
constexpr const char *TAG = "UI_PAGE";
}

UiPageContract UiPageRegistry::s_pages[kMaxPages] = {};
uint8_t UiPageRegistry::s_count = 0;

bool UiPageRegistry::add(const UiPageContract &page)
{
    if (page.id == nullptr || page.build == nullptr) {
        ESP_LOGE(TAG, "页面契约缺少 id 或 build");
        return false;
    }
    if (s_count >= kMaxPages) {
        ESP_LOGE(TAG, "页面数超过上限 %u", static_cast<unsigned>(kMaxPages));
        return false;
    }
    if (find(page.id) != nullptr) {
        ESP_LOGE(TAG, "页面 id 重复: %s", page.id);
        return false;
    }
    /* navOrder 必须唯一：重复会让页序与 navOrder 脱钩，跳转按 id 查下标才稳 */
    for (uint8_t i = 0; i < s_count; ++i) {
        if (s_pages[i].navOrder == page.navOrder) {
            ESP_LOGE(TAG, "页面 navOrder 重复: %u（%s）", static_cast<unsigned>(page.navOrder), page.id);
            return false;
        }
    }

    /* 按 navOrder 插入，保持 at() 顺序即页序 */
    uint8_t pos = s_count;
    while (pos > 0 && s_pages[pos - 1].navOrder > page.navOrder) {
        s_pages[pos] = s_pages[pos - 1];
        --pos;
    }
    s_pages[pos] = page;
    ++s_count;

    ESP_LOGI(TAG, "注册页面 %s（navOrder %u）", page.id, static_cast<unsigned>(page.navOrder));
    return true;
}

uint8_t UiPageRegistry::count()
{
    return s_count;
}

const UiPageContract *UiPageRegistry::at(uint8_t index)
{
    return index < s_count ? &s_pages[index] : nullptr;
}

const UiPageContract *UiPageRegistry::find(const char *id)
{
    if (id == nullptr) {
        return nullptr;
    }
    for (uint8_t i = 0; i < s_count; ++i) {
        if (std::strcmp(s_pages[i].id, id) == 0) {
            return &s_pages[i];
        }
    }
    return nullptr;
}

int32_t UiPageRegistry::indexOf(const char *id)
{
    if (id == nullptr) {
        return -1;
    }
    for (uint8_t i = 0; i < s_count; ++i) {
        if (std::strcmp(s_pages[i].id, id) == 0) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void UiPageRegistry::clear()
{
    s_count = 0;
}
