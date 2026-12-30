#include "ui_material.hpp"

#include <cstring>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ui_board.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

namespace {
constexpr const char *TAG = "UI_MATERIAL";
constexpr int32_t kBytesPerPixel = 3;
constexpr int32_t kBlurPasses = 2;

int32_t clampIndex(int32_t v, int32_t max)
{
    return v < 0 ? 0 : (v > max ? max : v);
}

/* 滑动窗口盒式模糊：每像素 O(1)，与半径无关 */
void boxBlurH(uint8_t *data, int32_t stride, int32_t w, int32_t h, int32_t radius, uint8_t *tmp)
{
    const int32_t window = 2 * radius + 1;
    for (int32_t y = 0; y < h; ++y) {
        uint8_t *row = data + y * stride;
        std::memcpy(tmp, row, static_cast<std::size_t>(w) * kBytesPerPixel);

        for (int32_t c = 0; c < kBytesPerPixel; ++c) {
            int32_t acc = 0;
            for (int32_t i = -radius; i <= radius; ++i) {
                acc += tmp[clampIndex(i, w - 1) * kBytesPerPixel + c];
            }
            for (int32_t x = 0; x < w; ++x) {
                row[x * kBytesPerPixel + c] = static_cast<uint8_t>(acc / window);
                acc += tmp[clampIndex(x + radius + 1, w - 1) * kBytesPerPixel + c] -
                       tmp[clampIndex(x - radius, w - 1) * kBytesPerPixel + c];
            }
        }
    }
}

void boxBlurV(uint8_t *data, int32_t stride, int32_t w, int32_t h, int32_t radius, uint8_t *tmp)
{
    const int32_t window = 2 * radius + 1;
    for (int32_t x = 0; x < w; ++x) {
        for (int32_t c = 0; c < kBytesPerPixel; ++c) {
            for (int32_t y = 0; y < h; ++y) {
                tmp[y] = data[y * stride + x * kBytesPerPixel + c];
            }

            int32_t acc = 0;
            for (int32_t i = -radius; i <= radius; ++i) {
                acc += tmp[clampIndex(i, h - 1)];
            }
            for (int32_t y = 0; y < h; ++y) {
                data[y * stride + x * kBytesPerPixel + c] = static_cast<uint8_t>(acc / window);
                acc += tmp[clampIndex(y + radius + 1, h - 1)] - tmp[clampIndex(y - radius, h - 1)];
            }
        }
    }
}
}  // namespace

UiMaterial::Entry UiMaterial::s_entries[UiMaterial::kMaxEntries] = {};
lv_draw_buf_t *UiMaterial::s_work = nullptr;
uint8_t *UiMaterial::s_workData = nullptr;
uint32_t UiMaterial::s_workSize = 0;
uint8_t *UiMaterial::s_tmp = nullptr;
uint32_t UiMaterial::s_tmpSize = 0;

bool UiMaterial::init()
{
    if (s_work != nullptr) {
        return true;
    }

    lv_display_t *display = lv_display_get_default();
    if (display == nullptr) {
        ESP_LOGE(TAG, "没有默认显示设备，磨砂材质不可用");
        return false;
    }

    const uint32_t w = lv_display_get_horizontal_resolution(display);
    const uint32_t h = lv_display_get_vertical_resolution(display);
    const uint32_t stride = lv_draw_buf_width_to_stride(w, LV_COLOR_FORMAT_RGB888);
    const uint32_t size = stride * h;
    const uint32_t tmpSize = w * kBytesPerPixel > h ? w * kBytesPerPixel : h;

    s_work = static_cast<lv_draw_buf_t *>(heap_caps_malloc(sizeof(lv_draw_buf_t), MALLOC_CAP_8BIT));
    s_workData = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    s_tmp = static_cast<uint8_t *>(heap_caps_malloc(tmpSize, MALLOC_CAP_8BIT));
    if (s_work == nullptr || s_workData == nullptr || s_tmp == nullptr) {
        ESP_LOGE(TAG, "磨砂缓冲分配失败（快照 %u 字节 PSRAM + 临时 %u 字节）", static_cast<unsigned>(size),
                 static_cast<unsigned>(tmpSize));
        deinit();
        return false;
    }

    if (lv_draw_buf_init(s_work, w, h, LV_COLOR_FORMAT_RGB888, stride, s_workData, size) != LV_RESULT_OK) {
        ESP_LOGE(TAG, "快照缓冲初始化失败");
        deinit();
        return false;
    }

    s_workSize = size;
    s_tmpSize = tmpSize;
    ESP_LOGI(TAG, "磨砂材质就绪：快照缓冲 %u x %u，%u 字节 PSRAM", static_cast<unsigned>(w),
             static_cast<unsigned>(h), static_cast<unsigned>(size));
    return true;
}

void UiMaterial::deinit()
{
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        freeEntry(&s_entries[i]);
    }

    if (s_work != nullptr) {
        heap_caps_free(s_work);
        s_work = nullptr;
    }
    if (s_workData != nullptr) {
        heap_caps_free(s_workData);
        s_workData = nullptr;
    }
    if (s_tmp != nullptr) {
        heap_caps_free(s_tmp);
        s_tmp = nullptr;
    }
    s_workSize = 0;
    s_tmpSize = 0;
}

