#!/usr/bin/env python3
"""S1 §5 图标库 -> LVGL A8（纯 alpha）位图。

用法（需 Pillow：pip install Pillow）:
    python tools/gen_ui_icons.py            # 重新生成
    python tools/gen_ui_icons.py --check    # 只校验，不写文件

产物:
    assets/ui/icons/icons.bin               所有位图按顺序拼接的单文件 blob
    components/UI/ICON/ui_icons_gen.h       索引表（偏移 / 步进 / 字节数）
两者都提交进仓库（.gitignore 已对 icons.bin 放行）；构建期由 components/UI/CMakeLists.txt
通过 target_add_binary_data 内嵌进固件，运行时 UiIcon::initEmbedded() 拷入 PSRAM（无 storage 分区）。

为什么打成单文件 blob:
  几十字节的小图标若作为大量独立文件存放会产生大量对象元数据/文件句柄开销；
  拼成一个 blob 后固件只需一次拷贝进 PSRAM，再按 ui_icons_gen.h 索引表偏移取图。

为什么是 A8 而不是 binfont:
  * 图标必须能按 currentColor 着色（S1 §5.1「默认 currentColor；禁止多色图标」）。
    A8 只带 alpha，填充色完全交给 LVGL 的 image_recolor，天然满足单色着色。
  * 不需要把描边反算成字形轮廓。矢量定义在 docs/ui_specs/design/src/icon_kit.py，
    直接按目标像素栅格化即可，线宽 / 端点 / 安全区与设计示意完全同源。
  * 设备端不做任何缩放：按实际用到的像素档各出一张，避免缩放糊边。

线宽按 S1 §5.1：24du 画布、四周 2du 安全区、1.5du 描边、端点 round。
A8 行步进按 4 字节对齐。
"""

import argparse
import pathlib
import sys

from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "docs" / "ui_specs" / "design" / "src"))

import icon_kit  # noqa: E402

OUT_DIR = ROOT / "assets" / "ui" / "icons"
BLOB = OUT_DIR / "icons.bin"
HEADER = ROOT / "components" / "UI" / "ICON" / "ui_icons_gen.h"

SS = 8  # 超采样倍数，缩小后得到平滑边缘
STRIDE_ALIGN = 4

# 实际用到的像素档（themes/tokens.json）：16 状态栏 / 20 列表 / 24 侧键 / 28 主键 / 40 语音键 / 48 空态
SIZES = [16, 20, 24, 28, 40, 48]

# UiIconId -> icon_kit 图标名。C++ 侧按同样的名字取偏移，新增图标两边一起改。
ICONS = [
    "signal4", "signal3", "signal2", "signal1", "signal0",
    "wifi", "wifiOff", "bluetooth", "bluetoothOff",
    "batteryFull", "battery3", "battery2", "battery1", "batteryLow", "batteryCharging",
    "check", "info", "warning", "error",
    "mic", "micOff", "stop", "command",
    "emptyBox",
    "prev", "play", "pause", "next",
    "speaker", "lyric", "noLyrics", "quota",
    "clock", "retry", "close", "chevronRight", "more",
]

# 未激活部分（信号格 / 电量格）用较低 alpha 表达量级，不引入第二种颜色
ON = "#FFFFFF"
OFF = "#8C8C8C"


