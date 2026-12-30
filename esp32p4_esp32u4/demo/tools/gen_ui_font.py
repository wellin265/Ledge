#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
生成 BOARD_UI 使用的 1bpp 点阵字库（无需 LVGL）：
  font_16: ASCII 8x16 (Noto Sans SC, wght=600) + GB2312 一二级汉字 16x16 (Noto Sans SC, wght=500) + 常用标点
  font_24: ASCII 12x24 (Noto Sans SC, wght=600) + UI 标题常用汉字 24x24 (Noto Sans SC, wght=600)

默认使用随仓库分发的 OFL 开源可变字体 tools/fonts/NotoSansSC-VF.ttf（许可证见同目录 LICENSE-NotoSansSC.txt），
不依赖 SimHei / Consolas 等商业字体，也不依赖 Windows 系统字体目录。
运行（需安装 Pillow：python -m pip install Pillow）：
  python tools/gen_ui_font.py
  python tools/gen_ui_font.py --font /path/to/NotoSansSC-VF.ttf
"""
import argparse
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "main", "APP", "BOARD_UI")
DEFAULT_FONT = os.path.join(ROOT, "tools", "fonts", "NotoSansSC-VF.ttf")

EXTRA_ZH = "·℃×—，。：；！？（）【】、％"
FONT24_ZH = "电源网络音频存储按键状态面板控制台亮度屏检模式返回仪表盘切换耳机音量静音试听麦克风容量信号正常未就绪音乐播放器"


def gb2312_chars():
    chars = []
    for hi in range(0xB0, 0xF8):
        for lo in range(0xA1, 0xFF):
            try:
                ch = bytes([hi, lo]).decode("gb2312")
            except UnicodeDecodeError:
                continue
            chars.append(ch)
    return chars


def render_bitmap(font, ch, w, h):
    img = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(img)
    bbox = font.getbbox(ch)
    bw = bbox[2] - bbox[0]
    bh = bbox[3] - bbox[1]
    x = (w - bw) // 2 - bbox[0]
    y = (h - bh) // 2 - bbox[1]
    d.text((x, y), ch, font=font, fill=255)
    bpr = (w + 7) // 8
    out = bytearray(bpr * h)
    px = img.load()
    for yy in range(h):
        for xx in range(w):
            if px[xx, yy] >= 120:
                out[yy * bpr + xx // 8] |= 1 << (7 - (xx % 8))
    return bytes(out)


def load_font(font_path, size, weight):
    f = ImageFont.truetype(font_path, size)
    # 可变字体（NotoSansSC-VF 默认轴值为 100，必须显式设定字重，否则 1bpp 笔画过细）
    try:
        f.set_variation_by_axes([weight])
    except (AttributeError, OSError):
        pass  # 静态字库没有可变轴时忽略
    return f


def ascii_font_table(font_path, size, weight, w, h):
    f = load_font(font_path, size, weight)
    data = bytearray()
    for code in range(32, 127):
        data += render_bitmap(f, chr(code), w, h)
    return bytes(data)


def zh_font_table(zh_path, size, weight, w, h, chars):
    f = load_font(zh_path, size, weight)
    codes = sorted(set(ord(c) for c in chars if ord(c) > 127))
    codes_arr = []
    data = bytearray()
    for code in codes:
        ch = chr(code)
        # 过滤掉渲染完全空白的字符（保留空格类）
        bitmap = render_bitmap(f, ch, w, h)
        if not any(bitmap) and ch not in (" ",):
            continue
        codes_arr.append(code)
        data += bitmap
    return codes_arr, bytes(data)


def emit_array_c(f, ctype, name, data, per_line=16):
    f.write(f"static const {ctype} {name}[{len(data)}] = {{\n")
    for i in range(0, len(data), per_line):
        chunk = data[i:i + per_line]
        f.write("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",\n")
    f.write("};\n\n")


def main():
    parser = argparse.ArgumentParser(description="生成 BOARD_UI 1bpp 点阵字库（默认使用随仓 Noto Sans SC OFL 字体）")
    parser.add_argument("--font", default=DEFAULT_FONT, help=f"字体文件路径（默认 {DEFAULT_FONT}）")
    args = parser.parse_args()
    if not os.path.isfile(args.font):
        raise SystemExit(f"找不到字体文件: {args.font}")

    os.makedirs(OUT_DIR, exist_ok=True)
    chars16 = gb2312_chars() + list(EXTRA_ZH)
    codes16, zh16_bits = zh_font_table(args.font, 16, 500, 16, 16, chars16)
    ascii16_bits = ascii_font_table(args.font, 14, 600, 8, 16)
    bpr16 = (16 + 7) // 8

    codes24, zh24_bits = zh_font_table(args.font, 23, 600, 24, 24, list(FONT24_ZH))
    ascii24_bits = ascii_font_table(args.font, 20, 600, 12, 24)
    bpr24 = (24 + 7) // 8

    h_path = os.path.join(OUT_DIR, "ui_font_data.h")
    with open(h_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("""#pragma once

#include <cstdint>

/* 1bpp 位图字体：ASCII 固定半角宽度，汉字固定全角宽度；汉字码点按 Unicode 升序排列供二分查找 */
struct UiFont {
    uint8_t ascii_w;
    uint8_t zh_w;
    uint8_t height;
    uint8_t bytes_per_row_zh;
    const uint8_t *ascii_bits;   /* 95 个字形，对应 ASCII 32..126 */
    uint16_t zh_count;
    const uint16_t *zh_codes;
    const uint8_t *zh_bits;
};

extern const UiFont g_font_16;
extern const UiFont g_font_24;
""")

    cpp_path = os.path.join(OUT_DIR, "ui_font_data.cpp")
    with open(cpp_path, "w", encoding="utf-8", newline="\n") as f:
        f.write('/* 由 tools/gen_ui_font.py 自动生成（字体：Noto Sans SC，SIL OFL 1.1），请勿手改 */\n#include "ui_font_data.h"\n\n')
        emit_array_c(f, "uint8_t", "s_ascii16", ascii16_bits)
        emit_array_c(f, "uint16_t", "s_zh16_codes", codes16, per_line=16)
        emit_array_c(f, "uint8_t", "s_zh16_bits", zh16_bits)
        emit_array_c(f, "uint8_t", "s_ascii24", ascii24_bits)
        emit_array_c(f, "uint16_t", "s_zh24_codes", codes24, per_line=16)
        emit_array_c(f, "uint8_t", "s_zh24_bits", zh24_bits)
        f.write(f"""const UiFont g_font_16 = {{
    8, 16, 16, {bpr16}, s_ascii16, {len(codes16)}, s_zh16_codes, s_zh16_bits
}};

const UiFont g_font_24 = {{
    12, 24, 24, {bpr24}, s_ascii24, {len(codes24)}, s_zh24_codes, s_zh24_bits
}};
""")
    print(f"OK: font16 zh={len(codes16)} ({len(zh16_bits)//1024} KiB), "
          f"font24 zh={len(codes24)} ({len(zh24_bits)//1024} KiB)")


if __name__ == "__main__":
    main()