UiMaterial::Entry *UiMaterial::entryFor(lv_obj_t *obj)
{
    Entry *free = nullptr;
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            return &s_entries[i];
        }
        if (free == nullptr && s_entries[i].obj == nullptr) {
            free = &s_entries[i];
        }
    }
    if (free == nullptr) {
        ESP_LOGE(TAG, "磨砂层数量超过上限 %u", static_cast<unsigned>(kMaxEntries));
        return nullptr;
    }
    free->obj = obj;
    /* 删除回调跟着对象挂一份：对象没了就自动回收，避免悬垂指针与 PSRAM 泄漏。
       先摘再挂，Entry 反复回收重建也不会在同一个对象上叠出多份回调 */
    lv_obj_remove_event_cb(obj, onObjDeleted);
    lv_obj_add_event_cb(obj, onObjDeleted, LV_EVENT_DELETE, nullptr);
    return free;
}

bool UiMaterial::ensureBuffer(Entry *entry, int32_t w, int32_t h)
{
    if (entry->buf != nullptr && entry->w == w && entry->h == h) {
        return true;
    }

    if (entry->buf != nullptr) {
        /* 图片的 src 就是这块缓冲：先撤图片，再放缓冲，否则重绘会读到已释放内存 */
        dropImage(entry);
        heap_caps_free(entry->buf);
        entry->buf = nullptr;
    }
    if (entry->data != nullptr) {
        heap_caps_free(entry->data);
        entry->data = nullptr;
    }

    const uint32_t stride = lv_draw_buf_width_to_stride(static_cast<uint32_t>(w), LV_COLOR_FORMAT_RGB888);
    const uint32_t size = stride * static_cast<uint32_t>(h);

    entry->buf = static_cast<lv_draw_buf_t *>(heap_caps_malloc(sizeof(lv_draw_buf_t), MALLOC_CAP_8BIT));
    entry->data = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (entry->buf == nullptr || entry->data == nullptr) {
        ESP_LOGE(TAG, "磨砂层缓冲分配失败：%d x %d（%u 字节）", static_cast<int>(w), static_cast<int>(h),
                 static_cast<unsigned>(size));
        freeEntry(entry);
        return false;
    }

    if (lv_draw_buf_init(entry->buf, static_cast<uint32_t>(w), static_cast<uint32_t>(h), LV_COLOR_FORMAT_RGB888,
                         stride, entry->data, size) != LV_RESULT_OK) {
        ESP_LOGE(TAG, "磨砂层缓冲初始化失败");
        freeEntry(entry);
        return false;
    }

    entry->dataSize = size;
    entry->w = w;
    entry->h = h;
    return true;
}

void UiMaterial::dropImage(Entry *entry)
{
    if (entry->image != nullptr) {
        lv_obj_delete(entry->image);
        entry->image = nullptr;
    }
}

void UiMaterial::freeEntry(Entry *entry)
{
    if (entry->buf != nullptr) {
        heap_caps_free(entry->buf);
    }
    if (entry->data != nullptr) {
        heap_caps_free(entry->data);
    }
    *entry = Entry{};
}

void UiMaterial::release(lv_obj_t *obj)
{
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            /* 对象还活着：图片要自己删，否则它会留着指向已释放缓冲的 src */
            dropImage(&s_entries[i]);
            freeEntry(&s_entries[i]);
        }
    }
}

void UiMaterial::onObjDeleted(lv_event_t *e)
{
    /* 对象被删掉时自动回收：否则 Entry 里会留下悬垂指针 + 泄漏的 PSRAM 缓冲。
       只收缓冲不动图片：子图片由 LVGL 跟着父对象一起回收，
       在删除事件里再删子对象是重复释放 */
    lv_obj_t *obj = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    for (uint8_t i = 0; i < kMaxEntries; ++i) {
        if (s_entries[i].obj == obj) {
            freeEntry(&s_entries[i]);
        }
    }
}

