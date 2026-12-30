#!/usr/bin/env python3
"""S9 静态走查（lint）：把 docs/09 §3 的规则变成可执行的检查。

用法:
    python tools/lint_ui.py            # 检查，违规时退出码 1
    python tools/lint_ui.py --verbose  # 打印每条规则的命中数

范围约定:
  * 页面层 = main/APP/UI_APP/**            —— 「页面不得……」类规则只管这里
  * 框架层 = components/UI/**              —— 令牌与图标的唯一实现处，天然豁免

人工核对项（不在本脚本内，见 docs/09 §3）:
  L04 数字 tabular / L07 阴影 / L08 信息区留白 / L10 行数 / L11 命中区 / L13 首帧反馈
"""

import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PAGE_DIR = ROOT / "main" / "APP" / "UI_APP"
UI_DIR = ROOT / "components" / "UI"
SUFFIXES = {".c", ".cpp", ".h", ".hpp"}

RULES = []

# docs/09 §5.1：页面堆预算 = 工作台 96 KB + 正在播放 64 KB（巡检页是测试页，不计入）
PRODUCT_HEAP_BUDGET_BYTES = 160 * 1024


def _parse_bytes(expr: str):
    """把 `96U * 1024U` / `65536` 这类写法静态求值成字节数；认不出来返回 None"""
    expr = expr.strip()
    m = re.match(r"^(\d+)[uU]?\s*\*\s*(\d+)[uU]?$", expr)
    if m:
        return int(m.group(1)) * int(m.group(2))
    m = re.match(r"^(\d+)[uU]?$", expr)
    if m:
        return int(m.group(1))
    return None


def rule(code, title):
    def deco(fn):
        RULES.append((code, title, fn))
        return fn
    return deco


def page_files():
    for p in sorted(PAGE_DIR.rglob("*")):
        if p.suffix in SUFFIXES:
            yield p


def ui_files():
    for p in sorted(UI_DIR.rglob("*")):
        if p.suffix in SUFFIXES:
            yield p


def strip_comments(text):
    """去掉 // 与 /* */ 注释，避免注释里的示例被当成违规"""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def rel(p):
    return str(p.relative_to(ROOT)).replace("\\", "/")


