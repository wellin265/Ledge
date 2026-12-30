#!/usr/bin/env python3
"""为 S31 172x640（du ≈ 0.656，s_px 求解结果 22/16/14/12/12/12）生成 UI_APP 使用的内嵌 binfont。

用法（默认使用随仓库分发的 OFL 可变字体 assets/fonts/NotoSansSC-VF.ttf）:
    python tools/gen_ui_fonts.py
    python tools/gen_ui_fonts.py --source /path/to/NotoSansSC-VF.ttf
    python tools/gen_ui_fonts.py --check

依赖: Python fontTools（pip install fonttools）、Node.js/npx（脚本通过 npx 调 lv_font_conv@1.5.3，默认走 npmmirror）。

产物:
    assets/ui/fonts/uia_<px>_<weight>.bin + manifest.json
    构建期由 components/UI/CMakeLists.txt 通过 target_add_binary_data 内嵌进固件，
    链接符号在 components/UI/FONT/ui_embedded.cpp 中登记。

内嵌字号与字重组合（与 UiFont::init 预加载的字重组合去重后一一对应）:
    s_px = [22, 16, 14, 12, 12, 12]，去重后的 4 个像素尺寸（22/16/14/12）各配 400/500/600 三种字重，共 12 组。
    TARGETS、components/UI/CMakeLists.txt 的 ui_font_files 与 ui_embedded.cpp 的 kFonts 必须三方一致，
    脚本在生成后与 --check 时都会自动校验三方一致性。
"""
import argparse
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT_DIR = ROOT / "assets" / "ui" / "fonts"
MANIFEST = OUT_DIR / "manifest.json"
DEFAULT_SOURCE = ROOT / "assets" / "fonts" / "NotoSansSC-VF.ttf"
CMAKE_FILE = ROOT / "components" / "UI" / "CMakeLists.txt"
EMBEDDED_CPP = ROOT / "components" / "UI" / "FONT" / "ui_embedded.cpp"
SCAN_DIRS = ["main/APP/UI_APP", "components/UI"]
SCAN_FILES = ["themes/tokens.json"]
SCAN_SUFFIXES = {".c", ".cpp", ".h", ".hpp"}

LV_FONT_CONV = "lv_font_conv@1.5.3"
BPP = 4
ASCII_RANGE = "0x20-0x7E"
BASE_PUNCT = "，。、；：？！“”‘’（）《》【】…—·～％＋－×÷°￥「」"

# (px, weight, full_gb2312) —— 12/14 Regular 带 GB2312 一级常用字，供动态文案使用；其余档内嵌 UI 文案所需字符
TARGETS = [
    (12, 400, True),
    (12, 500, False),
    (12, 600, False),
    (14, 400, True),
    (14, 500, False),
    (14, 600, False),
    (16, 400, False),
    (16, 500, False),
    (16, 600, False),
    (22, 400, False),
    (22, 500, False),
    (22, 600, False),
]

STRING_LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def scan_paths():
    paths = []
    for name in SCAN_DIRS:
        base = ROOT / name
        if base.exists():
            paths += [p for p in base.rglob("*") if p.suffix in SCAN_SUFFIXES]
    paths += [ROOT / name for name in SCAN_FILES if (ROOT / name).exists()]
    return paths


def scan_chars() -> set[str]:
    chars = set(BASE_PUNCT)
    for path in scan_paths():
        text = path.read_text(encoding="utf-8", errors="ignore")
        if path.suffix == ".json":
            found = [ch for ch in text if ord(ch) > 0x7F]
        else:
            found = [ch for group in STRING_LITERAL.findall(text) for ch in group if ord(ch) > 0x7F]
        chars.update(found)
    return chars


def common_chars() -> set[str]:
    chars = set()
    for hi in list(range(0xB0, 0xD8)) + list(range(0xA1, 0xA4)):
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


def run_lv_font_conv(font: pathlib.Path, px: int, symbols: str, out: pathlib.Path) -> None:
    npx = shutil.which("npx")
    if npx is None:
        raise SystemExit("找不到 npx，请先安装 Node.js")
    cmd = [
        npx, "--yes", "--registry=https://registry.npmmirror.com", LV_FONT_CONV,
        "--font", str(font),
        "--size", str(px),
        "--bpp", str(BPP),
        "--format", "bin",
        "--range", ASCII_RANGE,
        "--symbols", symbols,
        "--no-kerning",
        "-o", str(out),
    ]
    if os.name == "nt":
        cmd = ["cmd.exe", "/c"] + cmd
    subprocess.run(cmd, check=True)