bool UiMaterial::frost(lv_obj_t *obj, lv_obj_t *backdrop, tok::Color tint)
{
    if (obj == nullptr || backdrop == nullptr) {
        return false;
    }
    if (s_work == nullptr && !init()) {
        return false;
    }

    lv_obj_update_layout(backdrop);
    lv_obj_update_layout(obj);

    lv_area_t objArea{};
    lv_obj_get_coords(obj, &objArea);
    const int32_t w = lv_area_get_width(&objArea);
    const int32_t h = lv_area_get_height(&objArea);
    if (w <= 0 || h <= 0) {
        return false;
    }

    /* 步骤 1：藏起自己，快照背后画面 */
    const bool wasHidden = lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    const lv_result_t res = lv_snapshot_take_to_draw_buf(backdrop, LV_COLOR_FORMAT_RGB888, s_work);
    if (!wasHidden) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
    if (res != LV_RESULT_OK) {
        ESP_LOGE(TAG, "背后画面快照失败");
        return false;
    }

    Entry *entry = entryFor(obj);
    if (entry == nullptr || !ensureBuffer(entry, w, h)) {
        return false;
    }

    /* 步骤 2：裁出自身区域。快照区 = 背景对象坐标外扩 ext_draw_size，
     * ext 由快照宽高反推（该接口是 LVGL 私有符号，不能直接调） */
    lv_area_t backdropArea{};
    lv_obj_get_coords(backdrop, &backdropArea);
    const int32_t snapshotW = static_cast<int32_t>(s_work->header.w);
    const int32_t snapshotH = static_cast<int32_t>(s_work->header.h);
    const int32_t ext = (snapshotW - lv_area_get_width(&backdropArea)) / 2;
    const int32_t ox = clampIndex(objArea.x1 - (backdropArea.x1 - ext), snapshotW - 1);
    const int32_t oy = clampIndex(objArea.y1 - (backdropArea.y1 - ext), snapshotH - 1);
    const int32_t copyW = w < snapshotW - ox ? w : snapshotW - ox;
    const int32_t copyH = h < snapshotH - oy ? h : snapshotH - oy;
    if (copyW <= 0 || copyH <= 0) {
        ESP_LOGE(TAG, "磨砂区域落在快照之外");
        return false;
    }

    const int32_t srcStride = static_cast<int32_t>(s_work->header.stride);
    const int32_t dstStride = static_cast<int32_t>(entry->buf->header.stride);
    uint8_t *dst = entry->buf->data;
    const uint8_t *src = s_work->data + oy * srcStride + ox * kBytesPerPixel;
    for (int32_t y = 0; y < copyH; ++y) {
        std::memcpy(dst + y * dstStride, src + y * srcStride, static_cast<std::size_t>(copyW) * kBytesPerPixel);
        /* 右侧不足时用行尾像素补齐，避免把未初始化内存画上屏 */
        for (int32_t x = copyW; x < w; ++x) {
            std::memcpy(dst + y * dstStride + x * kBytesPerPixel,
                        dst + y * dstStride + (copyW - 1) * kBytesPerPixel, kBytesPerPixel);
        }
    }
    for (int32_t y = copyH; y < h; ++y) {
        std::memcpy(dst + y * dstStride, dst + (copyH - 1) * dstStride, static_cast<std::size_t>(w) * kBytesPerPixel);
    }

    /* 步骤 3：模糊（半径取 kFrostedBlur，两轮横竖盒式近似高斯） */
    const int32_t radius = UiBoard::px(tok::kFrostedBlur) / 2 > 1 ? UiBoard::px(tok::kFrostedBlur) / 2 : 1;
    for (int32_t pass = 0; pass < kBlurPasses; ++pass) {
        boxBlurH(dst, dstStride, w, h, radius, s_tmp);
        boxBlurV(dst, dstStride, w, h, radius, s_tmp);
    }

    /* 步骤 4：叠底色，不透明度夹在令牌区间内 */
    int32_t alpha = UiTheme::opa(tint);
    const int32_t alphaMin = tok::kFrostedOpacityMinPermille * 255 / 1000;
    const int32_t alphaMax = tok::kFrostedOpacityMaxPermille * 255 / 1000;
    if (alpha < alphaMin) {
        alpha = alphaMin;
    }
    if (alpha > alphaMax) {
        alpha = alphaMax;
    }

    const uint32_t argb = UiTheme::argb(tint);
    const int32_t tintR = static_cast<int32_t>((argb >> 16) & 0xFFU);
    const int32_t tintG = static_cast<int32_t>((argb >> 8) & 0xFFU);
    const int32_t tintB = static_cast<int32_t>(argb & 0xFFU);
    /* LVGL 的 RGB888 在内存里是 B,G,R 顺序（见 lv_draw_sw_blend_to_rgb888.c），
       所以 px[0] 要混 tintB、px[2] 要混 tintR；写反了会把有色 tint 的红蓝通道对调 */
    for (int32_t y = 0; y < h; ++y) {
        uint8_t *row = dst + y * dstStride;
        for (int32_t x = 0; x < w; ++x) {
            uint8_t *px = row + x * kBytesPerPixel;
            px[0] = static_cast<uint8_t>((px[0] * (255 - alpha) + tintB * alpha) / 255);
            px[1] = static_cast<uint8_t>((px[1] * (255 - alpha) + tintG * alpha) / 255);
            px[2] = static_cast<uint8_t>((px[2] * (255 - alpha) + tintR * alpha) / 255);
        }
    }

    /* 步骤 5：贴成最底层图片，并让圆角裁掉图片四角。
       删除回调已由 entryFor() 挂在对象上，这里只管图片本身 */
    if (entry->image == nullptr) {
        entry->image = lv_image_create(obj);
        lv_obj_clear_flag(entry->image, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_move_to_index(entry->image, 0);
    }
    lv_obj_set_style_clip_corner(obj, true, LV_PART_MAIN);
    lv_image_set_src(entry->image, entry->buf);
    lv_obj_set_size(entry->image, w, h);
    lv_obj_set_pos(entry->image, 0, 0);
    lv_obj_invalidate(entry->image);

    return true;
}