# ---------------------------------------------------------------- L01
@rule("L01", "颜色必须取自令牌，禁止字面量")
def l01():
    hits = []
    # 6 / 8 位十六进制颜色字面量
    pat = re.compile(r"(?<![\w#])#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?\b")
    # LVGL 颜色字面量：lv_color_hex(0x...) / lv_color_white() / lv_color_black() / lv_palette_main(...)
    # 注意 lv_color_hex(<表达式>) 合法（交叉淡入用令牌算出的 ARGB），只拦 0x 字面量
    lvgl_lit = re.compile(r"lv_color_hex\s*\(\s*0[xX][0-9A-Fa-f]+|lv_color_(?:white|black)\s*\(\s*\)|lv_palette_main\s*\(")
    for p in page_files():
        for i, line in enumerate(strip_comments(p.read_text(encoding="utf-8", errors="ignore")).splitlines(), 1):
            if pat.search(line) or lvgl_lit.search(line):
                hits.append(f"{rel(p)}:{i}: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L02
@rule("L02", "字号必须取自字号轨道，禁止自定义 px")
def l02():
    hits = []
    # 页面不得直接指定字体像素；只能经 tok::Type / UiFont::get。
    # 直接引用内置字体（&lv_font_xxx）等于绕开字号轨道，同样要拦。
    bad = re.compile(r"UiFont::nearest\s*\(|&lv_font_\w+")
    for p in page_files():
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if bad.search(line):
                hits.append(f"{rel(p)}:{i}: 页面不得按像素取字体或直接引用内置字体: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L03
@rule("L03", "字重只有 400 / 500 / 600，禁止合成加粗")
def l03():
    hits = []
    # LVGL 没有「合成加粗」样式开关，静态能抓到的是两类：
    #   1. 用了轨道之外的 UiWeight 枚举值；
    #   2. 直接改字体对象的 style 位（等价于伪造字重）。
    bad_weight = re.compile(r"UiWeight::(?!Regular|Medium|SemiBold)\w+")
    bad_style = re.compile(r"->style\s*\|=")
    for p in list(page_files()) + list(ui_files()):
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if bad_weight.search(line) or bad_style.search(line):
                hits.append(f"{rel(p)}:{i}: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L05
@rule("L05", "间距取自令牌，禁止自由数值")
def l05():
    hits = []
    # ui::size / ui::gap / wbDu / plDu / szDu 等换算函数只接受令牌枚举，
    # 直接传数字即违规
    pat = re.compile(r"\b(?:ui::size|ui::gap|wbDu|plDu|szDu)\s*\(\s*(\d+)\s*\)")
    # 另一类更常见的漏检：绕开换算函数，直接把**非零**数字交给像素换算 / 内边距 / 定位。
    # 0 不算间距（pad_all(x, 0) 是「去掉内边距」、set_pos(x, 0, y) 是「贴左锚点」），不拦。
    px_lit = re.compile(r"UiBoard::px\s*\(\s*[1-9]\d*\s*\)|(?:wbPx|plPx|szPx)\s*\(\s*[1-9]\d*\s*\)")
    pad_lit = re.compile(r"lv_obj_set_style_pad_\w+\s*\([^,]+,\s*[1-9]\d*\s*,")
    pos_x_lit = re.compile(r"lv_obj_set_(?:pos|x|y)\s*\([^,]+,\s*-?[1-9]\d*\s*(?:,|\))")
    pos_y_lit = re.compile(r"lv_obj_set_pos\s*\([^,]+,\s*[^,]+,\s*-?[1-9]\d*\s*\)")
    for p in page_files():
        # 巡检页按设计要画任意尺寸的样本（样本本身就是「把令牌画出来」），不适用本规则
        if p.name == "page_probe.cpp":
            continue
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            m = pat.search(line)
            if m:
                hits.append(f"{rel(p)}:{i}: 间距必须传令牌而非数字 {m.group(1)}: {line.strip()}")
                continue
            for rx, why in (
                (px_lit, "像素换算必须传令牌"),
                (pad_lit, "内边距必须取令牌"),
                (pos_x_lit, "定位必须取令牌"),
                (pos_y_lit, "定位必须取令牌"),
            ):
                if rx.search(line):
                    hits.append(f"{rel(p)}:{i}: {why}: {line.strip()}")
                    break
    return hits


# ---------------------------------------------------------------- L06
@rule("L06", "圆角取自 radius.card / control / skeleton / pill")
def l06():
    hits = []
    pat = re.compile(r"lv_obj_set_style_radius\s*\([^,]+,\s*(\d+)\s*,")
    for p in page_files():
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            m = pat.search(line)
            if m:
                hits.append(f"{rel(p)}:{i}: 圆角必须取令牌: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L09
@rule("L09", "截断一律省略号，禁止半字裁切")
def l09():
    hits = []
    # 只允许 DOTS / WRAP（歌词按规范换行）；CLIP / SCROLL 会造成半字裁切
    bad = re.compile(r"LV_LABEL_LONG_MODE_(CLIP|SCROLL|SCROLL_CIRCULAR)\b")
    for p in list(page_files()) + list(ui_files()):
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if bad.search(line):
                hits.append(f"{rel(p)}:{i}: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L12
@rule("L12", "动效时长只能取 motion.duration.* 或循环 1200 / 1600ms")
def l12():
    hits = []
    # 只查数字字面量：时长变量（ms / half / press / duration）都从 ui::motion() 推导，
    # 静态无法追溯来源，按 docs/09 §3 归入人工 review。
    pat = re.compile(r"lv_anim_set_duration\s*\([^,]+,\s*(\d+)\s*\)")
    allowed_loop = {"1200", "1600"}
    for p in list(page_files()) + list(ui_files()):
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            m = pat.search(line)
            if m and m.group(1) not in allowed_loop:
                hits.append(f"{rel(p)}:{i}: 时长字面量 {m.group(1)}ms 不在令牌内: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L14
@rule("L14", "页面不得自备字体")
def l14():
    hits = []
    pat = re.compile(r"lv_font_create|lv_binfont_create|lv_tiny_ttf_create")
    for p in page_files():
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if pat.search(line):
                hits.append(f"{rel(p)}:{i}: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L15
@rule("L15", "禁止页面自绘图标，图标只能来自图标库")
def l15():
    hits = []
    # 图标必须经 UiIcon::apply；页面直接画图元或塞 LV_SYMBOL_* 视为自绘
    bad = re.compile(r"LV_SYMBOL_\w+")
    for p in page_files():
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if bad.search(line):
                hits.append(f"{rel(p)}:{i}: 页面不得直接使用 LV_SYMBOL_*，须走 UiIcon: {line.strip()}")

    # 图标对象必须是 lv_image。UiIcon::apply 走 lv_image_set_src，
    # 传进去一个 label 不会报错也不会画——图标会静默消失。
    # 这类错误编译期抓不到，只能靠这条规则。
    # 变量名要能匹配数组下标形式（s_logIcon[i] = lv_label_create(...)），
    # 否则第 2 轮修掉的那个 bug 换个写法就能复发。
    for p in list(page_files()) + list(ui_files()):
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        label_vars = set(re.findall(r"([\w\.\[\]]+)\s*=\s*lv_label_create\s*\(", text))
        for i, line in enumerate(text.splitlines(), 1):
            m = re.search(r"UiIcon::apply\s*\(\s*([\w\.\[\]]+)", line)
            if m and m.group(1) in label_vars:
                hits.append(f"{rel(p)}:{i}: {m.group(1)} 是 lv_label_create 建的，"
                            f"UiIcon::apply 需要 lv_image: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L16
@rule("L16", "页面不得直接操作状态栏 / PageIndicator")
def l16():
    hits = []
    bad = re.compile(r"UiStatusbar::|UiFrame::statusbarRoot|UiFrame::indicatorRoot")
    for p in page_files():
        # 巡检页的职责就是驱动状态栏逐项检视，天然豁免
        if p.name == "page_probe.cpp":
            continue
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if bad.search(line):
                hits.append(f"{rel(p)}:{i}: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L17
@rule("L17", "覆盖层只能通过 UiOverlay 唯一入口调用")
def l17():
    hits = []
    # 页面不得自建弹窗 / 遮罩容器：
    #   1. 往屏幕 / 顶层 / 系统层直接挂对象（等于绕过骨架自建覆盖层）；
    #   2. 用 OVERFLOW_VISIBLE 或半透明底色做「看起来像遮罩」的容器。
    bad = re.compile(
        r"lv_obj_create\s*\(\s*(?:lv_screen_active\(\)|lv_layer_top\(\)|lv_layer_sys\(\))"
        r"|lv_obj_add_flag\s*\([^,]+,\s*LV_OBJ_FLAG_OVERFLOW_VISIBLE"
        r"|lv_obj_set_style_bg_opa\s*\([^,]+,\s*LV_OPA_50"
    )
    for p in page_files():
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if bad.search(line):
                hits.append(f"{rel(p)}:{i}: 疑似自建覆盖层 / 遮罩: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L18
@rule("L18", "页面不得写死页面顺序 / 页数")
def l18():
    hits = []
    bad = re.compile(r"UiPager::setActive\s*\(\s*\d+|setPageCount\s*\(\s*\d+")
    for p in page_files():
        if p.name == "page_probe.cpp":
            continue  # 巡检页是测试页，允许切页做逐项检视
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        for i, line in enumerate(text.splitlines(), 1):
            if bad.search(line):
                hits.append(f"{rel(p)}:{i}: {line.strip()}")
    return hits


# ---------------------------------------------------------------- L19
@rule("L19", "页面契约必须提供 opHeightDu（填充阶梯据此求解）")
def l19():
    hits = []
    pat = re.compile(r"UiPageContract\s+\w+\s*\{|UiPageContract\s+\w+\s*=")
    op = re.compile(r"\.opHeightDu\s*=")
    for p in page_files():
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        if pat.search(text) and not op.search(text):
            hits.append(f"{rel(p)}: 契约未设置 opHeightDu，框架无法求填充档位")
    return hits


# ---------------------------------------------------------------- L20
@rule("L20", "页面必须声明 budget.heapBytes / budget.imageMaxPx，且合计不超预算")
def l20():
    hits = []
    # 预算字段已加进 UiPageContract；这里查每个页面契约是否真的赋了值，
    # 并按 docs/09 §5.1 校验「产品页合计 ≤ 160 KB」（巡检页是测试页，不计入）。
    # imageMaxPx 允许显式写 0（= 本页不解码位图），但必须写出来。
    pat = re.compile(r"UiPageContract\s+page\w*Contract\s*\(\s*\)")
    heap_re = re.compile(r"\.heapBytes\s*=\s*([^;]+);")
    img_re = re.compile(r"\.imageMaxPx\s*=")
    product_total = 0
    product_files = []
    for p in page_files():
        # 契约在 .cpp 里组装；.hpp 只有声明，不参与
        if p.suffix != ".cpp":
            continue
        text = strip_comments(p.read_text(encoding="utf-8", errors="ignore"))
        if not pat.search(text):
            continue
        m = heap_re.search(text)
        if not m:
            hits.append(f"{rel(p)}: 契约未声明 budget.heapBytes")
            continue
        if not img_re.search(text):
            hits.append(f"{rel(p)}: 契约未声明 budget.imageMaxPx")
        value = _parse_bytes(m.group(1))
        if value is None:
            hits.append(f"{rel(p)}: heapBytes 写法无法静态求值: {m.group(1).strip()}")
            continue
        if p.name != "page_probe.cpp":
            product_total += value
            product_files.append(f"{rel(p)}={value // 1024}KB")

    if product_total > PRODUCT_HEAP_BUDGET_BYTES:
        hits.append(
            f"产品页 heapBytes 合计 {product_total // 1024} KB 超过 docs/09 §5.1 的 "
            f"{PRODUCT_HEAP_BUDGET_BYTES // 1024} KB（{', '.join(product_files)}）"
        )
    return hits


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()

    total = 0
    failed = []
    for code, title, fn in RULES:
        try:
            hits = fn()
        except Exception as exc:  # 规则本身出错也要报出来，不能静默通过
            hits = [f"规则执行异常: {exc}"]
        total += len(hits)
        status = "PASS" if not hits else f"FAIL({len(hits)})"
        print(f"[{code}] {status:10s} {title}")
        if args.verbose or hits:
            for h in hits[:40]:
                print(f"        {h}")
            if len(hits) > 40:
                print(f"        ... 另有 {len(hits) - 40} 条")
        if hits:
            failed.append(code)

    print()
    if failed:
        print(f"未通过: {', '.join(failed)}（共 {total} 处）")
        return 1
    print(f"全部 {len(RULES)} 条规则通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
