#!/usr/bin/env python3
"""tokens.json -> components/UI/TOKENS/ui_tokens_gen.h

用法:
    python tools/gen_ui_tokens.py            # 重新生成头文件
    python tools/gen_ui_tokens.py --check    # 只校验已提交的头文件是否与 tokens.json 一致

生成物提交进仓库，构建期不依赖 Python。
"""

import argparse
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOKENS = ROOT / "themes" / "tokens.json"
HEADER = ROOT / "components" / "UI" / "TOKENS" / "ui_tokens_gen.h"


def ident(key: str) -> str:
    """'statusBar.portrait' -> 'StatusBarPortrait'"""
    return "".join(p[:1].upper() + p[1:] for p in re.split(r"[._]", key))


def argb(css_hex: str) -> int:
    """'#RRGGBB' / '#RRGGBBAA' -> 0xAARRGGBB"""
    s = css_hex.lstrip("#")
    if len(s) == 6:
        return 0xFF000000 | int(s, 16)
    if len(s) == 8:
        rgb, alpha = int(s[:6], 16), int(s[6:], 16)
        return (alpha << 24) | rgb
    raise ValueError(f"bad color: {css_hex}")


def enum_block(name: str, keys: list[str]) -> str:
    lines = [f"enum class {name} : uint8_t {{"]
    for k in keys:
        lines.append(f"    {ident(k)},")
    lines.append("    Count")
    lines.append("};")
    return "\n".join(lines)


def table_block(decl: str, values: list[str]) -> str:
    body = ",\n".join(f"    {v}" for v in values)
    return f"{decl} = {{\n{body}\n}};"


def flat_group(enum_name: str, table_name: str, data: dict) -> list[str]:
    """一组扁平的整数令牌 -> 枚举 + 数值表 + 名称表；数组值单独生成降档序列"""
    keys = list(data.keys())
    scalar_keys = [k for k in keys if not isinstance(data[k], list)]
    array_keys = [k for k in keys if isinstance(data[k], list)]
    out = [
        f"/* {enum_name} 令牌组：单位见令牌名（du / ms / 个） */",
        enum_block(enum_name, scalar_keys),
        "",
        table_block(
            f"inline constexpr int32_t {table_name}[static_cast<std::size_t>({enum_name}::Count)]",
            [str(data[k]) for k in scalar_keys],
        ),
        "",
        table_block(
            f"inline constexpr const char *{table_name}Name[static_cast<std::size_t>({enum_name}::Count)]",
            [f'"{k}"' for k in scalar_keys],
        ),
        "",
    ]
    for k in array_keys:
        body = ", ".join(str(v) for v in data[k])
        out.append(f"/* {k}：降档序列，页面按下标逐级取用 */")
        out.append(f"inline constexpr int32_t {table_name}{ident(k)}[] = {{{body}}};")
        out.append(f"inline constexpr std::size_t {table_name}{ident(k)}Count = {len(data[k])};")
        out.append("")
    return out


