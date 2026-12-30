#!/usr/bin/env python3
"""【仅旧版 VOICE_AGENT 模块使用】从 Noto Sans SC 可变字体生成 LVGL binfont。

注意：当前主运行流程是 lcd_lvgl() -> ui_app_init()，使用的是 tools/gen_ui_fonts.py 生成的
assets/ui/fonts/uia_*.bin；本脚本只给保留的旧版 main/APP/VOICE_AGENT 字体模块服务，扫描目录也限定在 VOICE_AGENT。

用法:
    python tools/gen_fonts.py --source C:/Windows/Fonts/NotoSansSC-VF.ttf

产物:
    assets/fonts/ui_*.bin   （提交进仓库，CMake 内嵌到 Flash）
    main/APP/VOICE_AGENT/fonts_gen.h

字符集:
    UI 档 = ASCII + 中文标点 + 源码字符串字面量中的非 ASCII 字
    常用档 = UI 档 + GB2312 全部汉字与符号（给动态 Agent 摘要用）
"""
import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT_DIR = ROOT / "assets" / "fonts"
HEADER = ROOT / "main" / "APP" / "VOICE_AGENT" / "fonts_gen.h"
SCAN_DIR = ROOT / "main" / "APP" / "VOICE_AGENT"

LV_FONT_CONV = "lv_font_conv@1.5.3"
BPP = 4
ASCII_RANGE = "0x20-0x7E"
BASE_PUNCT = "，。、；：？！“”‘’（）《》【】…—·～％＋－×÷°￥「」"

# (name, px, weight, use_full_gb2312)
TARGETS = [
    ("ui_12_400_full", 12, 400, True),
    ("ui_12_500", 12, 500, False),
    ("ui_14_500", 14, 500, False),
    ("ui_14_600", 14, 600, False),
    ("ui_16_600", 16, 600, False),
    ("ui_22_600", 22, 600, False),
]

STRING_LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def scan_ui_chars() -> set[str]:
    chars = set(BASE_PUNCT)
    for path in sorted(SCAN_DIR.glob("*")):
        if path.suffix not in {".c", ".cpp", ".h", ".hpp"}:
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        for group in STRING_LITERAL.findall(text):
            for ch in group:
                if ord(ch) > 0x7F:
                    chars.add(ch)
    return chars


def gb2312_chars() -> set[str]:
    chars = set()
    # 符号区 + 一级/二级汉字
    for hi in list(range(0xA1, 0xA4)) + list(range(0xB0, 0xF8)):
        for lo in range(0xA1, 0xFF):
            try:
                chars.add(bytes([hi, lo]).decode("gb2312"))
            except UnicodeDecodeError:
                pass
    return chars


def freeze_weight(source: pathlib.Path, weight: int, dest: pathlib.Path) -> None:
    from fontTools.ttLib import TTFont
    from fontTools.varLib import instancer

    font = TTFont(str(source))
    axes = {a.axisTag: a.defaultValue for a in font["fvar"].axes}
    axes["wght"] = weight
    instancer.instantiateVariableFont(font, axes, inplace=True)
    font.save(str(dest))


def find_font_conv_js() -> pathlib.Path | None:
    local = os.environ.get("LOCALAPPDATA")
    roots = []
    if local:
        roots.append(pathlib.Path(local) / "npm-cache" / "_npx")
    for root in roots:
        if root.exists():
            for p in root.glob("**/node_modules/lv_font_conv/lv_font_conv.js"):
                return p
    return None


def ensure_font_conv_js() -> pathlib.Path:
    js = find_font_conv_js()
    if js is not None:
        return js
    npx = shutil.which("npx")
    if npx is None:
        raise SystemExit("找不到 npx 或 lv_font_conv，请安装 Node.js")
    subprocess.run(["cmd.exe", "/c", npx, "--yes", LV_FONT_CONV, "--version"],
                   check=True, stdout=subprocess.DEVNULL)
    js = find_font_conv_js()
    if js is None:
        raise SystemExit("未找到缓存的 lv_font_conv.js")
    return js


def run_lv_font_conv(js: pathlib.Path, font: pathlib.Path, px: int, symbols: str, out: pathlib.Path) -> None:
    node = shutil.which("node")
    if node is None:
        raise SystemExit("找不到 node，请安装 Node.js")
    cmd = [
        node, str(js),
        "--font", str(font),
        "--size", str(px),
        "--bpp", str(BPP),
        "--format", "bin",
        "--range", ASCII_RANGE,
        "--symbols", symbols,
        "--no-kerning",
        "-o", str(out),
    ]
    subprocess.run(cmd, check=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=pathlib.Path, required=True, help="NotoSansSC-VF.ttf 路径")
    args = parser.parse_args()
    source = args.source
    if not source.exists():
        raise SystemExit(f"源字体不存在: {source}")

    ui_chars = scan_ui_chars()
    full_chars = ui_chars | gb2312_chars()
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    js = ensure_font_conv_js()
    total = 0
    with tempfile.TemporaryDirectory() as tmp:
        tmpdir = pathlib.Path(tmp)
        frozen_by_weight: dict[int, pathlib.Path] = {}
        for name, px, weight, use_full in TARGETS:
            if weight not in frozen_by_weight:
                frozen = tmpdir / f"noto_{weight}.ttf"
                freeze_weight(source, weight, frozen)
                frozen_by_weight[weight] = frozen
            chars = full_chars if use_full else ui_chars
            symbols = "".join(sorted(ch for ch in chars if ord(ch) > 0x7F))
            out = OUT_DIR / f"{name}.bin"
            print(f"gen {name}.bin ({px}px/{weight}, {len(symbols) + 95} chars)...", flush=True)
            run_lv_font_conv(js, frozen_by_weight[weight], px, symbols, out)
            size = out.stat().st_size
            total += size
            print(f"  {size} bytes", flush=True)

    lines = [
        "/* 由 tools/gen_fonts.py 生成，请勿手改。 */",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace agent_fonts_data {",
        "",
        "struct Entry {",
        "    const char *name;",
        "    const uint8_t *start;",
        "    const uint8_t *end;",
        "};",
        "",
    ]
    for name, _, _, _ in TARGETS:
        lines.append(f'extern "C" const uint8_t _binary_{name}_bin_start[];')
        lines.append(f'extern "C" const uint8_t _binary_{name}_bin_end[];')
    lines.append("")
    lines.append("inline const Entry kEntries[] = {")
    for name, _, _, _ in TARGETS:
        lines.append(f'    {{"{name}", _binary_{name}_bin_start, _binary_{name}_bin_end}},')
    lines.append("};")
    lines.append("inline constexpr size_t kCount = sizeof(kEntries) / sizeof(kEntries[0]);")
    lines.append("")
    lines.append("} // namespace agent_fonts_data")
    lines.append("")
    HEADER.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"done: ui chars {len(ui_chars)}, common chars {len(full_chars)}, total {total} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
