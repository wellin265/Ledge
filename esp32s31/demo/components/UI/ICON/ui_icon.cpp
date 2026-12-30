#include "ui_icon.hpp"

#include <cstdio>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_embedded.hpp"
#include "ui_icons_gen.h"

namespace {
constexpr const char *TAG = "UI_ICON";

/* 取最接近的像素档；宁可偏大不偏小，避免小图标被放大糊边 */
int32_t sizeIndexFor(int32_t px)
{
    int32_t best = 0;
    for (int32_t i = 0; i < ui_icons::kSizeCount; ++i) {
        best = i;
        if (ui_icons::kSizes[i] >= px) {
            break;
        }
    }
    return best;
}
}  // namespace

const char *UiIcon::s_dir = nullptr;
uint8_t *UiIcon::s_blob = nullptr;
lv_image_dsc_t UiIcon::s_dsc[ui_icons::kIconCount][ui_icons::kSizeCount] = {};
bool UiIcon::s_ready[ui_icons::kIconCount][ui_icons::kSizeCount] = {};

void UiIcon::init(const char *dir)
{
    /* 重复 init（视口模拟 / 重新装配）时先释放旧 blob，否则每次都会泄漏 ~214 KB PSRAM */
    if (s_blob != nullptr) {
        heap_caps_free(s_blob);
        s_blob = nullptr;
    }

    s_dir = dir;
    std::memset(s_ready, 0, sizeof(s_ready));

    if (dir == nullptr) {
        return;
    }

    char path[128];
    std::snprintf(path, sizeof(path), "%s/icons.bin", dir);
    std::FILE *file = std::fopen(path, "rb");
    if (file == nullptr) {
        ESP_LOGW(TAG, "图标库缺失: %s", path);
        return;
    }

    /* 整个图标库一次性读进 PSRAM：约 214 KB，放内部 RAM 会挤占 LVGL 堆。
       之后每张图只是 blob 里的一个偏移，不再有逐文件开销。 */
    const std::size_t bytes = static_cast<std::size_t>(ui_icons::kBlobBytes);
    uint8_t *buf = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
    if (buf == nullptr) {
        std::fclose(file);
        ESP_LOGE(TAG, "图标库分配失败 (%u 字节)", static_cast<unsigned>(bytes));
        return;
    }

    const std::size_t got = std::fread(buf, 1, bytes, file);
    std::fclose(file);
    if (got != bytes) {
        ESP_LOGE(TAG, "图标库读不全 (%u/%u)", static_cast<unsigned>(got), static_cast<unsigned>(bytes));
        heap_caps_free(buf);
        return;
    }

    s_blob = buf;
    ESP_LOGI(TAG, "图标库已加载: %u 字节, %d 个图标 x %d 档", static_cast<unsigned>(bytes),
             static_cast<int>(ui_icons::kIconCount), static_cast<int>(ui_icons::kSizeCount));
}

bool UiIcon::initEmbedded()
{
    if (s_blob != nullptr) {
        heap_caps_free(s_blob);
        s_blob = nullptr;
    }
    s_dir = nullptr;
    std::memset(s_ready, 0, sizeof(s_ready));

    uint32_t bytes = 0;
    const uint8_t *src = ui_embed::iconsData(&bytes);
    if (src == nullptr || bytes != static_cast<uint32_t>(ui_icons::kBlobBytes)) {
        ESP_LOGE(TAG, "内嵌图标库尺寸不符 (%u/%d)", static_cast<unsigned>(bytes), ui_icons::kBlobBytes);
        return false;
    }

    uint8_t *buf = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        buf = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    }
    if (buf == nullptr) {
        ESP_LOGE(TAG, "图标库分配失败 (%u 字节)", static_cast<unsigned>(bytes));
        return false;
    }
    std::memcpy(buf, src, bytes);
    s_blob = buf;
    ESP_LOGI(TAG, "内嵌图标库已加载: %u 字节, %d 个图标 x %d 档", static_cast<unsigned>(bytes),
             static_cast<int>(ui_icons::kIconCount), static_cast<int>(ui_icons::kSizeCount));
    return true;
}

bool UiIcon::available()
{
    return s_blob != nullptr;
}

const char *UiIcon::name(UiIconId id)
{
    const int32_t i = static_cast<int32_t>(id);
    if (i < 0 || i >= ui_icons::kIconCount) {
        return "";
    }
    return ui_icons::kNames[i];
}

const lv_image_dsc_t *UiIcon::dsc(UiIconId id, int32_t sizePx)
{
    const int32_t iconIndex = static_cast<int32_t>(id);
    const int32_t sizeIndex = sizeIndexFor(sizePx);
    if (s_blob == nullptr || iconIndex < 0 || iconIndex >= ui_icons::kIconCount) {
        return nullptr;
    }

    if (!s_ready[iconIndex][sizeIndex]) {
        s_ready[iconIndex][sizeIndex] = true;
        const ui_icons::Entry &e = ui_icons::kIndex[iconIndex][sizeIndex];
        lv_image_dsc_t *d = &s_dsc[iconIndex][sizeIndex];
        std::memset(d, 0, sizeof(*d));
        d->header.magic = LV_IMAGE_HEADER_MAGIC;
        d->header.cf = LV_COLOR_FORMAT_A8;
        d->header.w = static_cast<uint32_t>(ui_icons::kSizes[sizeIndex]);
        d->header.h = static_cast<uint32_t>(ui_icons::kSizes[sizeIndex]);
        d->header.stride = e.stride;
        d->data_size = e.bytes;
        d->data = s_blob + e.offset;
    }
    return &s_dsc[iconIndex][sizeIndex];
}

void UiIcon::apply(lv_obj_t *image, UiIconId id, int32_t sizeDu)
{
    if (image == nullptr) {
        return;
    }

    const int32_t px = UiBoard::px(sizeDu);
    lv_obj_set_size(image, px, px);

    const lv_image_dsc_t *d = dsc(id, px);
    if (d == nullptr) {
        /* 图标缺失时留一个空位：尺寸仍然占住，布局不会塌，但不会画出错误图形 */
        lv_image_set_src(image, nullptr);
        return;
    }
    lv_image_set_src(image, d);
}