def generate(source: pathlib.Path) -> None:
    if not source.exists():
        raise SystemExit(f"源字体不存在: {source}")

    ui_chars = scan_chars()
    full_chars = ui_chars | common_chars()
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    expected = {f"uia_{px}_{weight}.bin" for px, weight, _ in TARGETS}
    for stale in OUT_DIR.glob("uia_*.bin"):
        if stale.name not in expected:
            stale.unlink()

    with tempfile.TemporaryDirectory() as tmp:
        tmpdir = pathlib.Path(tmp)
        frozen_by_weight = {}
        for px, weight, is_full in TARGETS:
            if weight not in frozen_by_weight:
                frozen = tmpdir / f"noto_{weight}.ttf"
                freeze_weight(source, weight, frozen)
                frozen_by_weight[weight] = frozen
            chars = full_chars if is_full else ui_chars
            out = OUT_DIR / f"uia_{px}_{weight}.bin"
            run_lv_font_conv(frozen_by_weight[weight], px, "".join(sorted(chars)), out)
            print(f"  {out.name}  {out.stat().st_size} 字节  {len(chars)} 字", flush=True)

    total = sum(p.stat().st_size for p in OUT_DIR.glob("uia_*.bin"))
    manifest = {
        "source": source.name,
        "targets": [f"{px}_{weight}" for px, weight, _ in TARGETS],
        "bpp": BPP,
        "chars": "".join(sorted(ui_chars)),
        "commonChars": "".join(sorted(full_chars)),
        "fullSet": sorted(f"{px}_{weight}" for px, weight, is_full in TARGETS if is_full),
        "bytes": total,
    }
    MANIFEST.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"界面档 {len(ui_chars)} 字，常用档 {len(full_chars)} 字，{len(TARGETS)} 个组合，合计 {total} 字节")
    sync_error = check_sync()
    if sync_error:
        raise SystemExit(sync_error)


def check_sync() -> str:
    """校验 TARGETS、CMake ui_font_files 与 ui_embedded.cpp 的 kFonts 三方一致；不一致时返回错误信息。"""
    expected = {f"uia_{px}_{weight}.bin" for px, weight, _ in TARGETS}
    cmake_text = CMAKE_FILE.read_text(encoding="utf-8")
    cmake_set = {m.group(0) for m in re.finditer(r"uia_\d+_\d+\.bin", cmake_text)}
    cpp_text = EMBEDDED_CPP.read_text(encoding="utf-8")
    cpp_set = {f"uia_{m.group(1)}_{m.group(2)}.bin" for m in re.finditer(r"UI_FONT_ENTRY\(\s*(\d+)\s*,\s*(\d+)\s*\)", cpp_text)}
    if expected != cmake_set or expected != cpp_set:
        return (f"字体配置三方不一致！\n  TARGETS: {sorted(expected)}\n"
                f"  CMake:   {sorted(cmake_set)}\n  ui_embedded.cpp: {sorted(cpp_set)}")
    for name in sorted(expected):
        stem = name[:-4]  # 去掉 .bin 扩展名，target_add_binary_data 符号仍含 _bin：_binary_<stem>_bin_start
        for suffix in ("start", "end"):
            sym = f"_binary_{stem}_bin_{suffix}"
            if f"extern const uint8_t {sym}[];" not in cpp_text:
                return f"ui_embedded.cpp 缺少链接符号声明: {sym}"
    for name in sorted(expected):
        if not (OUT_DIR / name).is_file():
            return f"missing: {OUT_DIR.name}/{name}（请运行 python tools/gen_ui_fonts.py）"
    return ""


def check() -> int:
    sync_error = check_sync()
    if sync_error:
        print(sync_error)
        return 1
    if not MANIFEST.exists():
        print("missing: assets/ui/fonts/manifest.json")
        return 1
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    have = set(manifest["chars"])
    missing = sorted(scan_chars() - have)
    if missing:
        print(f"源码里有 {len(missing)} 个字符不在字体里: {''.join(missing)}")
        return 1
    for t in manifest.get("targets", []):
        path = OUT_DIR / f"uia_{t}.bin"
        if not path.exists():
            print(f"missing: {path.relative_to(ROOT)}")
            return 1
    print(f"字体清单与源码一致（界面档 {len(have)} 字，{len(manifest.get('targets', []))} 个 binfont）")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=pathlib.Path, default=DEFAULT_SOURCE,
                        help="Noto Sans SC 可变字体路径（默认随仓 assets/fonts/NotoSansSC-VF.ttf）")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if args.check:
        return check()
    generate(args.source)
    return 0


if __name__ == "__main__":
    sys.exit(main())