class AlphaCanvas:
    """把 icon_kit 的绘制映射到 alpha 通道：颜色灰度 -> 不透明度。

    icon_kit 只用到 line / poly / rrect / arc / circle 五个原语，
    这里按同样的签名实现，输出纯 alpha 图。
    """

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.img = Image.new("L", (w * SS, h * SS), 0)
        self.d = ImageDraw.Draw(self.img)

    @staticmethod
    def _alpha(color):
        if color is None:
            return None
        c = color.lstrip("#")
        if len(c) == 8:
            return int(c[6:8], 16)
        return int(c[0:2], 16)

    def _cap(self, x, y, width, color):
        """round 端点：线两端各补一个直径 = 线宽的圆"""
        r = width / 2.0
        self.d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS], fill=self._alpha(color))

    def line(self, x1, y1, x2, y2, color="#000000", width=1):
        self.d.line([x1 * SS, y1 * SS, x2 * SS, y2 * SS], fill=self._alpha(color),
                    width=max(1, int(round(width * SS))))
        self._cap(x1, y1, width, color)
        self._cap(x2, y2, width, color)

    def poly(self, pts, fill=None):
        self.d.polygon([(x * SS, y * SS) for x, y in pts], fill=self._alpha(fill))

    def rrect(self, x, y, w, h, r, fill=None, outline=None, width=1):
        r = min(r, w / 2.0, h / 2.0)
        box = [x * SS, y * SS, (x + w) * SS - 1, (y + h) * SS - 1]
        self.d.rounded_rectangle(box, radius=r * SS, fill=self._alpha(fill),
                                 outline=self._alpha(outline),
                                 width=max(1, int(round(width * SS))))

    def circle(self, cx, cy, r, fill=None, outline=None, width=1):
        box = [(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS]
        self.d.ellipse(box, fill=self._alpha(fill), outline=self._alpha(outline),
                       width=max(1, int(round(width * SS))))

    def arc(self, cx, cy, r, a0, a1, color="#000000", width=2):
        import math
        box = [(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS]
        self.d.arc(box, a0, a1, fill=self._alpha(color), width=max(1, int(round(width * SS))))
        for deg in (a0, a1):
            rad = math.radians(deg)
            self._cap(cx + r * math.cos(rad), cy + r * math.sin(rad), width, color)


def render(name, px):
    """按目标像素栅格化一个图标，返回 (alpha 字节, 行步进)"""
    cv = AlphaCanvas(px, px)
    # icon_kit 以 24du 归一化，s = 图标边长；画布中心即图标中心
    icon_kit.icon_glyph(cv, name, px / 2.0, px / 2.0, float(px), ON, off=OFF)
    img = cv.img.resize((px, px), Image.LANCZOS)

    stride = (px + STRIDE_ALIGN - 1) // STRIDE_ALIGN * STRIDE_ALIGN
    out = bytearray(stride * px)
    src = img.tobytes()
    for y in range(px):
        out[y * stride:y * stride + px] = src[y * px:(y + 1) * px]
    return bytes(out), stride


def generate():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    for stale in OUT_DIR.glob("*.a8"):
        stale.unlink()
    for stale in OUT_DIR.glob("manifest.json"):
        stale.unlink()

    blob = bytearray()
    # index[icon][size] = (offset, bytes, stride)
    index = []
    for name in ICONS:
        row = []
        for px in SIZES:
            data, stride = render(name, px)
            row.append((len(blob), len(data), stride))
            blob += data
        index.append(row)

    BLOB.write_bytes(bytes(blob))

    lines = [
        "/* 由 tools/gen_icons.py 生成，请勿手改。重新生成: python tools/gen_icons.py */",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace ui_icons {",
        "",
        f"inline constexpr int32_t kIconCount = {len(ICONS)};",
        f"inline constexpr int32_t kSizeCount = {len(SIZES)};",
        f"inline constexpr int32_t kStrideAlign = {STRIDE_ALIGN};",
        f"inline constexpr int32_t kBlobBytes = {len(blob)};",
        "",
        "inline constexpr int32_t kSizes[kSizeCount] = {" + ", ".join(str(s) for s in SIZES) + "};",
        "",
        "inline constexpr const char *const kNames[kIconCount] = {",
    ]
    for i in range(0, len(ICONS), 5):
        lines.append("    " + ", ".join(f'"{n}"' for n in ICONS[i:i + 5]) + ",")
    lines += [
        "};",
        "",
        "struct Entry {",
        "    uint32_t offset;",
        "    uint32_t bytes;",
        "    uint32_t stride;",
        "};",
        "",
        "/* index[图标][像素档] */",
        "inline constexpr Entry kIndex[kIconCount][kSizeCount] = {",
    ]
    for row in index:
        cells = ", ".join("{%d, %d, %d}" % c for c in row)
        lines.append("    {" + cells + "},")
    lines += [
        "};",
        "",
        "}  // namespace ui_icons",
        "",
    ]
    HEADER.write_text("\n".join(lines), encoding="utf-8", newline="\n")

    print(f"{len(ICONS)} 个图标 x {len(SIZES)} 档，icons.bin {len(blob)} 字节")
    print(f"索引表 -> {HEADER.relative_to(ROOT)}")


def check():
    if not BLOB.exists() or not HEADER.exists():
        print("缺产物，重新生成: python tools/gen_icons.py")
        return 1
    text = HEADER.read_text(encoding="utf-8")
    import re
    m = re.search(r"kBlobBytes = (\d+)", text)
    if m is None or int(m.group(1)) != BLOB.stat().st_size:
        print(f"icons.bin 与索引表不一致: bin {BLOB.stat().st_size} vs 索引 {m.group(1) if m else '?'}")
        return 1
    print(f"图标清单一致（{BLOB.stat().st_size} 字节）")
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="只校验，不写文件")
    args = ap.parse_args()
    if args.check:
        return check()
    generate()
    return 0


if __name__ == "__main__":
    sys.exit(main())
