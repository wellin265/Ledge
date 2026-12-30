#pragma once

#include <cstdint>

#include "lvgl.h"

/*
 * 图标。
 *
 * 图标是 storage 分区里的 A8（纯 alpha）位图，由 tools/gen_icons.py 从
 * docs/design/src/icon_kit.py 的矢量定义栅格化而来，按实际用到的像素档各出一张。
 *
 * 为什么用 A8 位图而不是字体符号：
 *   * 颜色必须跟随 currentColor（S1 §5.1「默认 currentColor；禁止多色图标」）。
 *     A8 只带 alpha，填充色完全交给 LVGL 的 image_recolor，天然单色可着色；
 *     LVGL 内置的 LV_SYMBOL_* 只能凑合用，缺麦克风 / 文档 / 日历等图形。
 *   * 矢量定义已经在 icon_kit.py 里，栅格化即可，不必反算字形轮廓。
 *   * 设备端不做缩放：每个像素档一张图，避免缩放糊边。
 *
 * 着色统一走 UiTheme::applyTextColor()——它对图像对象同时写 image_recolor，
 * 因此调用方不需要区分 label 与 image。
 */
enum class UiIconId : uint8_t {
    Signal4,
    Signal3,
    Signal2,
    Signal1,
    Signal0,
    Wifi,
    WifiOff,
    Bluetooth,
    BluetoothOff,
    BatteryFull,
    Battery3,
    Battery2,
    Battery1,
    BatteryLow,
    BatteryCharging,
    Check,
    Info,
    Warning,
    Error,
    Mic,
    MicOff,
    Stop,
    Command,
    EmptyBox,
    Prev,
    Play,
    Pause,
    Next,
    Speaker,
    Lyric,
    NoLyrics,
    Quota,
    Clock,
    Retry,
    Close,
    ChevronRight,
    More,
    Count
};

class UiIcon {
public:
    /* 图标目录（storage 分区挂载点下的 icons/）。传 nullptr 时 apply 退化为空图标 */
    static void init(const char *dir);

    /* 本工程无 storage 分区：从链接进固件的内嵌 icons.bin 加载图标库 */
    static bool initEmbedded();

    /* 图标名（与 gen_icons.py 的 ICONS 一一对应），供巡检页与日志使用 */
    static const char *name(UiIconId id);

    /* 把图标落到一个 lv_image 上：按 sizeDu 换算像素，取最接近的像素档。
       obj 必须是 lv_image（用 lv_image_create 创建）。 */
    static void apply(lv_obj_t *image, UiIconId id, int32_t sizeDu);

    /* 取某个像素档的图像描述符；未加载或缺失时返回 nullptr */
    static const lv_image_dsc_t *dsc(UiIconId id, int32_t sizePx);

    static bool available();

private:
    static constexpr int32_t kIconCount = static_cast<int32_t>(UiIconId::Count);

    static const char *s_dir;
    static uint8_t *s_blob;  /* 整个图标库，一次读进 PSRAM */
    static lv_image_dsc_t s_dsc[kIconCount][6];
    static bool s_ready[kIconCount][6];
};
