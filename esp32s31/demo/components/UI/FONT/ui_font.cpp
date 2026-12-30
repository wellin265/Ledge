#include "ui_font.hpp"

#include <cstdio>
#include <cstring>

#include <dirent.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_embedded.hpp"

namespace {
constexpr const char *TAG = "UI_FONT";

/* 外部字体命名：<dir>/ui_<px>_<weight>.bin，weight 为 400 / 500 / 600 */
constexpr int32_t kMinSearchPx = 8;
constexpr int32_t kMaxSearchPx = 64;
constexpr std::size_t kMaxLoaded = 32;
constexpr std::size_t kMaxAvailable = 32;

struct LoadedFont {
    int32_t px;
    int32_t weight;
    const lv_font_t *font;
};

struct Available {
    int32_t px = 0;
    int32_t weight = 0;
};

LoadedFont s_loaded[kMaxLoaded];
std::size_t s_loadedCount = 0;

/* 可用字体组合表：内嵌模式来自链接进固件的字体表，外部目录模式来自目录列表；查表取，不穷举 fopen */
Available s_available[kMaxAvailable];
std::size_t s_availableCount = 0;

bool hasCombo(int32_t px, int32_t weight)
{
    for (std::size_t i = 0; i < s_availableCount; ++i) {
        if (s_available[i].px == px && s_available[i].weight == weight) {
            return true;
        }
    }
    return false;
}

void listAvailable(const char *dir)
{
    s_availableCount = 0;
    if (dir == nullptr) {
        return;
    }

    DIR *handle = opendir(dir);
    if (handle == nullptr) {
        ESP_LOGW(TAG, "字体目录打不开: %s", dir);
        return;
    }

    struct dirent *entry = nullptr;
    while ((entry = readdir(handle)) != nullptr) {
        /* sscanf 的 %d 要 int*；int32_t 在本平台是 long，必须用 int 临时量 */
        int px = 0;
        int weight = 0;
        if (std::sscanf(entry->d_name, "ui_%d_%d.bin", &px, &weight) == 2 && px > 0 && weight > 0) {
            if (s_availableCount < kMaxAvailable) {
                s_available[s_availableCount++] = Available{static_cast<int32_t>(px), static_cast<int32_t>(weight)};
            }
        }
    }
    closedir(handle);
    ESP_LOGI(TAG, "字体目录 %s：%u 个 binfont", dir, static_cast<unsigned>(s_availableCount));
}

/* 本工程没有 storage 分区：字体表来自链接进固件的内嵌 binfont */
void listEmbedded()
{
    s_availableCount = 0;
    std::size_t count = 0;
    const ui_embed::FontEntry *fonts = ui_embed::fonts(&count);
    for (std::size_t i = 0; i < count && s_availableCount < kMaxAvailable; ++i) {
        s_available[s_availableCount++] = Available{fonts[i].px, fonts[i].weight};
    }
    ESP_LOGI(TAG, "内嵌字体：%u 个 binfont", static_cast<unsigned>(s_availableCount));
}

/* 从 Flash 映射的内嵌 binfont 拷入 PSRAM 并交给 LVGL；缓冲区由字体持有，不可释放 */
const lv_font_t *loadEmbedded(int32_t px, int32_t weight)
{
    std::size_t count = 0;
    const ui_embed::FontEntry *fonts = ui_embed::fonts(&count);
    const ui_embed::FontEntry *hit = nullptr;
    for (std::size_t i = 0; i < count; ++i) {
        if (fonts[i].px == px && fonts[i].weight == weight) {
            hit = &fonts[i];
            break;
        }
    }
    if (hit == nullptr) {
        return nullptr;
    }

    void *buffer = heap_caps_malloc(hit->size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buffer == nullptr) {
        buffer = heap_caps_malloc(hit->size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (buffer == nullptr) {
        ESP_LOGE(TAG, "字体缓冲分配失败 ui_%d_%d (%u 字节)", static_cast<int>(px), static_cast<int>(weight),
                 static_cast<unsigned>(hit->size));
        return nullptr;
    }
    std::memcpy(buffer, hit->data, hit->size);

    lv_font_t *font = lv_binfont_create_from_buffer(buffer, hit->size);
    if (font == nullptr) {
        ESP_LOGE(TAG, "binfont 解析失败 ui_%d_%d", static_cast<int>(px), static_cast<int>(weight));
        heap_caps_free(buffer);
        return nullptr;
    }

    if (s_loadedCount < kMaxLoaded) {
        s_loaded[s_loadedCount++] = LoadedFont{px, weight, font};
    }
    ESP_LOGI(TAG, "载入内嵌字体 ui_%d_%d (%u 字节)", static_cast<int>(px), static_cast<int>(weight),
             static_cast<unsigned>(hit->size));
    return font;
}

int32_t weightValue(UiWeight w)
{
    switch (w) {
    case UiWeight::Medium:
        return 500;
    case UiWeight::SemiBold:
        return 600;
    default:
        return 400;
    }
}

UiWeight weightFromValue(int32_t value)
{
    if (value >= 600) {
        return UiWeight::SemiBold;
    }
    if (value >= 500) {
        return UiWeight::Medium;
    }
    return UiWeight::Regular;
}

const lv_font_t *findLoaded(int32_t px, int32_t weight)
{
    for (std::size_t i = 0; i < s_loadedCount; ++i) {
        if (s_loaded[i].px == px && s_loaded[i].weight == weight) {
            return s_loaded[i].font;
        }
    }
    return nullptr;
}

/* 读取整个 binfont 到 PSRAM 并交给 LVGL；缓冲区由字体持有，不可释放 */
const lv_font_t *loadOne(const char *dir, int32_t px, int32_t weight)
{
    char path[96];
    std::snprintf(path, sizeof(path), "%s/ui_%d_%d.bin", dir, static_cast<int>(px), static_cast<int>(weight));

    std::FILE *file = std::fopen(path, "rb");
    if (file == nullptr) {
        return nullptr;
    }

    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size <= 0) {
        std::fclose(file);
        return nullptr;
    }

    void *buffer = heap_caps_malloc(static_cast<std::size_t>(size), MALLOC_CAP_SPIRAM);
    if (buffer == nullptr) {
        ESP_LOGE(TAG, "字体缓冲分配失败 %s (%ld 字节)", path, size);
        std::fclose(file);
        return nullptr;
    }

    const std::size_t got = std::fread(buffer, 1, static_cast<std::size_t>(size), file);
    std::fclose(file);
    if (got != static_cast<std::size_t>(size)) {
        ESP_LOGE(TAG, "字体读取不完整 %s", path);
        heap_caps_free(buffer);
        return nullptr;
    }

    lv_font_t *font = lv_binfont_create_from_buffer(buffer, static_cast<uint32_t>(size));
    if (font == nullptr) {
        ESP_LOGE(TAG, "binfont 解析失败 %s", path);
        heap_caps_free(buffer);
        return nullptr;
    }

    if (s_loadedCount < kMaxLoaded) {
        s_loaded[s_loadedCount++] = LoadedFont{px, weight, font};
    }
    ESP_LOGI(TAG, "载入外部字体 %s (%ld 字节)", path, size);
    return font;
}

/* 精确命中 px+weight 才加载（候选集来自 listEmbedded() 或 listAvailable()）；找不到时由 pickAndLoad 换尺寸 */
const lv_font_t *acquire(const char *dir, int32_t px, int32_t weight)
{
    if (px < kMinSearchPx || px > kMaxSearchPx) {
        return nullptr;
    }
    const lv_font_t *cached = findLoaded(px, weight);
    if (cached != nullptr) {
        return cached;
    }
    if (!hasCombo(px, weight)) {
        return nullptr;
    }
    if (dir == nullptr) {
        return loadEmbedded(px, weight);
    }
    return loadOne(dir, px, weight);
}

/* 按「先向下、再向上」在候选表里挑一个真实存在的组合并载入 */
const lv_font_t *pickAndLoad(const char *dir, int32_t target, int32_t weight)
{
    for (int32_t delta = 0; delta <= target - kMinSearchPx; ++delta) {
        if (hasCombo(target - delta, weight)) {
            return acquire(dir, target - delta, weight);
        }
    }
    for (int32_t delta = 1; delta <= kMaxSearchPx - target; ++delta) {
        if (hasCombo(target + delta, weight)) {
            return acquire(dir, target + delta, weight);
        }
    }
    return nullptr;
}
}  // namespace

int32_t UiFont::s_px[kLevelCount] = {};
const lv_font_t *UiFont::s_font[kLevelCount][kWeightCount] = {};
const lv_font_t *UiFont::s_latin[16] = {};
int32_t UiFont::s_latinPx[16] = {};
std::size_t UiFont::s_latinCount = 0;
bool UiFont::s_hasExternal = false;

void UiFont::solve()
{
    for (std::size_t i = 0; i < kLevelCount; ++i) {
        const tok::TypeLevel &level = tok::kType[i];
        const int32_t raw = (static_cast<int32_t>(level.sizeDu) * UiBoard::duX1000() + 500) / 1000;
        s_px[i] = raw < tok::kTypeMinRenderPx ? tok::kTypeMinRenderPx : raw;
    }

    /* 尾部 mergeBelowFloor 级允许合并在可读性下限上，其上各级逐级向上补足层级差 */
    const int32_t count = static_cast<int32_t>(kLevelCount);
    const int32_t merge = tok::kTypeMergeBelowFloor;
    for (int32_t i = count - merge - 1; i >= 0; --i) {
        const int32_t need = s_px[i + 1] + tok::kTypeMinLevelDeltaPx;
        if (s_px[i] < need) {
            s_px[i] = need;
        }
    }
}

void UiFont::resolveFallback()
{
    struct Candidate {
        int32_t px;
        const lv_font_t *font;
    };
    const Candidate candidates[] = {
#if LV_FONT_MONTSERRAT_12
        {12, &lv_font_montserrat_12},
#endif
#if LV_FONT_MONTSERRAT_14
        {14, &lv_font_montserrat_14},
#endif
#if LV_FONT_MONTSERRAT_16
        {16, &lv_font_montserrat_16},
#endif
#if LV_FONT_MONTSERRAT_18
        {18, &lv_font_montserrat_18},
#endif
#if LV_FONT_MONTSERRAT_22
        {22, &lv_font_montserrat_22},
#endif
    };

    s_latinCount = 0;
    for (const Candidate &candidate : candidates) {
        if (s_latinCount < sizeof(s_latin) / sizeof(s_latin[0])) {
            s_latin[s_latinCount] = candidate.font;
            s_latinPx[s_latinCount] = candidate.px;
            ++s_latinCount;
        }
    }
}

bool UiFont::loadExternal(const char *dir)
{
    if (dir == nullptr) {
        listEmbedded();
    } else {
        listAvailable(dir);
    }

    bool any = false;

    for (std::size_t i = 0; i < kLevelCount; ++i) {
        const int32_t target = s_px[i];
        for (std::size_t w = 0; w < kWeightCount; ++w) {
            const int32_t weight = weightValue(static_cast<UiWeight>(w));
            const lv_font_t *font = pickAndLoad(dir, target, weight);

            s_font[i][w] = font;
            any = any || font != nullptr;
        }
    }

    return any;
}

void UiFont::init(const char *externalDir)
{
    solve();
    resolveFallback();

    /* 空指针表示使用内嵌字体；非空路径表示从外部目录读取（保留原接口） */
    s_hasExternal = loadExternal(externalDir);

    /* 字体缺失的槽位降级到内置 Montserrat 拉丁字体；字重差异随之丢失，由 dump 声明 */
    for (std::size_t i = 0; i < kLevelCount; ++i) {
        for (std::size_t w = 0; w < kWeightCount; ++w) {
            if (s_font[i][w] == nullptr) {
                s_font[i][w] = nearest(s_px[i]);
            }
        }
    }

    dump();
}

int32_t UiFont::renderPx(tok::Type level)
{
    return s_px[static_cast<std::size_t>(level)];
}

const lv_font_t *UiFont::get(tok::Type level, UiWeight weight)
{
    return s_font[static_cast<std::size_t>(level)][static_cast<std::size_t>(weight)];
}

const lv_font_t *UiFont::get(tok::Type level)
{
    const tok::TypeLevel &spec = tok::kType[static_cast<std::size_t>(level)];
    return get(level, weightFromValue(spec.weight));
}

/* 内置拉丁字体同时携带 LV_SYMBOL_*，图标符号必须走这里，不能用外部中文字体 */
const lv_font_t *UiFont::nearest(int32_t px)
{
    const lv_font_t *best = nullptr;
    int32_t bestPx = 0;

    for (std::size_t i = 0; i < s_latinCount; ++i) {
        const int32_t candidatePx = s_latinPx[i];
        if (best == nullptr) {
            best = s_latin[i];
            bestPx = candidatePx;
            continue;
        }
        /* 优先取不超过目标像素的最大字号；全部超出时取最小字号 */
        const bool better = (candidatePx <= px && candidatePx > bestPx) || (bestPx > px && candidatePx < bestPx);
        if (better) {
            best = s_latin[i];
            bestPx = candidatePx;
        }
    }

    return best != nullptr ? best : LV_FONT_DEFAULT;
}

bool UiFont::hasExternal()
{
    return s_hasExternal;
}

uint8_t UiFont::availableCount()
{
    return static_cast<uint8_t>(s_availableCount);
}

uint8_t UiFont::loadedCount()
{
    return static_cast<uint8_t>(s_loadedCount);
}

void UiFont::dump()
{
    char track[96];
    std::size_t offset = 0;
    for (std::size_t i = 0; i < kLevelCount && offset < sizeof(track); ++i) {
        offset += static_cast<std::size_t>(std::snprintf(track + offset, sizeof(track) - offset, "%s%d",
                                                        i == 0 ? "" : "/", static_cast<int>(s_px[i])));
    }

    ESP_LOGI(TAG, "字号轨道 %s px，外部字体 %s", track, s_hasExternal ? "已载入" : "缺失（降级内置拉丁字体，无中文字形）");
    if (!s_hasExternal) {
        ESP_LOGW(TAG, "字重 400/500/600 无法区分，合并层级只能靠颜色区分（S1 §4.2 规则 4 未满足）");
    }
}