def generate(data: dict) -> str:
    out: list[str] = []
    add = out.append

    add("#pragma once")
    add("")
    add("/* 自动生成，请勿手改。来源 themes/tokens.json，生成脚本 tools/gen_tokens.py */")
    add("#include <cstddef>")
    add("#include <cstdint>")
    add("")
    add("namespace ui::tok {")
    add("")

    # ---- 缩放基准 ----
    scale = data["scale"]
    add("/* 缩放基准：du = min(W / refWidth, H / refHeight) */")
    add(f"inline constexpr int32_t kScaleRefWidth = {scale['refWidth']};")
    add(f"inline constexpr int32_t kScaleRefHeight = {scale['refHeight']};")
    add("")

    # ---- 颜色 ----
    colors = data["color"]
    keys = list(colors.keys())
    add("/* 颜色：0xAARRGGBB，light / dark 成对 */")
    add(enum_block("Color", keys))
    add("")
    add("struct ColorPair {")
    add("    uint32_t light;")
    add("    uint32_t dark;")
    add("};")
    add("")
    add(
        table_block(
            "inline constexpr ColorPair kColor[static_cast<std::size_t>(Color::Count)]",
            [f"{{0x{argb(colors[k]['light']):08X}, 0x{argb(colors[k]['dark']):08X}}}" for k in keys],
        )
    )
    add("")
    add(
        table_block(
            "inline constexpr const char *kColorName[static_cast<std::size_t>(Color::Count)]",
            [f'"{k}"' for k in keys],
        )
    )
    add("")

    # ---- 字号轨道 ----
    type_ = data["type"]
    levels = type_["levels"]
    add("/* 字号轨道：sizeDu 为逻辑单位，渲染像素由字号求解器按 du 换算 */")
    add(enum_block("Type", [lv["id"] for lv in levels]))
    add("")
    add("struct TypeLevel {")
    add("    uint8_t sizeDu;")
    add("    uint16_t weight;")
    add("    uint16_t lineHeightPermille;")
    add("};")
    add("")
    add(
        table_block(
            "inline constexpr TypeLevel kType[static_cast<std::size_t>(Type::Count)]",
            [f"{{{lv['size']}, {lv['weight']}, {lv['lineHeightPermille']}}}" for lv in levels],
        )
    )
    add("")
    add(
        table_block(
            "inline constexpr const char *kTypeId[static_cast<std::size_t>(Type::Count)]",
            [f'"{lv["id"]}"' for lv in levels],
        )
    )
    add("")
    add(f"inline constexpr int32_t kTypeMinRenderPx = {type_['minRenderPx']};")
    add(f"inline constexpr int32_t kTypeMinLevelDeltaPx = {type_['minLevelDeltaPx']};")
    add(f"inline constexpr int32_t kTypeMergeBelowFloor = {type_['mergeBelowFloor']};")
    add(f"inline constexpr int32_t kTypeLabelLetterSpacingX10 = {type_['labelLetterSpacingX10']};")
    add(f"inline constexpr int32_t kTypeLabelLetterSpacingMaxPx = {type_['labelLetterSpacingMaxPx']};")
    add(f"inline constexpr int32_t kTypePillHeightFactorPermille = {type_['pillHeightFactorPermille']};")
    add(f"inline constexpr int32_t kTypePillMinHeight = {type_['pillMinHeight']};")
    add("")

    # ---- 图标 ----
    icon = data["icon"]
    add("/* 图标：24du 画布，线性，线宽 1.5du（低密度屏最小 1px） */")
    add("struct IconSpec {")
    add("    uint8_t canvas;")
    add("    uint8_t safeInset;")
    add("    uint8_t strokeWidthX10;")
    add("    uint8_t minStrokePx;")
    add("    uint8_t sizes[3];")
    add("};")
    add(
        "inline constexpr IconSpec kIcon = "
        f"{{{icon['canvas']}, {icon['safeInset']}, {icon['strokeWidthX10']}, "
        f"{icon['minStrokePx']}, {{{', '.join(str(s) for s in icon['sizes'])}}}}};"
    )
    add("")

    # ---- 材质 ----
    mat = data["material"]
    shadow_keys = [k for k in mat if k.startswith("shadow.")]
    add("/* 材质：深色模式投影不生效，改由 line.hairline 分层 */")
    add(enum_block("Shadow", shadow_keys))
    add("")
    add("struct ShadowSpec {")
    add("    int16_t x;")
    add("    int16_t y;")
    add("    uint16_t blur;")
    add("    uint16_t opacityPermille;")
    add("};")
    add("")
    add(
        table_block(
            "inline constexpr ShadowSpec kShadow[static_cast<std::size_t>(Shadow::Count)]",
            [
                f"{{{mat[k]['x']}, {mat[k]['y']}, {mat[k]['blur']}, {mat[k]['opacityPermille']}}}"
                for k in shadow_keys
            ],
        )
    )
    add("")
    add(f"inline constexpr int32_t kFrostedBlur = {mat['frostedBlur']};")
    add(f"inline constexpr int32_t kFrostedOpacityMinPermille = {mat['frostedOpacityMinPermille']};")
    add(f"inline constexpr int32_t kFrostedOpacityMaxPermille = {mat['frostedOpacityMaxPermille']};")
    add(f"inline constexpr int32_t kHairlineWeightX10 = {mat['hairlineWeightX10']};")
    add("")

    # ---- 动效 ----
    motion = data["motion"]
    mkeys = list(motion.keys())
    add("/* 动效：时长只有这五个取值 + 三个循环周期，新时长必须先加令牌 */")
    add(enum_block("Motion", mkeys))
    add("")
    add(
        table_block(
            "inline constexpr int32_t kMotion[static_cast<std::size_t>(Motion::Count)]",
            [str(motion[k]) for k in mkeys],
        )
    )
    add("")
    add(
        table_block(
            "inline constexpr const char *kMotionName[static_cast<std::size_t>(Motion::Count)]",
            [f'"{k}"' for k in mkeys],
        )
    )
    add("")

    # ---- 尺寸 ----
    size = data["size"]
    skeys = list(size.keys())
    scalar_keys = [k for k in skeys if not isinstance(size[k], list)]
    array_keys = [k for k in skeys if isinstance(size[k], list)]
    add("/* 尺寸：单位 du，渲染时由 BOARD 层换算成物理像素 */")
    add(enum_block("Size", scalar_keys))
    add("")
    add(
        table_block(
            "inline constexpr int32_t kSize[static_cast<std::size_t>(Size::Count)]",
            [str(size[k]) for k in scalar_keys],
        )
    )
    add("")
    add(
        table_block(
            "inline constexpr const char *kSizeName[static_cast<std::size_t>(Size::Count)]",
            [f'"{k}"' for k in scalar_keys],
        )
    )
    add("")
    for k in array_keys:
        body = ", ".join(str(v) for v in size[k])
        add(f"/* {k}：降档序列，页面按下标逐级取用 */")
        add(f"inline constexpr int32_t kSize{ident(k)}[] = {{{body}}};")
        add(f"inline constexpr std::size_t kSize{ident(k)}Count = {len(size[k])};")
        add("")

    # ---- 阈值 ----
    thr = data["threshold"]
    tkeys = list(thr.keys())
    add("/* 阈值：单位见令牌名（du / ms / deg / permille） */")
    add(enum_block("Threshold", tkeys))
    add("")
    add(
        table_block(
            "inline constexpr int32_t kThreshold[static_cast<std::size_t>(Threshold::Count)]",
            [str(thr[k]) for k in tkeys],
        )
    )
    add("")
    add(
        table_block(
            "inline constexpr const char *kThresholdName[static_cast<std::size_t>(Threshold::Count)]",
            [f'"{k}"' for k in tkeys],
        )
    )
    add("")

    # ---- 填充阶梯 ----
    ladder = data["fillLadder"]
    add("/* 信息区填充阶梯：按信息区高度给出 fill_level */")
    add("struct LadderBand {")
    add("    uint8_t level;")
    add("    int32_t min;")
    add("    int32_t max;")
    add("};")
    add("")
    add(
        table_block(
            "inline constexpr LadderBand kFillLadder[]",
            [f"{{{b['level']}, {b['min']}, {b['max']}}}" for b in ladder],
        )
    )
    add("")
    add(f"inline constexpr std::size_t kFillLadderCount = {len(ladder)};")
    add("")

    # ---- 页面令牌 ----
    out.extend(flat_group("Workbench", "kWorkbench", data["page"]["workbench"]))
    out.extend(flat_group("Playing", "kPlaying", data["page"]["playing"]))
    add("}  // namespace ui::tok")
    add("")
    add("/* 全局别名：组件与业务代码统一写 tok::Xxx */")
    add("namespace tok = ui::tok;")
    add("")

    return "\n".join(out)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="只校验，不写文件")
    args = parser.parse_args()

    data = json.loads(TOKENS.read_text(encoding="utf-8"))
    text = generate(data)

    if args.check:
        if not HEADER.exists():
            print(f"missing: {HEADER}")
            return 1
        if HEADER.read_text(encoding="utf-8") != text:
            print(f"out of date: {HEADER} (run tools/gen_tokens.py)")
            return 1
        print("tokens header is up to date")
        return 0

    HEADER.parent.mkdir(parents=True, exist_ok=True)
    HEADER.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {HEADER.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
