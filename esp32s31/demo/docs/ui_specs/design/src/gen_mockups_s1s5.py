# -*- coding: utf-8 -*-
"""
生成 S1–S5 约束文档的示意图。

    python design/src/gen_mockups_s1s5.py            # 全部
    python design/src/gen_mockups_s1s5.py s3-01      # 单张

输出到 assets/。所有数值取自 01–05 号约束文档正文，脚本与文档保持一致。
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from mockup_kit import (Canvas, Device, Workbench, alpha_on, banner_panel, blend,
                        caption, chip, hexrgb, note, sheet_panel, soft,
                        statusbar_strip, title_block, toast_panel, DU_W, DU_H)
from icon_kit import ICON_GROUPS, ALL_ICONS, dim_color, icon_glyph

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "..", "assets"))

INK = "#1D1D1F"
SUB = "#6E6E73"
TER = "#AEAEB2"
ACC = "#007AFF"
RED = "#D70015"
GRN = "#0F7B6C"
AMB = "#B26A00"
CARD = "#FFFFFF"
LINE = "#D9D9DE"
HAIR = "#E5E5EA"
BG = "#F5F5F7"


def card(cv, x, y, w, h, title=None, r=14):
    cv.rrect(x, y, w, h, r, fill=CARD, outline=LINE, width=1)
    if title:
        cv.text(x + 20, y + 26, title, 15, INK, True, "lm")
        return y + 50
    return y + 20


def formula(cv, x, y, lines, w, title=None, size=13, lh=26):
    h = lh * len(lines) + (44 if title else 20)
    cv.rrect(x, y, w, h, 12, fill="#0F172A")
    if title:
        cv.text(x + 18, y + 22, title, 13, "#94A3B8", True, "lm")
        yy = y + 42
    else:
        yy = y + 12
    for ln in lines:
        cv.text(x + 18, yy, ln, size, "#E2E8F0")
        yy += lh
    return y + h


def box(cv, x, y, w, h, lines, fill="#F2F7FF", edge="#BBD9FF", size=12, lh=20):
    cv.rrect(x, y, w, h, 10, fill=fill, outline=edge, width=1)
    yy = y + 14
    for i, ln in enumerate(lines):
        bold = ln.endswith("：") or ln.endswith(":")
        cv.text(x + 16, yy, ln, size, INK, bold, "lm")
        yy += lh
    return y + h


def warnbox(cv, x, y, w, h, lines, size=12, lh=20):
    return box(cv, x, y, w, h, lines, fill="#FFF4F4", edge="#FFC7C7", size=size, lh=lh)


def kv_rows(cv, x, y, w, rows, row_h=26, key_w=0.34, size=12):
    """两列表：项 / 值。"""
    for i, (k, v) in enumerate(rows):
        ry = y + i * row_h
        if i % 2 == 0:
            cv.rect(x, ry, w, row_h, fill="#FAFAFC")
        cv.text(x + 10, ry + row_h / 2, k, size, INK, True, "lm")
        cv.text(x + w * key_w, ry + row_h / 2, v, size, SUB, False, "lm")
        cv.line(x, ry + row_h, x + w, ry + row_h, HAIR, 1)
    cv.rrect(x, y, w, len(rows) * row_h, 6, outline=LINE, width=1)
    return y + len(rows) * row_h


def num_badge(cv, cx, cy, s, r=11, fg="#FFFFFF", bg=ACC, size=12):
    cv.circle(cx, cy, r, fill=bg)
    cv.text(cx, cy, s, size, fg, True, "mm")


def swatch(cv, x, y, w, h, color, base, r=6):
    """按令牌实际取值画色块：半透明色叠在 base 上（浅色 base = bg.base，深色 base = 纯黑）。"""
    cv.rrect(x, y, w, h, r, fill=base, outline=LINE, width=1)
    rgb, a = hexrgb(color)
    if a >= 0.999:
        cv.rrect(x + 1, y + 1, w - 2, h - 2, max(1, r - 1), fill=color)
    else:
        cv.rrect(x + 1, y + 1, w - 2, h - 2, max(1, r - 1),
                 fill=blend(rgb, hexrgb(base)[0], a))


# =====================================================================
# s1-01  色板与状态色
# =====================================================================
def s1_01():
    cv = Canvas(2000, 1380)
    y = title_block(cv, 60, 46, "1", "基础规范 · 颜色",
                    "背景层 / 分隔线 / 文字 / 强调色 / 状态色与状态文字，全部令牌取值与硬性使用规则")

    # ---- 背景层 ----
    c1 = card(cv, 60, y, 940, 420, "背景层 bg.* 与分隔线 line.*（S1 §3.1 / §3.2）")
    rows = [
        ("bg.base", "#F5F5F7", "#F5F5F7", "#000000", "#000000", "屏幕底色"),
        ("bg.card", "#FFFFFF", "#FFFFFF", "#FFFFFF14", "rgba(255,255,255,.08)", "卡片"),
        ("bg.elevated", "#FFFFFF", "#FFFFFF", "#FFFFFF1F", "rgba(255,255,255,.12)", "浮起层 Sheet / Dropdown"),
        ("bg.frosted", "#FFFFFFAD", "rgba(255,255,255,.68)", "#FFFFFF29", "rgba(255,255,255,.16)", "磨砂层底色"),
        ("bg.scrim", "#00000052", "rgba(0,0,0,.32)", "#0000008F", "rgba(0,0,0,.56)", "模态遮罩"),
    ]
    ry = c1
    for i, (tok, lh_, ll, dh, dl, use) in enumerate(rows):
        yy = ry + i * 46
        if i % 2 == 0:
            cv.rect(80, yy, 900, 46, fill="#FAFAFC")
        cv.rrect(92, yy + 7, 56, 32, 6, fill=lh_, outline=LINE, width=1)
        swatch(cv, 156, yy + 7, 56, 32, dh, "#000000")
        cv.text(228, yy + 14, tok, 13, INK, True, "lm")
        cv.text(228, yy + 32, ll, 11, SUB, False, "lm")
        cv.text(400, yy + 32, dl, 11, SUB, False, "lm")
        cv.text(600, yy + 14, use, 12, INK, False, "lm")
        cv.line(80, yy + 46, 980, yy + 46, HAIR, 1)
    e1 = ry + 5 * 46
    cv.rrect(80, e1 + 14, 900, 96, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e1 + 36, "深色模式层级（由底到上）", 12, INK, True, "lm")
    for i, (nm, a) in enumerate([("base 0%", 0), ("card 8%", 0.08), ("elevated 12%", 0.12), ("frosted 16%", 0.16)]):
        bx = 96 + i * 214
        cv.rrect(bx, e1 + 50, 196, 40, 8,
                 fill=blend((255, 255, 255), (0, 0, 0), a), outline="#3A3A3C", width=1)
        cv.text(bx + 98, e1 + 70, nm, 12, "#FFFFFF", False, "mm")
    cv.text(96, e1 + 60, "", 12)
    e1b = e1 + 14 + 96

    # ---- 分隔线 / 文字 / 强调色 ----
    c2 = card(cv, 1000, y, 940, 420, "文字 text.* · 强调色 accent.* · 分隔线 line.*（S1 §3.2–§3.4）")
    rows2 = [
        ("text.primary", "#1D1D1F", "#1D1D1F", "#F5F5F7", "#F5F5F7", "主文本"),
        ("text.secondary", "#6E6E73", "#6E6E73", "#EBEBF599", "rgba(235,235,245,.6)", "次级文本"),
        ("text.tertiary", "#AEAEB2", "#AEAEB2", "#EBEBF54D", "rgba(235,235,245,.3)", "三级文本 / 占位"),
        ("text.onAccent", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#FFFFFF", "强调色底上的文字"),
        ("accent.base", "#007AFF", "#007AFF", "#0A84FF", "#0A84FF", "主强调色"),
        ("accent.pressed", "#0062CC", "#0062CC", "#409CFF", "#409CFF", "按下态"),
        ("accent.soft", "#007AFF24", "rgba(0,122,255,.14)", "#0A84FF33", "rgba(10,132,255,.20)", "弱强调底色"),
        ("line.hairline", "#00000014", "rgba(0,0,0,.08)", "#FFFFFF1F", "rgba(255,255,255,.12)", "常规分隔"),
        ("line.strong", "#00000029", "rgba(0,0,0,.16)", "#FFFFFF3D", "rgba(255,255,255,.24)", "强调边界"),
    ]
    ry = c2
    for i, (tok, lh_, ll, dh, dl, use) in enumerate(rows2):
        yy = ry + i * 34
        if i % 2 == 0:
            cv.rect(1020, yy, 900, 34, fill="#FAFAFC")
        cv.rrect(1032, yy + 5, 44, 24, 5, fill=lh_, outline=LINE, width=1)
        swatch(cv, 1082, yy + 5, 44, 24, dh, "#000000", r=5)
        cv.text(1142, yy + 17, tok, 12, INK, True, "lm")
        cv.text(1290, yy + 17, ll, 11, SUB, False, "lm")
        cv.text(1470, yy + 17, dl, 11, SUB, False, "lm")
        cv.text(1650, yy + 17, use, 12, INK, False, "lm")
        cv.line(1020, yy + 34, 1920, yy + 34, HAIR, 1)
    cv.text(1020, ry + 9 * 34 + 18, "浅色色块叠在 bg.base #F5F5F7 上，深色色块叠在纯黑 #000000 上，均按令牌实际取值渲染",
            12, SUB, False, "lm")

    # ---- 状态色与状态文字 ----
    y2 = y + 440
    c3 = card(cv, 60, y2, 1880, 400, "状态色与状态文字（S1 §3.5）—— 图形取 state，文字取 stateText")
    hx = 80
    cols = [("状态", 150), ("state（图形）浅 / 深", 300), ("stateText 浅 / 深", 300),
            ("pill 浅 / 深", 300), ("实际胶囊（浅色）", 260), ("实际胶囊（深色）", 260)]
    xs = [hx]
    for _, w_ in cols:
        xs.append(xs[-1] + w_)
    cv.rrect(hx, c3, 1840, 34, 6, fill=INK)
    for i, (t, _) in enumerate(cols):
        cv.text(xs[i] + 12, c3 + 17, t, 12, "#FFFFFF", True, "lm")
    states = [
        ("在线", "#34C759", "#30D158", "#1E8E3E", "#30D158", "#34C75924", "#30D1582E", "在线"),
        ("思考", "#007AFF", "#0A84FF", "#0062CC", "#0A84FF", "#007AFF24", "#0A84FF33", "思考中"),
        ("执行", "#007AFF", "#0A84FF", "#0062CC", "#0A84FF", "#007AFF24", "#0A84FF33", "执行中"),
        ("待授权", "#FF9F0A", "#FF9F0A", "#B26A00", "#FF9F0A", "#FF9F0A29", "#FF9F0A33", "待授权 12s"),
        ("异常", "#FF3B30", "#FF453A", "#D70015", "#FF453A", "#FF3B3024", "#FF453A33", "异常"),
    ]
    ry = c3 + 34
    for i, (nm, sl, sd, tl, td, pl, pd, label) in enumerate(states):
        yy = ry + i * 56
        cv.rect(hx, yy, 1840, 56, fill="#FFFFFF" if i % 2 == 0 else "#F7F7F9")
        cv.text(xs[0] + 12, yy + 28, nm, 13, INK, True, "lm")
        swatch(cv, xs[1] + 12, yy + 14, 34, 28, sl, "#F5F5F7")
        swatch(cv, xs[1] + 54, yy + 14, 34, 28, sd, "#000000")
        cv.text(xs[1] + 98, yy + 28, "%s / %s" % (sl, sd), 11, SUB, False, "lm")
        cv.text(xs[2] + 12, yy + 20, tl, 12, tl, True, "lm")
        cv.text(xs[2] + 12, yy + 38, td, 11, SUB, False, "lm")
        swatch(cv, xs[3] + 12, yy + 14, 34, 28, pl, "#F5F5F7")
        swatch(cv, xs[3] + 54, yy + 14, 34, 28, pd, "#000000")
        cv.text(xs[3] + 98, yy + 28, "pill 浅 / 深", 11, SUB, False, "lm")
        for j, (bg, fg, dot) in enumerate([("#F5F5F7", tl, sl), ("#000000", td, sd)]):
            bx = xs[4 + j] + 12
            cv.rrect(bx, yy + 16, 140, 24, 12, fill=soft(bg, sl if j == 0 else sd, 0.16))
            cv.circle(bx + 13, yy + 28, 3, fill=dot)
            cv.text(bx + 22, yy + 28, label, 12, fg, True, "lm")
        cv.line(hx, yy + 56, hx + 1840, yy + 56, HAIR, 1)
    for i in range(1, len(xs) - 1):
        cv.line(xs[i], c3, xs[i], ry + 5 * 56, LINE, 1)
    cv.rrect(hx, c3, 1840, ry + 5 * 56 - c3, 6, outline=LINE, width=1)

    # ---- 硬性使用规则 ----
    y3 = y2 + 420
    c4 = card(cv, 60, y3, 1880, 300, "硬性使用规则（S1 §3.5）+ 对比度警示")
    cv.table(80, c4, [("#", 0.3), ("规则", 5.0)], [
        ["1", "state 只用于图形：胶囊底色、状态点、刻度条、进度条、状态图标"],
        ["2", "stateText 用于文字。浅色模式必须取深色变体，保证文字对比度 ≥ 4.5:1"],
        ["3", "禁止把状态色原值直接当文字色用在浅底上"],
        ["4", "状态不单靠颜色表达：胶囊必须同时带文字与状态点"],
        ["5", "骨架屏 skeleton：浅色 rgba(0,0,0,.08) / 深色 rgba(255,255,255,.08)"],
    ], width=1100, size=12, row_h=30)

    bx = 1220
    cv.rrect(bx, c4, 700, 230, 12, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(bx + 20, c4 + 26, "对比度警示：状态色原值不可作浅底文字色", 13, RED, True, "lm")
    for i, (nm, col, ratio) in enumerate([("琥珀 #FF9F0A", "#FF9F0A", "2.2 : 1"),
                                          ("绿 #34C759", "#34C759", "2.1 : 1")]):
        yy = c4 + 52 + i * 62
        cv.rrect(bx + 20, yy, 300, 48, 8, fill="#F5F5F7", outline=LINE, width=1)
        cv.text(bx + 36, yy + 24, "待授权 12s", 15, col, True, "lm")
        cv.text(bx + 340, yy + 16, nm, 12, INK, True, "lm")
        cv.text(bx + 340, yy + 34, "在 #F5F5F7 上仅 " + ratio, 12, RED, False, "lm")
    cv.rrect(bx + 20, c4 + 178, 660, 40, 8, fill="#FFFFFF", outline=LINE, width=1)
    cv.text(bx + 36, c4 + 198, "正确写法：文字取 stateText 浅色变体 #B26A00 / #1E8E3E（≥ 4.5:1）",
            12, INK, False, "lm")

    return cv.save(os.path.join(OUT, "s1-01-palette-v2.png"))


# =====================================================================
# s1-02  字号层级与排版
# =====================================================================
def s1_02():
    cv = Canvas(2000, 1440)
    y = title_block(cv, 60, 46, "1", "基础规范 · 字号与排版",
                    "六档字号轨道、渲染规则、A 板字号例外、B / A 板每行字数对照与排版规则")

    c1 = card(cv, 60, y, 1880, 520, "字号轨道（S1 §4.1）—— 样例按 B 板真实字号渲染")
    hx = 80
    cols = [("层级", 130), ("样例（B 板渲染）", 520), ("字号 du", 130), ("字重", 120),
            ("行高", 120), ("B 板 px", 130), ("A 板 px", 130), ("用途", 560)]
    xs = [hx]
    for _, w_ in cols:
        xs.append(xs[-1] + w_)
    cv.rrect(hx, c1, 1840, 34, 6, fill=INK)
    for i, (t, _) in enumerate(cols):
        cv.text(xs[i] + 12, c1 + 17, t, 12, "#FFFFFF", True, "lm")
    tracks = [
        ("mega", 34, 600, 1.1, 34, 22, "额度百分比", "68%"),
        ("title", 22, 600, 1.3, 22, 16, "曲目名、页面标题", "Q4 产品评审会"),
        ("headline", 17, 600, 1.4, 17, 14, "区块标题、剩余数", "本月额度"),
        ("body", 14, 400, 1.4, 14, 12, "状态句、歌词、艺人、识别预览", "正在处理 Q4 评审会摘要"),
        ("caption", 12, 400, 1.4, 12, 12, "来源、下一句提示、次级说明", "AI 摘要 · 12 分钟"),
        ("label", 11, 500, 1.4, 11, 12, "状态胶囊、日志、单位", "在线"),
    ]
    ry = c1 + 34
    for i, (lv, du, wt, lh, bp, ap, use, sample) in enumerate(tracks):
        yy = ry + i * 70
        cv.rect(hx, yy, 1840, 70, fill="#FFFFFF" if i % 2 == 0 else "#F7F7F9")
        cv.text(xs[0] + 12, yy + 35, lv, 13, ACC, True, "lm")
        cv.text(xs[1] + 12, yy + 35, sample, du, INK, wt >= 600, "lm")
        cv.text(xs[2] + 12, yy + 35, str(du), 13, INK, False, "lm")
        cv.text(xs[3] + 12, yy + 35, str(wt), 13, INK, False, "lm")
        cv.text(xs[4] + 12, yy + 35, str(lh), 13, INK, False, "lm")
        cv.text(xs[5] + 12, yy + 35, str(bp), 13, INK, True, "lm")
        cv.text(xs[6] + 12, yy + 35, str(ap), 13, AMB, True, "lm")
        cv.text(xs[7] + 12, yy + 35, use, 12, SUB, False, "lm")
        cv.line(hx, yy + 70, hx + 1840, yy + 70, HAIR, 1)
    for i in range(1, len(xs) - 1):
        cv.line(xs[i], c1, xs[i], ry + 6 * 70, LINE, 1)
    cv.rrect(hx, c1, 1840, ry + 6 * 70 - c1, 6, outline=LINE, width=1)

    # ---- 渲染规则 ----
    y2 = y + 540
    c2 = card(cv, 60, y2, 940, 400, "字号渲染规则（S1 §4.2）与 A 板例外（§4.3）")
    cv.table(80, c2, [("#", 0.3), ("规则", 4.0)], [
        ["1", "渲染像素 = round(du × 字号 du)，取整到整数像素"],
        ["2", "可读性下限：CJK 文字渲染像素 ≥ 12px，只升不降"],
        ["3", "层级差补偿：相邻层级渲染像素差 ≥ 2px；不足时向上补足"],
        ["4", "层级合并后必须靠字重与颜色区分，不得只靠字号"],
        ["5", "字距：仅 label 加 0.5du，取整到整数像素，单侧上限 2px"],
    ], width=900, size=12, row_h=30)
    e2 = c2 + 34 + 5 * 30
    cv.rrect(80, e2 + 16, 900, 132, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(96, e2 + 40, "A 板字号例外（本方案唯一的字号例外）", 13, AMB, True, "lm")
    cv.text(96, e2 + 64, "等比缩放结果 22.3 / 14.4 / 11.2 / 9.2 / 7.9 / 7.2 px —— 后三级低于中文可读阈值",
            12, INK, False, "lm")
    cv.text(96, e2 + 84, "按 4.2 重排为 22 / 16 / 14 / 12 / 12 / 12 px", 12, INK, True, "lm")
    cv.text(96, e2 + 108, "代价：body / caption / label 三级合并为 12px，只靠字重 400 / 400 / 500 与颜色区分",
            12, SUB, False, "lm")
    cv.text(96, e2 + 128, "代价：A 板每行约 12 字（B 板约 16 字），所有文案长度上限按 12 字校验",
            12, SUB, False, "lm")

    # ---- B / A 每行字数对照 ----
    c3 = card(cv, 1000, y2, 940, 400, "B 板 / A 板每行字数对照（同一段文案，同为 222du 内容宽）")
    sample = "已生成 Q4 产品评审会摘要并同步到日程与待办清单共 28 项"
    for j, (nm, px, per, wdu) in enumerate([("B 板 · body 14px · 约 16 字/行", 14, 16, 222),
                                            ("A 板 · body 12px · 约 12 字/行", 12, 12, 147)]):
        bx = 1020 + j * 460
        cv.text(bx, c3 + 14, nm, 13, INK, True, "lm")
        cv.rrect(bx, c3 + 30, wdu + 32, 150, 8, fill=BG, outline=LINE, width=1)
        lines = cv.wrap(sample, px, wdu)
        cv.para(bx + 16, c3 + 46, sample, px, INK, wdu, 1.5)
        cv.text(bx, c3 + 196, "内容宽 %dpx · 共 %d 行" % (wdu, len(lines)), 12, SUB, False, "lm")
    cv.rrect(1020, c3 + 216, 900, 104, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1036, c3 + 238, "关键结论", 12, INK, True, "lm")
    cv.text(1036, c3 + 260, "A 板每行字数更少但可用高度更多，因此 A 板不会因行数增加而溢出，",
            12, INK, False, "lm")
    cv.text(1036, c3 + 280, "但行数预算必须按 A 板的 12 字/行计算。", 12, INK, False, "lm")
    cv.text(1036, c3 + 302, "B 板能用 2 行放下的文案，A 板可能需要 3 行。", 12, ACC, True, "lm")

    # ---- 排版规则 ----
    y3 = y2 + 420
    c4 = card(cv, 60, y3, 1880, 280, "排版规则（S1 §4.4）")
    cv.table(80, c4, [("规则", 1.0), ("内容", 5.4)], [
        ["字体族", "全项目唯一，写入令牌 font.family.sans，页面不得自备字体"],
        ["字重齐备", "必须真实提供 400 / 500 / 600 三档，禁止合成加粗"],
        ["等宽数字", "所有会跳动的数字强制 tabular：额度百分比、剩余数、播放时间、电量、时钟、倒计时"],
        ["截断", "一律使用省略号，禁止半字裁切；正文最多 2 行，标签最多 1 行"],
        ["胶囊高度", "max(24du, 字号 × 1.8)，保证 A 板 12px 文字不被压扁"],
        ["中英混排", "中文与数字/拉丁之间不插入空格，由字体 metrics 自动处理"],
        ["避头尾", "中文标点不置于行首"],
    ], width=1840, size=12, row_h=28)

    return cv.save(os.path.join(OUT, "s1-02-typography-v2.png"))


# =====================================================================
# s1-03  图标规范
# =====================================================================
def s1_03():
    cv = Canvas(2000, 1640)
    y = title_block(cv, 60, 46, "1", "基础规范 · 图标",
                    "24du 网格与线条、三个尺寸档、54 枚图标全绘、天气专项规则与着色规则")

    # ---- 网格与线条 ----
    c1 = card(cv, 60, y, 600, 600, "网格与线条（S1 §5.1）")
    gx, gy, gs = 90, c1 + 10, 300
    cv.rect(gx, gy, gs, gs, fill="#FFFFFF", outline=LINE, width=1)
    for i in range(1, 24):
        cv.line(gx + i * gs / 24.0, gy, gx + i * gs / 24.0, gy + gs, "#F0F0F2", 1)
        cv.line(gx, gy + i * gs / 24.0, gx + gs, gy + i * gs / 24.0, "#F0F0F2", 1)
    cv.dashed(gx + 2 * gs / 24.0, gy, gx + 2 * gs / 24.0, gy + gs, ACC, 1.5)
    cv.dashed(gx + 22 * gs / 24.0, gy, gx + 22 * gs / 24.0, gy + gs, ACC, 1.5)
    cv.dashed(gx, gy + 2 * gs / 24.0, gx + gs, gy + 2 * gs / 24.0, ACC, 1.5)
    cv.dashed(gx, gy + 22 * gs / 24.0, gx + gs, gy + 22 * gs / 24.0, ACC, 1.5)
    icon_glyph(cv, "mic", gx + gs / 2, gy + gs / 2, gs * 20 / 24.0, INK, w=1.5 * gs / 24.0)
    cv.text(gx + gs / 2, gy + gs + 16, "24 × 24 du 画布 · 蓝虚线 = 四周 2du 安全区", 12, SUB, False, "mm")
    cv.dim_h(gx, gx + gs, gy + gs + 44, "24du", ACC, size=12)
    cv.dim_v(gx + gs + 24, gy, gy + gs, "24du", ACC, size=12)
    e1 = gy + gs + 68
    kv_rows(cv, 90, e1, 540, [
        ("画布", "24 × 24 du"),
        ("安全区", "四周 2du，图形不越界"),
        ("线宽", "1.5du，低密度屏最小 1px"),
        ("端点 / 转角", "一律 round，禁止 butt / miter"),
        ("风格", "线性为主；填充仅用于「已激活」态"),
        ("例外", "信号与电量为实心（表达量级）"),
    ], row_h=26, key_w=0.36)

    # ---- 尺寸档 + 着色 ----
    c2 = card(cv, 680, y, 600, 600, "尺寸档与着色（S1 §5.1）")
    for i, (sz, nm) in enumerate([(16, "16du"), (20, "20du"), (24, "24du")]):
        bx = 710 + i * 190
        cv.rrect(bx, c2 + 10, 170, 150, 10, fill=BG, outline=LINE, width=1)
        icon_glyph(cv, "quota", bx + 85, c2 + 70, sz * 2.6, INK, w=1.5 * 2.6)
        cv.text(bx + 85, c2 + 138, nm, 12, INK, True, "mm")
    cv.text(700, c2 + 180, "三个尺寸档 · 图标实际渲染尺寸随档位缩放，线宽保持 1.5du 比例", 12, SUB, False, "lm")
    e2 = c2 + 200
    cv.rrect(700, e2, 560, 132, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(716, e2 + 22, "着色规则", 13, INK, True, "lm")
    for i, (col, txt) in enumerate([(INK, "默认 currentColor（跟随文字色）"),
                                    (GRN, "状态图标取对应状态色"),
                                    (RED, "禁止多色图标")]):
        cv.circle(724, e2 + 48 + i * 26, 6, fill=col)
        cv.text(740, e2 + 48 + i * 26, txt, 12, INK, False, "lm")
    e2b = e2 + 148
    cv.rrect(700, e2b, 560, 168, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(716, e2b + 22, "唯一允许透明度的图标", 13, RED, True, "lm")
    icon_glyph(cv, "overcast", 780, e2b + 92, 110, INK, w=6.9,
               off=dim_color(INK, "#FFFFFF", 0.45))
    cv.leader(806, e2b + 118, 900, e2b + 128, "前层云 · opacity 1.00", RED, size=12)
    cv.leader(786, e2b + 66, 900, e2b + 56, "后层云 · opacity 0.45", RED, size=12)
    cv.text(716, e2b + 152, "全项目单一图标集，禁止页面自绘图标（lint L15）", 12, INK, True, "lm")

    # ---- 天气专项 ----
    c3 = card(cv, 1300, y, 640, 600, "天气图标专项规则（S1 §5.2）")
    cv.table(1320, c3, [("#", 0.3), ("规则", 4.2)], [
        ["1", "一律线性，禁止彩色填充与渐变；默认着色取 text-secondary，高亮时才取 text-primary"],
        ["2", "昼夜以图形区分：sunny / clearNight、sunrise / sunset 各自成对，禁止用配色区分昼夜"],
        ["3", "降水强度以图形密度区分：rain（2 道）/ heavyRain（3 道且更长）/ snow（圆点）/ sleet（一道 + 圆点）"],
        ["4", "overcast 的后层云固定 opacity 0.45，是唯一允许使用透明度的图标"],
        ["5", "humidity / temperature 只表达类型，数值必须与图标分离排布且数值用等宽数字"],
    ], width=600, size=12, row_h=30)
    e3 = c3 + 34 + 5 * 30
    cv.text(1320, e3 + 22, "昼夜成对（图形区分，不靠配色）", 12, INK, True, "lm")
    for i, nm in enumerate(["sunny", "clearNight", "sunrise", "sunset"]):
        bx = 1320 + i * 150
        icon_glyph(cv, nm, bx + 34, e3 + 70, 52, INK, w=3.2)
        cv.text(bx + 34, e3 + 116, nm, 11, SUB, False, "mm")
    cv.text(1320, e3 + 148, "降水强度（图形密度区分）", 12, INK, True, "lm")
    for i, nm in enumerate(["rain", "heavyRain", "snow", "sleet"]):
        bx = 1320 + i * 150
        icon_glyph(cv, nm, bx + 34, e3 + 196, 52, INK, w=3.2)
        cv.text(bx + 34, e3 + 242, nm, 11, SUB, False, "mm")
    e3b = e3 + 268
    cv.rrect(1320, e3b, 600, 100, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1336, e3b + 22, "默认着色 text-secondary，高亮时才取 text-primary", 12, INK, True, "lm")
    for i, (col, nm) in enumerate([("#6E6E73", "默认"), ("#1D1D1F", "高亮")]):
        bx = 1336 + i * 280
        icon_glyph(cv, "partlyCloudy", bx + 24, e3b + 64, 44, col, w=2.8)
        cv.text(bx + 56, e3b + 64, nm + " " + col, 12, SUB, False, "lm")

    # ---- 54 枚图标全绘 ----
    y2 = y + 620
    c4 = card(cv, 60, y2, 1880, 820, "图标清单（S1 §5.2）—— 54 枚，全部按 24du 网格绘制")
    cy = c4 + 4
    for gname, names in ICON_GROUPS:
        cv.text(80, cy + 12, gname, 13, INK, True, "lm")
        cv.text(80 + 90, cy + 12, "%d 枚" % len(names), 12, SUB, False, "lm")
        cv.line(180, cy + 12, 1920, cy + 12, HAIR, 1)
        cellw = 1840.0 / max(len(names), 8)
        for i, nm in enumerate(names):
            cx = 80 + cellw * (i + 0.5)
            icon_glyph(cv, nm, cx, cy + 58, 48, INK, w=3.0)
            cv.text(cx, cy + 96, nm, 11, SUB, False, "mm")
        cy += 122
    cv.text(80, cy + 12, "状态栏 15 + 语音 4 + 播放 6 + 状态 6 + 天气 16 + 通用与空态 7 = 54 枚",
            13, RED, True, "lm")
    cv.text(80, cy + 36, "文档 §5.2 标题与 §10 结论仍写「50 个」，与清单实际条目数不符 —— 待修正",
            12, RED, False, "lm")

    return cv.save(os.path.join(OUT, "s1-03-icons-v2.png"))


# =====================================================================
# s2-01  状态栏全状态
# =====================================================================
def s2_01():
    cv = Canvas(2000, 1720)
    y = title_block(cv, 60, 46, "2", "竖屏全局框架 · 状态栏",
                    "几何与圆角安全性、时间三态、信号 5 档 + 防抖、电量 6 档、WiFi / 蓝牙三态、裁剪优先级与交互规则")

    # ---- 几何 ----
    c1 = card(cv, 60, y, 940, 540, "状态栏几何（S2 §3.1）")
    k = 2.2
    sx, sy = 90, c1 + 14
    statusbar_strip(cv, sx, sy, k, "09:41",
                    icons=("signal4", "wifi", "bluetooth", "batteryFull"))
    cv.dim_h(sx, sx + 262 * k, sy + 40 * k + 26, "262du", ACC, size=12)
    cv.dim_v(sx + 262 * k + 20, sy, sy + 40 * k, "40du", ACC, size=12)
    cv.dim_h(sx, sx + 20 * k, sy - 16, "20du", RED, size=11)
    cv.dim_h(sx + 242 * k, sx + 262 * k, sy - 16, "20du", RED, size=11)
    e1 = sy + 40 * k + 56
    kv_rows(cv, 90, e1, 880, [
        ("高度 / 左右内边距", "40du / 20du，垂直居中"),
        ("背景", "透明，直接呈现 bg.base；不做磨砂（下方无滚动内容）"),
        ("时间", "左对齐，caption 级（12du / 600 / tabular）"),
        ("图标组", "右对齐，图标 16du，图标间距 6du，上限 4 个"),
        ("图标顺序（左→右）", "信号 → WiFi → 蓝牙 → 电量（最右）"),
        ("A 板字号", "时间按最小渲染像素规则取 12 真实像素（≈18.2du）"),
    ], row_h=28, key_w=0.30)
    e1b = e1 + 6 * 28 + 16
    cv.rrect(90, e1b, 880, 118, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(106, e1b + 22, "与页面的关系（S2 §3.9）", 13, INK, True, "lm")
    for i, t in enumerate(["状态栏由框架 chrome 层渲染，页面不可创建、不可覆盖、不可修改（lint L13）",
                           "页面不得通过任何 API 影响状态栏内容",
                           "订阅级别固定为 low（事件驱动），不参与高频更新"]):
        cv.text(106, e1b + 50 + i * 22, "· " + t, 12, INK, False, "lm")

    # ---- 时间 + 圆角 ----
    c2 = card(cv, 1000, y, 940, 540, "时间三态（S2 §3.2）与圆角安全性校验（§2.4）")
    for i, (txt, col, cond) in enumerate([("09:41", INK, "已授时 · 24 小时制 HH:mm · text-primary"),
                                          ("9:41 AM", INK, "12 小时制 · 跟随系统设置，默认 24 制"),
                                          ("--:--", TER, "未授时 · 无网络且 RTC 未同步 · text-tertiary")]):
        yy = c2 + i * 62
        cv.rrect(1020, yy, 200, 52, 8, fill=BG, outline=LINE, width=1)
        cv.text(1040, yy + 26, txt, 20, col, True, "lm")
        cv.text(1240, yy + 26, cond, 12, SUB, False, "lm")
    e2 = c2 + 3 * 62 + 6
    cv.table(1020, e2, [("#", 0.3), ("规则", 4.4)], [
        ["1", "不显示秒，避免每秒重绘"],
        ["2", "刷新对齐到整分钟，避免同一分钟内跳字"],
        ["3", "NTP 同步成功后立即刷新一次"],
        ["4", "强制 tabular，保证 : 前后数字宽度稳定"],
        ["5", "时区跟随系统配置；跨时区变更时立即刷新"],
    ], width=900, size=12, row_h=26)
    e2b = e2 + 34 + 5 * 26 + 14
    cv.rrect(1020, e2b, 900, 108, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(1036, e2b + 22, "圆角安全性校验（框架构建期断言）", 13, AMB, True, "lm")
    cv.text(1036, e2b + 46, "状态栏内容垂直居中于 40du，文字与图标实际占据 y ≈ 12–28du。",
            12, INK, False, "lm")
    cv.text(1036, e2b + 66, "圆角 28du 在 y=12 处横向内缩 28 − √(28² − 16²) = 5.0du，y=28 处为 0。",
            12, INK, False, "lm")
    cv.text(1036, e2b + 88, "内边距 20du > 5.0du → 满足避让。调整高度或内边距时必须重算该不等式。",
            12, AMB, True, "lm")

    # ---- 信号 ----
    y2 = y + 560
    c3 = card(cv, 60, y2, 1880, 350, "信号 signal0–signal4（S2 §3.3）—— 着色与防抖")
    hx = 80
    cols = [("图标", 150), ("档位", 130), ("RSRP 区间", 320), ("着色", 260), ("备注", 560)]
    xs = [hx]
    for _, w_ in cols:
        xs.append(xs[-1] + w_)
    cv.rrect(hx, c3, 1420, 34, 6, fill=INK)
    for i, (t, _) in enumerate(cols):
        cv.text(xs[i] + 12, c3 + 17, t, 12, "#FFFFFF", True, "lm")
    sig = [("signal4", "≥ −85 dBm", INK, "text-primary", "满格"),
           ("signal3", "−95 ≤ RSRP < −85", INK, "text-primary", "—"),
           ("signal2", "−105 ≤ RSRP < −95", INK, "text-primary", "—"),
           ("signal1", "−115 ≤ RSRP < −105", INK, "text-primary", "—"),
           ("signal0", "< −115 dBm", TER, "text-tertiary", "无 SIM / 未注册网络时同样显示，不参与防抖")]
    ry = c3 + 34
    for i, (ic, rng, col, cname, memo) in enumerate(sig):
        yy = ry + i * 42
        cv.rect(hx, yy, 1420, 42, fill="#FFFFFF" if i % 2 == 0 else "#F7F7F9")
        icon_glyph(cv, ic, xs[0] + 40, yy + 21, 26, col, w=1.7)
        cv.text(xs[1] + 12, yy + 21, ic, 12, INK, True, "lm")
        cv.text(xs[2] + 12, yy + 21, rng, 12, INK, False, "lm")
        cv.text(xs[3] + 12, yy + 21, cname, 12, col, True, "lm")
        cv.text(xs[4] + 12, yy + 21, memo, 12, SUB, False, "lm")
        cv.line(hx, yy + 42, hx + 1420, yy + 42, HAIR, 1)
    for i in range(1, len(xs) - 1):
        cv.line(xs[i], c3, xs[i], ry + 5 * 42, LINE, 1)
    cv.rrect(hx, c3, 1420, ry + 5 * 42 - c3, 6, outline=LINE, width=1)

    bx = 1530
    cv.rrect(bx, c3, 390, 270, 12, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(bx + 20, c3 + 26, "防抖规则（必须实现）", 13, RED, True, "lm")
    for i, (t, v) in enumerate([("采样周期", "1000ms"), ("升级", "连续 2 次才升级"),
                                ("降级", "连续 3 次才降级"), ("不变", "档位不变时不重绘"),
                                ("无 SIM", "直接 signal0 + tertiary")]):
        cv.text(bx + 20, c3 + 62 + i * 30, t, 12, INK, True, "lm")
        cv.text(bx + 130, c3 + 62 + i * 30, v, 12, SUB, False, "lm")
    cv.text(bx + 20, c3 + 224, "不实现防抖 → 信号条持续闪动", 12, RED, True, "lm")
    cv.text(bx + 20, c3 + 248, "升级快 / 降级慢：避免在临界值来回跳", 12, SUB, False, "lm")

    # ---- 电量 / WiFi / 蓝牙 ----
    y3 = y2 + 370
    c4 = card(cv, 60, y3, 940, 590, "电量 6 档（S2 §3.4）")
    bat = [("batteryFull", "≥ 80%", INK, "text-primary"),
           ("battery3", "50% – 79%", INK, "text-primary"),
           ("battery2", "20% – 49%", INK, "text-primary"),
           ("battery1", "10% – 19%", INK, "text-primary"),
           ("batteryLow", "< 10%", "#FF3B30", "state.error"),
           ("batteryCharging", "充电中（任意电量）", INK, "text-primary")]
    for i, (ic, rng, col, cn) in enumerate(bat):
        yy = c4 + i * 44
        cv.rect(80, yy, 900, 44, fill="#FFFFFF" if i % 2 == 0 else "#F7F7F9")
        icon_glyph(cv, ic, 116, yy + 22, 30, col, w=1.9)
        cv.text(160, yy + 22, ic, 12, INK, True, "lm")
        cv.text(340, yy + 22, rng, 12, INK, False, "lm")
        cv.text(600, yy + 22, cn, 12, col, True, "lm")
        cv.line(80, yy + 44, 980, yy + 44, HAIR, 1)
    e4 = c4 + 6 * 44 + 12
    cv.rrect(80, e4, 900, 96, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    for i, t in enumerate(["充电态优先：充电时一律显示 batteryCharging，不显示具体档位",
                           "只有 batteryLow 使用状态色，其余全部 text-primary",
                           "低电量提示文案由 StatusBanner 承载，状态栏只表达图标",
                           "电量变化不防抖，但同一档位内不重绘"]):
        cv.text(96, e4 + 22 + i * 20, "· " + t, 12, INK, False, "lm")
    e4b = e4 + 96 + 18
    cv.text(80, e4b + 10, "低电量时的分工：状态栏只表达图标，文案交给 StatusBanner", 12, INK, True, "lm")
    banner_panel(cv, 80, e4b + 28, 900, "pending", "电量不足 10%", "知道了")
    cv.text(80, e4b + 90, "StatusBanner 44du 固定高 · 222du 宽 · 圆角 12du（不是通栏）", 12, SUB, False, "lm")

    c5 = card(cv, 1000, y3, 940, 590, "WiFi / 蓝牙三态（§3.5 / §3.6）+ 裁剪优先级（§3.7）+ 交互（§3.8）")
    for i, (ic, st, col, cn) in enumerate([("wifi", "已连接且有外网", INK, "text-primary"),
                                           ("wifi", "已连接但无外网", TER, "text-tertiary"),
                                           ("wifiOff", "未连接 / 已关闭", TER, "text-tertiary")]):
        yy = c5 + i * 40
        icon_glyph(cv, ic, 1040, yy + 20, 28, col, w=1.8)
        cv.text(1076, yy + 20, st, 12, INK, False, "lm")
        cv.text(1320, yy + 20, cn, 12, col, True, "lm")
    cv.text(1020, c5 + 3 * 40 + 12, "关闭 WiFi 时也显示 wifiOff，让用户区分「关了」与「坏了」；不显示信号强度分级",
            12, SUB, False, "lm")
    e5 = c5 + 3 * 40 + 34
    for i, (ic, st, col, cn) in enumerate([("bluetooth", "已连接外设（耳机 / 麦克风）", INK, "text-primary"),
                                           ("bluetooth", "已开启但无连接", TER, "text-tertiary"),
                                           ("bluetoothOff", "已关闭", TER, "text-tertiary")]):
        yy = e5 + i * 40
        icon_glyph(cv, ic, 1040, yy + 20, 28, col, w=1.8)
        cv.text(1076, yy + 20, st, 12, INK, False, "lm")
        cv.text(1320, yy + 20, cn, 12, col, True, "lm")
    cv.text(1020, e5 + 3 * 40 + 12, "蓝牙图标始终显示（无论开关）：外接麦克风是口播器核心场景",
            12, SUB, False, "lm")
    e5b = e5 + 3 * 40 + 34
    cv.rrect(1020, e5b, 900, 60, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(1036, e5b + 20, "图标裁剪优先级（上限 4 个，溢出时保留）：电量 > 信号 > WiFi > 蓝牙",
            12, INK, True, "lm")
    cv.text(1036, e5b + 42, "电量永不隐藏。v1 四类图标齐全，不会触发裁剪。", 12, SUB, False, "lm")
    e5c = e5b + 76
    cv.table(1020, e5c, [("项", 0.8), ("规则", 4.4)], [
        ["点击", "不响应。状态栏纯只读，避免误触"],
        ["手势", "吞掉所有手势（下拉、右滑等），v1 不提供下拉控制中心"],
        ["动画", "无。所有状态切换为瞬时替换，不做淡入淡出"],
        ["重绘", "仅在状态值实际变化时重绘；tabular 保证时间宽度稳定"],
    ], width=900, size=12, row_h=26)

    return cv.save(os.path.join(OUT, "s2-01-statusbar-v2.png"))


# =====================================================================
# s2-02  竖屏骨架与弹性分配
# =====================================================================
def s2_02():
    cv = Canvas(2000, 1700)
    y = title_block(cv, 60, 46, "2", "竖屏全局框架 · 骨架与弹性分配",
                    "六个分区剖面、内容区高度速查、三段式与 opH 公式、弹性分配总则、填充阶梯 L1–L5、B / A 板差异")

    # ---- 分区剖面 ----
    c1 = card(cv, 60, y, 940, 830, "竖屏分区剖面（S2 §2.2）—— 自上而下")
    k = 0.70
    d = Device(cv, 96, c1 + 16, k)
    d.frame()
    d.chrome("09:41", page=0)
    cv.tint(d.X(0), d.Y(0), d.L(262), d.L(40), ACC, 0.12)
    cv.tint(d.X(0), d.Y(40), d.L(262), d.L(20), GRN, 0.14)
    cv.tint(d.X(0), d.Y(60), d.L(262), d.L(848), SUB, 0.05)
    cv.tint(d.X(0), d.Y(908), d.L(262), d.L(20), TER, 0.22)
    cv.dashed(d.X(20), d.Y(60), d.X(242), d.Y(60), AMB, 1.5)
    cv.dashed(d.X(20), d.Y(104), d.X(242), d.Y(104), AMB, 1.5)
    cv.dashed(d.X(20), d.Y(152), d.X(242), d.Y(152), RED, 1.5)
    cv.dashed(d.X(20), d.Y(168), d.X(242), d.Y(168), RED, 1.5)
    lx = d.X(262) + 40
    zones = [
        (20, "① 状态栏", "40du · 固定", ACC),
        (50, "② PageIndicator 带", "20du（4 页时 32du）· 固定", GRN),
        (82, "③ StatusBanner", "0 或 44du · 条件出现，推挤下方", AMB),
        (136, "④ Toast 带", "0 / 48du 单行 / 64du 双行 · 推挤", RED),
        (484, "⑤ 页面内容区", "剩余 · 归页面", SUB),
        (918, "⑥ 底部安全边距", "20du · 固定空白", TER),
    ]
    prev = -40
    for i, (zc, nm, desc, col) in enumerate(zones):
        ly = max(prev + 52, d.Y(zc) - 24)
        prev = ly
        cv.line(d.X(262) + 6, d.Y(zc), lx - 8, ly + 24, col, 1)
        cv.circle(d.X(262) + 6, d.Y(zc), 2.5, fill=col)
        cv.rrect(lx, ly, 12, 48, 4, fill=col)
        cv.text(lx + 24, ly + 14, nm, 13, INK, True, "lm")
        cv.text(lx + 24, ly + 34, desc, 12, SUB, False, "lm")
    cv.dim_v(d.X(262) + 14, d.Y(0), d.Y(40), "40", ACC, size=11, left=False)
    cv.dim_v(d.X(262) + 14, d.Y(40), d.Y(60), "20", GRN, size=11, left=False)
    cv.dim_v(d.X(262) + 14, d.Y(908), d.Y(928), "20", TER, size=11, left=False)
    e1 = c1 + 16 + 928 * k + 20
    cv.rrect(96, e1, 860, 84, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(112, e1 + 22, "逻辑画布（S2 §2.1）", 12, INK, True, "lm")
    cv.text(112, e1 + 44, "B 板 262 × 928 du（du = 1.00）· 内容区高 848du", 12, INK, False, "lm")
    cv.text(112, e1 + 64, "A 板 262 × 975 du（du = 0.66）· 内容区高 895du —— 两板宽度一致，仅高度差 47du",
            12, INK, False, "lm")

    # ---- 内容区速查 + opH ----
    c2 = card(cv, 1000, y, 940, 830, "内容区高度速查（S2 §2.3）与操作区高度公式（§4.2）")
    e2 = cv.table(1020, c2, [("配置", 2.6), ("B 板", 1.0), ("A 板", 1.0)], [
        ["无覆盖层", "848du", "895du"],
        ["+ StatusBanner", "804du", "851du"],
        ["+ Toast（单行 48du）", "800du", "847du"],
        ["+ Toast（双行 64du）", "784du", "831du"],
        ["+ StatusBanner + Toast（单行）", "756du", "803du"],
        ["+ StatusBanner + Toast（双行）", "740du", "787du"],
    ], width=900, size=12, row_h=28)
    cv.text(1020, e2 + 18, "4 页（SegmentedIndicator，32du 带）时全部再减 12du。v1 为 2 页，不涉及。",
            12, SUB, False, "lm")
    e2b = e2 + 40
    formula(cv, 1020, e2b, [
        "opH    = 24 + tilesH + 24 + voiceD",
        "tilesH = rows × tileH + (rows − 1) × 12",
        "rows   = ceil(指令数 / 2)      // 竖屏固定 2 列",
        "tileH  ∈ [56, 72]             // 自适应，优先取上界",
        "voiceD ∈ [96, 120]            // 自适应，优先取上界",
    ], 900, title="操作区高度公式（S2 §4.2）")
    e2c = e2b + 44 + 5 * 26 + 20
    e2c = cv.table(1020, e2c, [("指令数", 1.0), ("rows", 0.8), ("tilesH", 1.6), ("操作区高 opH", 1.4)], [
        ["4", "2", "72×2 + 12 = 156", "324du"],
        ["3", "2", "156", "324du"],
        ["2", "1", "72", "240du"],
        ["1", "1", "72", "240du"],
        ["0", "0", "0", "168du"],
    ], width=900, size=12, row_h=28)
    cv.rrect(1020, e2c + 16, 900, 76, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(1036, e2c + 38, "操作区高度区间 [168du, 324du]。指令数上限 4，因此 opH 上界 324du。",
            12, INK, True, "lm")
    cv.text(1036, e2c + 60, "与 v0.2 的差异：按「信息区 40% : 操作区 60%」算，B 板操作区 509du，",
            12, SUB, False, "lm")
    cv.text(1036, e2c + 78, "而内容上限只有 324du，会产生 185du 空白，违反「连续空白 ≤ 48du」。",
            12, SUB, False, "lm")

    # ---- 弹性总则 + 信息区速查 ----
    y2 = y + 850
    c3 = card(cv, 60, y2, 940, 640, "弹性分配 5 条总则（S2 §4.3）与信息区高度速查（§4.4）")
    e3 = cv.table(80, c3, [("#", 0.3), ("总则", 4.4)], [
        ["1", "操作区固定高度、底部锚定 —— 语音键、快捷指令始终落在拇指热区，B / A 板位置一致"],
        ["2", "弹性只分配给信息区。信息区不得拉伸任何元素，只能增加行数或间距"],
        ["3", "控件自适应有上下界：tile 高 56–72du、语音键直径 96–120du，超出即固定在边界值"],
        ["4", "任何区域连续空白 ≤ 48du。超出时页面必须启用下一级填充，不得留白"],
        ["5", "间距一律取自令牌（4 / 8 / 12 / 16 / 24 / 32 / 48du），禁止自由数值（lint L05）"],
    ], width=900, size=12, row_h=28)
    e3b = cv.table(80, e3 + 20, [("配置", 2.6), ("内容区", 0.9), ("操作区", 0.9), ("信息区", 0.9), ("档位", 0.7)], [
        ["B 板 · 无覆盖层 · 4 指令", "848", "324", "508du", "L4"],
        ["A 板 · 无覆盖层 · 4 指令", "895", "324", "555du", "L5"],
        ["B 板 + Banner", "804", "324", "464du", "L4"],
        ["B 板 + Toast（单行）", "800", "324", "460du", "L4"],
        ["B 板 + Toast（双行）", "784", "324", "444du", "L3"],
        ["B 板 + Banner + Toast（单行）", "756", "324", "416du", "L3"],
        ["B 板 + Banner + Toast（双行）", "740", "324", "400du", "L3"],
        ["A 板 + Banner + Toast（双行）", "787", "324", "447du", "L3"],
        ["B 板 · 无覆盖层 · 0 指令", "848", "168", "664du", "L5"],
    ], width=900, size=12, row_h=26)
    cv.rrect(80, e3b + 16, 900, 76, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(96, e3b + 38, "信息区高度必须在运行时由框架计算，页面不得写死。", 12, INK, True, "lm")
    cv.text(96, e3b + 58, "信息区高度下界 = 400du（B 板 · 4 指令 + Banner + 双行 Toast），仍在 L3 内。",
            12, RED, False, "lm")
    cv.text(96, e3b + 76, "v1 只需实现 L3–L5；L1 / L2 的兜底规则由各页面自行定义。", 12, SUB, False, "lm")

    # ---- 填充阶梯 + B/A 差异 ----
    c4 = card(cv, 1000, y2, 940, 640, "信息区填充阶梯（S2 §4.5）与 B / A 板差异清单（§4.6）")
    e4 = cv.table(1020, c4, [("档位", 0.6), ("信息区高度", 1.2), ("页面必须展示", 3.4)], [
        ["L5", "≥ 520du", "全部主内容 + 全部次要内容"],
        ["L4", "450 – 519du", "全部主内容 + 次要内容 2 项"],
        ["L3", "380 – 449du", "全部主内容 + 次要内容 1 项"],
        ["L2", "310 – 379du", "全部主内容"],
        ["L1", "< 310du", "主内容（合并进度条入额度卡）"],
    ], width=900, size=12, row_h=28)
    cv.text(1020, e4 + 18, "页面契约必须声明 fill.ladder；该档位内容总高与信息区高度之差 ≤ 48du（lint L08）。",
            12, SUB, False, "lm")
    cv.text(1020, e4 + 38, "档位切换使用 300ms standard 动效重排，不做淡入淡出（避免闪烁）。",
            12, SUB, False, "lm")
    e4b = cv.table(1020, e4 + 60, [("项", 1.2), ("B 板", 1.4), ("A 板", 1.4), ("页面责任", 1.6)], [
        ["内容区高", "848du", "895du", "无（框架计算）"],
        ["信息区高", "508du", "555du", "无（框架计算）"],
        ["填充档位", "L4", "L5", "按档位渲染"],
        ["字号轨道", "34/22/17/14/12/11", "22/16/14/12/12/12 px", "无（令牌自动）"],
        ["每行汉字数", "≈16", "≈12", "文案按 12 字/行校验行数"],
        ["行数预算", "按 16 字算", "按 12 字算", "文案行数上限按 A 板计算"],
    ], width=900, size=12, row_h=28)
    cv.rrect(1020, e4b + 16, 900, 96, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1036, e4b + 38, "关键", 12, INK, True, "lm")
    cv.text(1036, e4b + 58, "A 板每行字数更少但可用高度更多，因此不会因行数增加而溢出，",
            12, INK, False, "lm")
    cv.text(1036, e4b + 78, "但行数预算必须按 A 板的 12 字/行计算。B 板 2 行放下的文案，A 板可能需要 3 行。",
            12, ACC, True, "lm")

    return cv.save(os.path.join(OUT, "s2-02-layout-v2.png"))


# =====================================================================
# s2-03  切页手势与 PageIndicator
# =====================================================================
def s2_03():
    cv = Canvas(2000, 1790)
    y = title_block(cv, 60, 46, "2", "竖屏全局框架 · 切页手势与 PageIndicator",
                    "手势仲裁三层、方向判定与死区、跟手与松手、动效参数、点状 / 分段指示器、切页期间状态与导航模型")

    # ---- 仲裁 ----
    c1 = card(cv, 60, y, 940, 580, "手势仲裁优先级（S2 §5.1）—— 高 → 低")
    for i, (lv, nm, desc, col) in enumerate([
            ("1", "控件内手势", "按钮点击、进度条拖动、Sheet 内滚动、拖拽柄、语音键按下", ACC),
            ("2", "页面内容手势", "歌词上下滚动", GRN),
            ("3", "导航手势", "左右滑切页", AMB)]):
        yy = c1 + i * 62
        cv.rrect(80, yy, 900, 54, 10, fill=BG, outline=LINE, width=1)
        cv.circle(110, yy + 27, 15, fill=col)
        cv.text(110, yy + 27, lv, 14, "#FFFFFF", True, "mm")
        cv.text(140, yy + 27, nm, 13, INK, True, "lm")
        cv.text(300, yy + 27, desc, 12, SUB, False, "lm")
    e1 = c1 + 3 * 62 + 6
    for i, t in enumerate([
            "触摸起点落在可交互控件上 → 该控件先消费它声明的手势类型，未被声明的类型继续向下传递",
            "控件未命中（或该手势类型未被控件消费）→ 进入方向判定",
            "一次触摸周期内只锁定一个方向，锁定后不再改变"]):
        cv.text(80, e1 + 14 + i * 22, "· " + t, 12, INK, False, "lm")
    e1a = e1 + 14 + 3 * 22 + 12
    cv.rrect(80, e1a, 900, 84, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(96, e1a + 22, "「tap 归控件，swipe 归导航」", 13, AMB, True, "lm")
    cv.text(96, e1a + 44, "consume: tap 只表示点击被控件吃掉，横向滑动照常切页。", 12, INK, False, "lm")
    cv.text(96, e1a + 64, "只有 consume: all 才连滑动一起吞掉。切页是 v1 高频动作，", 12, INK, False, "lm")
    cv.text(96, e1a + 80, "任何大面积控件都不允许用 consume: all 把它挡掉。", 12, INK, False, "lm")
    cv.table(80, e1a + 104, [("consume", 0.9), ("语义", 2.2), ("典型控件", 2.0)], [
        ["tap", "只消费点击；横向 / 纵向滑动继续下传", "指令 tile、日志行、额度卡、封面"],
        ["all", "消费全部手势；切页与内容滚动都被挡", "语音键、拖拽柄、进度条、Sheet 内容"],
        ["none", "不消费；手势全部下传", "纯展示文本、状态句、标题"],
    ], width=900, size=12, row_h=26)

    # ---- 方向判定 ----
    c2 = card(cv, 1000, y, 940, 580, "方向判定与死区（S2 §5.2）")
    cx, cy, r = 1300, c2 + 200, 150
    cv.circle(cx, cy, r, fill="#FFFFFF", outline=LINE, width=1)
    import math
    for deg in (0, 30, 60, 90):
        rad = math.radians(deg)
        cv.line(cx, cy, cx + r * math.cos(rad), cy - r * math.sin(rad), TER, 1)
    cv.poly([(cx, cy)] + [(cx + r * math.cos(math.radians(a)), cy - r * math.sin(math.radians(a)))
                          for a in range(0, 31)], fill=soft("#FFFFFF", ACC, 0.22))
    cv.poly([(cx, cy)] + [(cx + r * math.cos(math.radians(a)), cy - r * math.sin(math.radians(a)))
                          for a in range(30, 61)], fill=soft("#FFFFFF", TER, 0.30))
    cv.poly([(cx, cy)] + [(cx + r * math.cos(math.radians(a)), cy - r * math.sin(math.radians(a)))
                          for a in range(60, 91)], fill=soft("#FFFFFF", GRN, 0.22))
    cv.circle(cx, cy, r, outline=LINE, width=1)
    cv.text(cx + 100, cy - 24, "≤ 30°", 13, ACC, True, "lm")
    cv.text(cx + 100, cy - 6, "横向 → 切页", 12, ACC, False, "lm")
    cv.text(cx + 78, cy - 80, "30°–60°", 13, SUB, True, "lm")
    cv.text(cx + 78, cy - 62, "死区 · 不判定", 12, SUB, False, "lm")
    cv.text(cx + 16, cy - 130, "≥ 60°", 13, GRN, True, "lm")
    cv.text(cx + 16, cy - 112, "纵向 → 内容手势", 12, GRN, False, "lm")
    cv.line(cx, cy, cx + r, cy, INK, 2)
    cv.text(cx - 16, cy + 16, "水平轴", 12, SUB, False, "rm")
    cv.text(cx, cy + r + 18, "左半区镜像对称；判定只看角度，不看方向", 12, SUB, False, "mm")
    cv.rrect(1500, c2 + 40, 420, 130, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(1516, c2 + 64, "为什么要有死区", 13, AMB, True, "lm")
    cv.text(1516, c2 + 90, "拇指起手角度常落在 30°–60°。", 12, INK, False, "lm")
    cv.text(1516, c2 + 112, "二值判定会把斜向滑动一律判成纵向，", 12, INK, False, "lm")
    cv.text(1516, c2 + 134, "导致切页丢失。死区把这一段交还给用户，", 12, INK, False, "lm")
    cv.text(1516, c2 + 156, "由后续位移自行归入横向或纵向。", 12, INK, False, "lm")
    e2 = cy + r + 46
    kv_rows(cv, 1020, e2, 900, [
        ("判定阈值", "位移 ≥ 24du"),
        ("横向容差", "与水平轴夹角 ≤ 30° → 判为横向"),
        ("纵向容差", "与水平轴夹角 ≥ 60° → 判为纵向"),
        ("死区", "夹角落在 30°–60° 之间 → 不判定，继续等待"),
        ("锁定", "判定为横向或纵向后锁定方向，本次触摸不再改变"),
    ], row_h=28, key_w=0.22)

    # ---- 跟手与动效 ----
    y2 = y + 600
    c3 = card(cv, 60, y2, 940, 620, "跟手与松手判定（S2 §5.3）与动效参数（§5.4）")
    e3 = cv.table(80, c3, [("阶段", 0.8), ("行为", 4.6)], [
        ["跟手", "页面容器 1:1 跟随手指横向平移，无动画、无延迟"],
        ["松手判定", "满足任一即切页：① 横向位移 ≥ 屏宽 × 0.35 = 92du ② 横向速度 ≥ 600 du/s"],
        ["未满足", "回弹到原页"],
        ["边界", "第 1 页右滑 / 末页左滑：跟手但带阻尼，实际位移 × 0.3；松手必定回弹"],
    ], width=900, size=12, row_h=30)
    cv.text(80, e3 + 18, "速度计算：取松手前 80ms 窗口内的平均速度，避免单点采样抖动。", 12, SUB, False, "lm")
    e3b = cv.table(80, e3 + 44, [("场景", 2.2), ("时长", 0.8), ("曲线", 1.2), ("说明", 2.2)], [
        ["切页（提交）", "300ms", "spring", "目标页从当前偏移滑到位"],
        ["回弹（未提交）", "300ms", "spring", "回到原页"],
        ["边界阻尼回弹", "300ms", "spring", "从阻尼位置回到边缘"],
        ["PageIndicator 胶囊变形", "300ms", "standard", "宽度 6du ↔ 16du"],
        ["PageIndicator 颜色", "250ms", "fade", "text-tertiary ↔ text-primary"],
    ], width=900, size=12, row_h=28)
    cv.rrect(80, e3b + 16, 900, 56, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e3b + 34, "跟手期间 PageIndicator 连续插值：胶囊宽度与颜色按拖动进度在两页之间插值，不跳变。",
            12, INK, False, "lm")
    cv.text(96, e3b + 54, "w₀ = 16 − 10p，w₁ = 6 + 10p，总宽恒 30du。", 12, ACC, True, "lm")
    cv.table(80, e3b + 88, [("曲线", 0.8), ("参数", 2.4), ("用途", 2.2)], [
        ["spring", "阻尼 0.85 · 质量 1.0 · 刚度 180", "切页、回弹、Sheet 展开收起"],
        ["standard", "cubic-bezier(0.2, 0.0, 0.0, 1.0)", "档位切换、高度变化、指示器变形"],
        ["fade", "线性 opacity", "颜色 / 文案切换，不带位移"],
    ], width=900, size=12, row_h=26)

    # ---- PageIndicator ----
    c4 = card(cv, 1000, y2, 940, 620, "PageIndicator（S2 §6）—— 点状 20du 带 / 分段 32du 带")
    for i, (nm, pages, band) in enumerate([("2 页 · 点状", 2, 20), ("3 页 · 点状", 3, 20),
                                           ("4 页 · 分段", 4, 32)]):
        yy = c4 + i * 116
        cv.text(1020, yy + 12, nm, 13, INK, True, "lm")
        cv.rrect(1020, yy + 26, 400, band + 44, 8, fill=BG, outline=LINE, width=1)
        if band == 20:
            total = 16 + 8 * (pages - 1) + 6 * (pages - 1)
            x0 = 1220 - total * 1.6 / 2
            for p in range(pages):
                px = x0 + p * 24 * 1.6
                if p == 0:
                    cv.rrect(px, yy + 26 + 21, 16 * 1.6, 6 * 1.6, 5, fill=INK)
                else:
                    cv.circle(px + 3 * 1.6, yy + 26 + 21 + 5, 3 * 1.6, fill=TER)
        else:
            cv.text(1220, yy + 26 + 18, "工作台", 11 * 1.6, INK, True, "mm")
            x0 = 1220 - 60 * 1.6
            for p in range(4):
                px = x0 + p * 24 * 1.6
                if p == 0:
                    cv.rrect(px, yy + 26 + 44, 16 * 1.6, 6 * 1.6, 5, fill=INK)
                else:
                    cv.circle(px + 3 * 1.6, yy + 26 + 44 + 5, 3 * 1.6, fill=TER)
        cv.text(1440, yy + 46, "带高 %ddu · 总宽 %s" % (
            band, "30du" if pages == 2 else ("44du" if pages == 3 else "4 点")), 12, SUB, False, "lm")
    e4 = c4 + 3 * 116 + 6
    kv_rows(cv, 1020, e4, 900, [
        ("位置 / 带高", "状态栏正下方，水平居中；点状 20du（指示器 6du 高，上下各 7du）"),
        ("当前页 / 其他页", "16 × 6du 胶囊（圆角 999）/ 6 × 6du 圆点；间距 8du"),
        ("着色", "当前页 text-primary；其他页 text-tertiary；背景透明"),
        ("分段（4 页）", "上行页名 label 11du/500 字距 0.5du 居中最多 4 字；下行 4 个指示点；行间距 6du"),
        ("交互与归属", "点击不响应、手势不响应；框架 chrome 独占，页面不可创建（lint L13）；订阅 low"),
    ], row_h=28, key_w=0.24)

    # ---- 切页期间 + 导航模型 ----
    y3 = y2 + 640
    c5 = card(cv, 60, y3, 1880, 340, "切页期间的状态处理（S2 §5.5）与导航模型（§5.6）")
    e5 = cv.table(80, c5, [("项", 0.9), ("规则", 3.6)], [
        ["并发手势", "切页过程中（跟手 + 动画）不响应新的切页手势"],
        ["动画未完成时再次切页", "忽略，直到动画结束"],
        ["数据", "切页不丢失任何页面数据（State Store 保留）"],
        ["后台任务", "切页不打断正在进行的 Agent 执行与音频播放"],
        ["生命周期", "切页完成后：离页 onPageHidden，目标页 onPageShown"],
        ["页面预加载", "目标页在切页动画开始时构建（300ms 内完成），避免动画后空白"],
    ], width=900, size=12, row_h=28)
    e5b = cv.table(1020, c5, [("项", 1.2), ("值", 3.4)], [
        ["页数上限", "4（框架能力）"],
        ["页序", "由页面契约 nav.order 决定"],
        ["v1 竖屏页序", "0 = workbench（工作台）、1 = playing（正在播放）—— 共 2 页"],
        ["空槽位", "页数 < 4 时不显示空槽（v1 只有 2 页）"],
        ["分组", "nav.group 预留，v1 不使用"],
        ["v1.1 计划", "library / settings 交付；指示器切分段 32du 带，内容区全部 −12du"],
    ], width=900, size=12, row_h=28)
    cv.rrect(1020, e5b + 14, 900, 60, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(1036, e5b + 34, "v1 只交付 2 页 → 点状指示器、20du 带，内容区 848du / 895du 成立。",
            12, AMB, True, "lm")
    cv.text(1036, e5b + 54, "S3 的全部几何数值都按此计算；v1.1 切分段后需重算填充阶梯。", 12, SUB, False, "lm")

    return cv.save(os.path.join(OUT, "s2-03-paging-v2.png"))


# -*- coding: utf-8 -*-
# =====================================================================
# s2-04  覆盖层
# =====================================================================
def s2_04():
    cv = Canvas(2000, 2000)
    y = title_block(cv, 60, 46, "2", "竖屏全局框架 · 覆盖层",
                    "五层层级顺序、Toast 四型与带高、StatusBanner 两型、Sheet 形态与关闭路径、覆盖层 API 与禁止项")

    # ---- 层级剖面 ----
    c1 = card(cv, 60, y, 880, 960, "层级顺序（S2 §7.1）—— 自下而上")
    k = 0.90
    d = Device(cv, 100, c1 + 16, k)
    d.frame()
    d.chrome("09:41", page=0)
    cv.tint(d.X(0), d.Y(60), d.L(262), d.L(848), SUB, 0.05)
    bx, by, bw, bh = d.X(20), d.Y(60), d.L(222), d.L(44)
    cv.rrect(bx, by, bw, bh, d.L(12), fill="#FFE9E7", outline="#FFC7C7", width=1)
    cv.circle(bx + d.L(26), by + bh / 2, d.L(9), outline=RED, width=2)
    cv.text(bx + d.L(44), by + bh / 2, "Agent 连接异常", d.f(13), INK, False, "lm")
    cv.text(bx + bw - d.L(16), by + bh / 2, "重试", d.f(11), RED, True, "rm")
    tx, ty, tw, th = d.X(20), d.Y(112), d.L(222), d.L(40)
    cv.rrect(tx, ty, tw, th, d.L(12), fill="#FFFFFF", outline=LINE, width=1)
    cv.circle(tx + d.L(26), ty + th / 2, d.L(8), outline=AMB, width=2)
    cv.text(tx + d.L(44), ty + th / 2, "本月额度仅剩 12%", d.f(13), INK, False, "lm")
    cv.tint(d.X(0), d.Y(40), d.L(262), d.L(888), "#000000", 0.30)
    sx, sy, sw, sh = d.X(0), d.Y(928 - 320), d.L(262), d.L(320)
    cv.rrect(sx, sy, sw, sh, d.L(20), fill="#FFFFFF")
    cv.rect(sx, sy + sh - d.L(20), sw, d.L(20), fill="#FFFFFF")
    cv.rrect(sx + (sw - d.L(36)) / 2, sy + d.L(8), d.L(36), d.L(4), 2, fill="#00000029")
    cv.text(sx + d.L(20), sy + d.L(32), "本月额度", d.f(15), INK, True, "lm")
    cv.text(sx + sw - d.L(20), sy + d.L(32), "68%", d.f(11), SUB, False, "rm")
    cv.line(sx + d.L(20), sy + d.L(48), sx + sw - d.L(20), sy + d.L(48), LINE, 1)
    for i, (a, b) in enumerate([("12-09", "320 点"), ("12-08", "280 点"), ("12-07", "410 点")]):
        cv.text(sx + d.L(20), sy + d.L(74) + i * d.L(32), a, d.f(13), INK, False, "lm")
        cv.text(sx + sw - d.L(20), sy + d.L(74) + i * d.L(32), b, d.f(11), SUB, False, "rm")
    bwid = (sw - d.L(40) - d.L(12)) / 2
    for i, (lb, pr) in enumerate([("取消", False), ("知道了", True)]):
        bxx = sx + d.L(20) + i * (bwid + d.L(12))
        cv.rrect(bxx, sy + sh - d.L(16) - d.L(48), bwid, d.L(48), d.L(12),
                 fill=ACC if pr else soft("#F5F5F7", "#000000", 0.06))
        cv.text(bxx + bwid / 2, sy + sh - d.L(16) - d.L(24), lb, d.f(13),
                "#FFFFFF" if pr else INK, True, "mm")
    cv.rrect(d.X(0), d.Y(0), d.L(262), d.L(40), d.L(28), outline=ACC, width=2)
    lx = d.X(262) + 34
    layers = [("5", "状态栏", "始终最上，不被任何覆盖层遮挡", ACC),
              ("4", "Sheet 遮罩 + Sheet", "覆盖（模态）· 唯一覆盖型", RED),
              ("3", "Toast", "推挤：内容区顶边再下移 48du 单行 / 64du 双行", AMB),
              ("2", "StatusBanner", "推挤：内容区顶边下移 44du", GRN),
              ("1", "页面内容", "归页面所有，尺寸由框架给出", SUB)]
    for i, (lv, nm, desc, col) in enumerate(layers):
        ly = c1 + 40 + i * 124
        cv.rrect(lx, ly, 12, 60, 4, fill=col)
        cv.circle(lx + 40, ly + 18, 13, fill=col)
        cv.text(lx + 40, ly + 18, lv, 13, "#FFFFFF", True, "mm")
        cv.text(lx + 62, ly + 18, nm, 13, INK, True, "lm")
        cv.text(lx + 24, ly + 46, desc, 12, SUB, False, "lm")
    e1 = c1 + 16 + 928 * k + 18
    cv.rrect(100, e1, 800, 60, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(116, e1 + 20, "核心原则：Toast 与 StatusBanner 一律推挤，绝不覆盖", 12, RED, True, "lm")
    cv.text(116, e1 + 40, "状态胶囊、额度数字随时要看，不能被 2 秒的提示挡住；Sheet 是唯一覆盖型，且不遮挡状态栏。",
            12, INK, False, "lm")

    # ---- Toast ----
    c2 = card(cv, 960, y, 980, 960, "Toast（S2 §7.2）—— 四型、尺寸与带高")
    toasts = [("success", "已授权", None, None, "2000ms · 自动消失"),
              ("info", "已加入待发送队列", None, None, "2000ms · 自动消失"),
              ("warn", "本月额度仅剩 12%", None, None, "4000ms · 自动消失"),
              ("error", "发送失败", "网络不可达，请稍后重试", "知道了", "常驻 · 点动作后 150ms 淡出")]
    ty = c2
    for kind, txt, sub, act, dur in toasts:
        h = 56 if sub else 40
        toast_panel(cv, 980, ty, 760, kind, txt, sub, act)
        cv.text(980, ty + h + 16, "%s · %s" % (kind, dur), 12, SUB, False, "lm")
        cv.text(1900, ty + h / 2, "高 %ddu" % h, 13, ACC, True, "rm")
        ty += h + 46
    e2 = ty + 6
    e2 = cv.table(980, e2, [("项", 1.0), ("值", 3.4)], [
        ["位置", "顶边 = 当前顶部 chrome 底边 + 8du；无 Banner 时 y = 68du，有 Banner 时 y = 112du"],
        ["Toast 带高", "Toast 高 + 8du → 单行 48du / 双行 64du"],
        ["最大宽 / 圆角", "屏宽 − 40du = 222du / 12du（radius.control）"],
        ["内边距 / 图标", "左右 16du / 图标 16du，距文案 8du"],
        ["文案", "body 14du / 400；单行 1 行、双行 2 行，超出省略号"],
        ["底色 / 投影", "bg.elevated + 磨砂（模糊 20du，0.60–0.72）/ shadow.card"],
        ["堆叠与替换", "最多 1 条；旧条 150ms 淡出 → 新条 250ms 淡入 + 自上方 8du 滑入"],
        ["同类合并", "同类型同文案的重复 Toast 只刷新时长，不重新入场"],
    ], width=900, size=12, row_h=28)
    cv.rrect(980, e2 + 16, 900, 96, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(996, e2 + 38, "带高为什么是「Toast 高 + 8du」", 12, AMB, True, "lm")
    cv.text(996, e2 + 60, "Toast 上下都要留 8du 呼吸。若带高固定 48du，双行 Toast（56du）会向下溢出 8du、",
            12, INK, False, "lm")
    cv.text(996, e2 + 80, "压住内容区第一行 —— 与「推挤不覆盖」直接矛盾。", 12, INK, False, "lm")
    cv.text(996, e2 + 100, "交互：success / info / warn 不可点、不消费手势（横向滑动照常切页）。", 12, SUB, False, "lm")
    cv.table(980, e2 + 130, [("阶段", 0.8), ("时长", 1.2), ("动效", 3.0)], [
        ["入场", "250ms", "淡入 + 自上方 8du 滑入（ease-out）"],
        ["停留", "2000 / 4000ms / 常驻", "无动效；同类重复只刷新时长"],
        ["替换", "150ms + 250ms", "旧条先淡出，新条再入场，不同时在场"],
        ["退场", "150ms", "淡出；error 型由动作按钮触发"],
    ], width=900, size=12, row_h=26)

    # ---- StatusBanner + Sheet 结构 ----
    y2 = y + 980
    c3 = card(cv, 60, y2, 880, 820, "StatusBanner（§7.3）与 Sheet 结构（§7.4）")
    banner_panel(cv, 80, c3, 840, "error", "Agent 连接异常", "重试")
    cv.text(80, c3 + 62, "error · pill.error 底 · error 图标 · 常驻 + 「重试」", 12, SUB, False, "lm")
    banner_panel(cv, 80, c3 + 84, 840, "pending", "正在重连…", "取消")
    cv.text(80, c3 + 146, "pending · pill.pending 底 · warning 图标 · 常驻 + 「取消」", 12, SUB, False, "lm")
    e3 = cv.table(80, c3 + 172, [("项", 1.0), ("值", 3.2)], [
        ["高 / 宽 / 圆角", "44du 固定 / 222du（左右边距 20du）/ 12du"],
        ["内边距 / 图标", "16du / 图标 20du，距文案 8du"],
        ["文案 / 动作", "body 14du 单行省略 / 可选最多 1 个，label 11du，点击区 ≥ 44×44du"],
        ["数量与优先级", "最多 1 条；error > pending"],
        ["关闭", "不可滑动关闭、不可点空白关闭；只能通过动作按钮或条件解除"],
        ["手势", "吞掉自身区域内所有手势（不切页）"],
        ["出现 / 消失", "高度 0 ↔ 44du，300ms standard；文案 250ms fade；触发 onFrameChanged"],
    ], width=840, size=12, row_h=28)
    cv.text(80, e3 + 24, "Sheet 结构（无 ✕ 关闭按钮）", 13, INK, True, "lm")
    sx, sy, sw, sh = 80, e3 + 44, 540, 250
    cv.shadow(sx, sy, sw, sh, 20, blur=22, dy=-4, opacity=0.10)
    cv.rrect(sx, sy, sw, sh, 20, fill="#FFFFFF")
    cv.rect(sx, sy + sh - 20, sw, 20, fill="#FFFFFF")
    cv.rrect(sx + (sw - 36) / 2, sy + 8, 36, 4, 2, fill="#00000029")
    cv.text(sx + 20, sy + 32, "Agent 状态", 17, INK, True, "lm")
    cv.text(sx + sw - 20, sy + 32, "执行中", 12, SUB, False, "rm")
    cv.line(sx + 20, sy + 48, sx + sw - 20, sy + 48, LINE, 1)
    for i, (a, b) in enumerate([("生成摘要", "1.2s"), ("提取待办", "0.8s"), ("同步日程", "0.4s")]):
        cv.text(sx + 20, sy + 72 + i * 30, a, 14, INK, False, "lm")
        cv.text(sx + sw - 20, sy + 72 + i * 30, b, 12, SUB, False, "rm")
    bw = (sw - 40 - 12) / 2
    for i, (lb, pr) in enumerate([("取消任务", False), ("知道了", True)]):
        bxx = sx + 20 + i * (bw + 12)
        cv.rrect(bxx, sy + sh - 16 - 48, bw, 48, 12,
                 fill=ACC if pr else soft("#F5F5F7", "#000000", 0.06))
        cv.text(bxx + bw / 2, sy + sh - 16 - 24, lb, 14, "#FFFFFF" if pr else INK, True, "mm")
    for i, t in enumerate(["拖拽柄 36×4du，距顶 8du", "标题 headline 17/600",
                           "右侧胶囊 / 计数 label 11du", "发丝线 1du（line.strong）",
                           "内容区（可滚动）", "底部动作区，按钮高 48du"]):
        cv.text(sx + sw + 20, sy + 18 + i * 30, "· " + t, 12, RED, False, "lm")
    cv.text(80, sy + sh + 22, "关闭只有两条路：下拉拖拽柄收起、点遮罩关闭。", 12, RED, True, "lm")
    cv.text(80, sy + sh + 44, "待授权 Sheet 是唯一例外 —— 两条路都封死，只能选「允许」或「拒绝」。",
            12, SUB, False, "lm")

    # ---- Sheet 规则 + API ----
    c4 = card(cv, 960, y2, 980, 820, "Sheet 形态、动效与规则（S2 §7.4）+ 覆盖层 API（§7.5）")
    e4 = cv.table(980, c4, [("项", 1.1), ("值", 3.6)], [
        ["位置 / 圆角", "底部贴边 / 顶部 20du（radius.card），底部贴边无圆角"],
        ["高度", "按内容自适应，夹在 [200du, 0.6 屏高]；B 板上限 557du，A 板 585du"],
        ["拖拽柄", "36 × 4du，居中，距顶 8du，色 line.strong"],
        ["底色 / 投影", "bg.frosted + backdrop blur 20du + shadow.sheet（y=−4du blur=24du opacity=0.12）"],
        ["遮罩", "bg.scrim，仅覆盖状态栏以下区域；点击遮罩关闭（待授权 Sheet 除外）"],
        ["展开 / 收起", "300ms spring（从底部滑入 + 遮罩淡入）/ 300ms standard"],
        ["下拉收起阈值", "位移 ≥ 96du 或速度 ≥ 600 du/s；未达阈值 300ms spring 回弹"],
        ["内容滚动", "Sheet 内上下滚动优先于拖拽收起；仅当内容已在顶部且继续下拉时才触发收起"],
        ["模态与堆叠", "Sheet 打开时禁用导航切页手势；最多 1 个 Sheet，不可叠加；页面内容区不重排"],
        ["不遮挡状态栏", "Sheet 顶边最低不低于 y = 40du + 屏高 × 0.4"],
    ], width=900, size=12, row_h=28)
    cv.text(980, e4 + 18, "高度公式：12（柄区）+ 44（标题行）+ 1（发丝线）+ 内容 + 16 + 48（按钮）+ 20（下内边距）",
            12, ACC, True, "lm")
    cv.text(980, e4 + 38, "无底部按钮的 Sheet 去掉 16 + 48。五个具体 Sheet 的高度见 S5 §5.2–§5.6。",
            12, SUB, False, "lm")
    formula(cv, 980, e4 + 60, [
        "void ui_overlay_toast(ui_toast_type_t type, const char *text);",
        "",
        "void ui_overlay_banner(ui_banner_type_t type, const char *text,",
        "                       const char *action_label, ui_action_t on_action);",
        "void ui_overlay_clear_banner(void);",
        "",
        "void ui_overlay_sheet(const ui_sheet_config_t *cfg);",
        "void ui_overlay_close_sheet(void);",
    ], 900, title="覆盖层 API（页面唯一入口）")
    e4b = e4 + 60 + 44 + 8 * 26 + 20
    cv.rrect(980, e4b, 900, 132, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(996, e4b + 22, "禁止项", 13, RED, True, "lm")
    for i, t in enumerate(["页面不得自建 Toast / StatusBanner / Sheet 容器（lint L13、L14）",
                           "页面不得自建任何弹窗或遮罩",
                           "页面不得直接修改内容区尺寸来「腾位置」—— 只能通过覆盖层 API"]):
        cv.text(996, e4b + 48 + i * 24, "· " + t, 12, INK, False, "lm")
    cv.text(996, e4b + 116, "框架在 Banner / Toast 出现与消失、形态切换时回调 onFrameChanged(frame)。",
            12, SUB, False, "lm")

    return cv.save(os.path.join(OUT, "s2-04-overlays-v2.png"))


# -*- coding: utf-8 -*-
# =====================================================================
# s3-01  工作台解剖与元素几何
# =====================================================================
def s3_01():
    cv = Canvas(2000, 2260)
    y = title_block(cv, 60, 46, "3", "工作台 · 布局 · 元素几何",
                    "八个元素的坐标与尺寸、十行几何表、状态胶囊 / 状态句 / 进度条规则、额度卡与日志卡内部结构")

    # ---- 解剖图 ----
    c1 = card(cv, 60, y, 940, 1080, "工作台解剖（S3 §2 / §3 / §5）—— B 板 · 4 指令 · 2 行状态句 · 5 条日志")
    wb = Workbench(cv, 100, c1 + 16, 1.0, cmds=4)
    wb.page(n=5, extra=0)
    ax = wb.X(262) + 30
    items = [
        (76, "①", "标题行", "32du · 标题 title 22/600 左，状态胶囊右", ACC),
        (132, "②", "状态句", "20 或 40du · body 14/400 · 最多 2 行", ACC),
        (188, "③", "进度条", "4du · 槽位始终保留（空轨道）", ACC),
        (300, "④", "额度卡", "144 + extra du · 圆角 20 · 内边距 16", ACC),
        (552, "⑤", "日志卡", "52 + 32n du · n = 0 时整卡隐藏", ACC),
        (596, "⑥", "快捷指令网格", "rows × tileH + (rows−1) × 12 · 2 列", GRN),
        (800, "⑦", "语音提示行", "24du · caption 12/400 · 居中", GRN),
        (866, "⑧", "语音键", "120du 正圆 · 图标 40du · 底边贴底", GRN),
    ]
    for cy_du, no, nm, desc, col in items:
        ly = wb.Y(cy_du)
        cv.line(wb.X(262) + 6, ly, ax - 10, ly, col, 1)
        cv.circle(wb.X(262) + 6, ly, 2.5, fill=col)
        cv.circle(ax + 12, ly, 12, fill=col)
        cv.text(ax + 12, ly, no, 13, "#FFFFFF", True, "mm")
        cv.text(ax + 32, ly - 9, nm, 13, INK, True, "lm")
        cv.text(ax + 32, ly + 10, desc, 12, SUB, False, "lm")
    cv.dim_v(wb.X(262) + 14, wb.Y(0), wb.Y(40), "40", SUB, size=11, left=False)
    cv.dim_v(wb.X(262) + 14, wb.Y(40), wb.Y(60), "20", SUB, size=11, left=False)
    cv.dim_v(wb.X(262) + 14, wb.Y(908), wb.Y(928), "20", SUB, size=11, left=False)
    e1 = c1 + 16 + 928 + 18
    cv.rrect(100, e1, 860, 44, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(116, e1 + 22, "信息区高 infoH = 内容区 848 − 操作区 324 − 区间距 16 = 508du（4 指令）",
            12, INK, True, "lm")

    # ---- 十行几何表 + 三元素规则 ----
    c2 = card(cv, 1000, y, 940, 1080, "十行元素几何表（§3.1 / §5）与标题行、状态句、进度条规则")
    e2 = cv.table(1020, c2, [("#", 0.3), ("元素", 1.3), ("上间距", 0.8), ("高度", 1.5), ("底边（累计）", 1.5)], [
        ["①", "标题行", "0", "32du", "32"],
        ["②", "状态句", "12du", "statusH = 20 或 40du", "44 + statusH"],
        ["③", "进度条", "16du", "4du", "64 + statusH"],
        ["④", "额度卡", "16du", "144 + extra du", "224 + statusH + extra"],
        ["⑤", "日志卡", "16du", "52 + 32n du（n=0 隐藏）", "292 + statusH + extra + 32n"],
        ["⑥", "上内边距", "—", "24du", "操作区顶 + 24"],
        ["⑦", "快捷指令网格", "—", "rows × tileH + (rows−1) × 12", "—"],
        ["⑧", "语音提示行", "—", "24du", "—"],
        ["⑨", "语音键", "—", "120du", "操作区底"],
    ], width=900, size=12, row_h=27)
    cv.text(1020, e2 + 18, "内容总高 = 292 + statusH + extra + 32n；操作区 opH = 24 + tilesH + 24 + 120。",
            12, ACC, True, "lm")
    e2b = kv_rows(cv, 1020, e2 + 40, 900, [
        ("胶囊高度 / 圆角", "24du / 999（胶囊）"),
        ("内边距", "左右 10du"),
        ("内容", "脉冲点 6du 圆 + 间距 8du + 文字 caption 12du / 500"),
        ("宽度", "自适应内容；无文字时退化为 24×24du 圆点"),
        ("文字上限", "4 字（如「待授权」），超出省略号"),
        ("垂直对齐", "标题与胶囊各自在 32du 内垂直居中"),
    ], row_h=27, key_w=0.30)
    e2c = kv_rows(cv, 1020, e2b + 18, 900, [
        ("状态句字号", "body 14du / 400，行高 20du"),
        ("行数与高度", "最多 2 行；1 行 = 20du，2 行 = 40du（statusH 随之变化）"),
        ("着色", "状态词（首行前缀）text.secondary；任务描述 text.primary"),
        ("宽度", "222du（占满内容宽）"),
        ("展开", "点击展开为 Sheet 查看完整文本（S5）"),
    ], row_h=27, key_w=0.30)
    e2d = kv_rows(cv, 1020, e2c + 18, 900, [
        ("进度条高度 / 圆角", "4du / 2du，宽度 222du"),
        ("轨道 / 填充", "skeleton 色 / accent.base"),
        ("确定进度", "填充宽度 = 进度百分比，变化 300ms standard"),
        ("不确定进度", "24du 宽的填充块循环滑动，周期 1.2s"),
        ("槽位", "始终保留：未执行时显示空轨道，不隐藏、不塌陷"),
    ], row_h=27, key_w=0.30)
    cv.rrect(1020, e2d + 14, 900, 60, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(1036, e2d + 34, "为什么槽位不塌陷：进度条出现 / 消失会让下方额度卡、日志卡整体上下跳 20du。",
            12, AMB, True, "lm")
    cv.text(1036, e2d + 54, "口播器是「看一眼就知道在干什么」的设备，布局抖动比 20du 空白更伤。",
            12, INK, False, "lm")
    cv.rrect(1020, e2d + 90, 900, 96, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1036, e2d + 112, "292 的来源：32（标题行）+ 12 + 16 + 4（进度条）+ 16 + 144（额度卡）+ 16 + 52（日志卡固定部分）。",
            12, INK, True, "lm")
    cv.text(1036, e2d + 134, "statusH / extra / 32n 是运行时变量，其余七项全是常量——常量部分永不随配置变化。",
            12, INK, False, "lm")
    cv.text(1036, e2d + 156, "这也是「底边」可以写成累计式的原因：每一行的上间距都是固定值。",
            12, SUB, False, "lm")

    # ---- 额度卡内部 ----
    y2 = y + 1100
    c3 = card(cv, 60, y2, 940, 980, "④ 额度卡内部结构（§3.5）—— 144 + extra du")
    qx, qy, qw, qh = 90, c3 + 16, 444, 288
    cv.shadow(qx, qy, qw, qh, 40, blur=24, dy=6, opacity=0.08)
    cv.rrect(qx, qy, qw, qh, 40, fill="#FFFFFF")
    cv.text(qx + 32, qy + 32 + 16, "本月额度", 24, SUB, True, "lm")
    cv.text(qx + qw - 32, qy + 32 + 16, "剩余 4,280", 24, TER, False, "rm")
    cv.text(qx + 32, qy + 32 + 16 + 16 + 40, "68%", 68, INK, True, "lm")
    by = qy + 32 + 32 + 16 + 80 + 24
    for i in range(12):
        cv.rrect(qx + 32 + i * 32, by, 24, 16, 4,
                 fill=ACC if i < 8 else alpha_on("#F5F5F7", "#00000014"))
    cv.text(qx + 32, by + 16 + 24 + 16, "已用 5,720 / 总额 10,000", 24, TER, False, "lm")
    for ry, rh, lb, col in [
            (qy + 32, 32, "行 1 · 16du", SUB),
            (qy + 32 + 32 + 16, 80, "行 2 · 40du", SUB),
            (qy + 32 + 32 + 16 + 80 + 24, 16, "行 3 · 8du", SUB),
            (qy + 32 + 32 + 16 + 80 + 24 + 16 + 24, 32, "行 4 · 16du", SUB)]:
        cv.dim_v(qx + qw + 24, ry, ry + rh, lb.split(" · ")[1], col, size=11, left=False)
        cv.text(qx + qw + 96, ry + rh / 2, lb.split(" · ")[0], 12, INK, True, "lm")
    box(cv, 700, qy, 280, 110, [
        "点击：",
        "整卡可点击 → 额度详情 Sheet",
        "低额度：",
        "已用 ≥ 80% → 段与百分比转琥珀",
    ])
    cv.rrect(80, qy + qh + 16, 900, 96, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, qy + qh + 38, "弹性：extra ∈ [0, 48]，均分到行 1/2、2/3、3/4 三处行间距", 12, INK, True, "lm")
    cv.text(96, qy + qh + 60, "8 → 8 + extra/3，12 → 12 + extra/3，12 → 12 + extra/3。", 12, ACC, True, "lm")
    cv.text(96, qy + qh + 82, "卡片观感不变，只是更透气；上限 192du。", 12, SUB, False, "lm")
    e3 = cv.table(80, qy + qh + 128, [("项", 0.32), ("值", 2.2)], [
        ["圆角 / 背景", "20du / bg.card + shadow.card"],
        ["内边距", "16du，内容宽 190du"],
        ["行 1", "「本月额度」caption 12/500 secondary；右「剩余 4,280」caption 12/400 tertiary tabular"],
        ["行 2", "「68%」mega 34/600 primary tabular"],
        ["行 3", "12 段刻度条 8du"],
        ["行 4", "「已用 5,720 / 总额 10,000」caption 12/400 tertiary tabular"],
        ["合计", "16 + 16 + 8 + 40 + 12 + 8 + 12 + 16 + 16 = 144du"],
        ["段数 / 段宽", "12 段（每段 1/12 ≈ 8.33%）/ 12du"],
        ["段间距 / 总宽", "4du / 12×12 + 11×4 = 188du（左对齐，右侧余 2du）"],
        ["段高 / 圆角", "8du / 2du"],
        ["已用 / 未用", "accent.base / skeleton"],
        ["低额度", "已用 ≥ 80% 时已用段与百分比转 state.pending（琥珀）"],
    ], width=900, size=12, row_h=27)
    cv.rrect(80, e3 + 16, 900, 88, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e3 + 38, "额度卡是信息区唯一允许弹性伸缩的卡片：日志卡靠「条数」伸缩，状态句靠「行数」伸缩。",
            12, INK, True, "lm")
    cv.text(96, e3 + 60, "extra 只加行间距、不加行高，因此 68% 的大字号与刻度条永远在同一位置。",
            12, INK, False, "lm")
    cv.text(96, e3 + 82, "点击整卡展开额度详情 Sheet（S5）；Sheet 内才允许滚动。", 12, SUB, False, "lm")

    # ---- 日志卡内部 ----
    c4 = card(cv, 1000, y2, 940, 980, "⑤ 日志卡内部结构（§3.6）—— 52 + 32n du")
    lx, ly, lw, lh = 1030, c4 + 16, 444, 296
    cv.shadow(lx, ly, lw, lh, 40, blur=24, dy=6, opacity=0.08)
    cv.rrect(lx, ly, lw, lh, 40, fill="#FFFFFF")
    cv.text(lx + 32, ly + 32 + 16, "最近活动", 24, SUB, True, "lm")
    cv.text(lx + lw - 32, ly + 32 + 16, "查看全部", 24, ACC, False, "rm")
    rows = [("已生成 Q4 评审摘要", "09:32"), ("录制 12 分钟会议", "09:20"), ("额度用量刷新", "08:55")]
    for i, (t, ts) in enumerate(rows):
        ry = ly + 32 + 32 + 24 + i * 64
        cv.rrect(lx + 32, ry + 16, 32, 32, 8, fill=alpha_on("#F5F5F7", "#00000014"))
        cv.text(lx + 32 + 32 + 16, ry + 32, t, 28, INK, False, "lm")
        cv.text(lx + lw - 32, ry + 32, ts, 24, TER, False, "rm")
    cv.dim_v(lx + lw + 24, ly + 32, ly + 32 + 32, "16", SUB, size=11, left=False)
    cv.dim_v(lx + lw + 24, ly + 32 + 32 + 24, ly + 32 + 32 + 24 + 48, "24", SUB, size=11, left=False)
    cv.dim_v(lx + lw + 24, ly + 32 + 32 + 24 + 48 + 16,
             ly + 32 + 32 + 24 + 48 + 16 + 48, "24", SUB, size=11, left=False)
    cv.text(lx + lw + 96, ly + 48, "标题行 16du", 12, INK, True, "lm")
    cv.text(lx + lw + 96, ly + 136, "日志条 24du / 条", 12, INK, True, "lm")
    cv.text(lx + lw + 96, ly + 200, "条间距 8du", 12, INK, True, "lm")
    box(cv, 1700, ly, 220, 110, [
        "上限：",
        "10 条（超出不再追加）",
        "n = 0：",
        "整卡隐藏",
    ])
    e4a = cv.table(1030, ly + lh + 16, [("点击目标", 1.3), ("动作", 0.8), ("打开", 2.2)], [
        ["标题行「查看全部」", "log.open", "全部活动 Sheet（固定 557du，列表可滚动）"],
        ["日志行（24du 高）", "log.open", "活动详情 Sheet（221du 起，随描述行数变化）"],
        ["卡片空白处", "无", "—"],
    ], width=900, size=12, row_h=27)
    cv.rrect(1030, e4a + 16, 900, 76, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(1046, e4a + 38, "不是「整卡可点击」：整卡可点会把「看某一条」和「看全部」两个意图挤在同一个 222du 宽的目标上，",
            12, RED, True, "lm")
    cv.text(1046, e4a + 58, "点偏 4du 就跳错 Sheet。日志行高 24du 低于 touch.min 44du，但命中面积 190 × 24du，",
            12, INK, False, "lm")
    cv.text(1046, e4a + 76, "纵向误触由「行不缩放、只换底色」的按压反馈兜住（S5 §4）。", 12, INK, False, "lm")
    cv.table(1030, e4a + 108, [("项", 0.32), ("值", 2.2)], [
        ["圆角 / 内边距", "20du / 16du，内容宽 190du"],
        ["标题行", "左「最近活动」caption 12/500 secondary；右「查看全部」caption 12/400 accent"],
        ["日志条", "24du / 条，条间距 8du，上间距 12du"],
        ["合计", "16 + 16 + 12 + n×24 + (n−1)×8 + 16 = 52 + 32n"],
        ["n = 0", "整卡隐藏（含 16du 上间距）"],
        ["条数上限", "10 条"],
        ["行高", "24du"],
        ["图标", "16du，text.tertiary，垂直居中"],
        ["图标 → 文字", "8du"],
        ["文字", "body 14/400 primary，单行，超出省略号"],
        ["时间戳", "caption 12/400 tertiary tabular，右对齐，最小宽 40du"],
        ["文字 → 时间戳", "8du"],
    ], width=900, size=12, row_h=27)

    return cv.save(os.path.join(OUT, "s3-01-workbench-anatomy-v2.png"))


# =====================================================================
# s3-02  弹性规则与填充阶梯
# =====================================================================
def s3_02():
    cv = Canvas(2000, 1520)
    y = title_block(cv, 60, 46, "3", "工作台 · 布局 · 弹性规则",
                    "两条弹性公式、十种配置的实际取值、与 S2 填充阶梯档位的对应、L1 / L2 兜底、页面契约要点")

    # ---- 公式 ----
    c1 = card(cv, 60, y, 940, 480, "两条弹性公式（S3 §4.1）与保证")
    formula(cv, 80, c1, [
        "n     = clamp( ⌊(infoH − 292 − statusH) / 32⌋ , 0 , 10 )      // 日志条数",
        "extra = clamp( infoH − (292 + statusH + 32·n) − 16 , 0 , 48 )  // 额度卡增量",
    ], 900, title="给定 infoH 与 statusH", size=13, lh=30)
    e1 = c1 + 44 + 2 * 30 + 20
    cv.rrect(80, e1, 900, 76, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e1 + 22, "保证：内容总高 292 + statusH + extra + 32n 与 infoH 之差恒 ≤ 48du，且通常为 16du。",
            12, INK, True, "lm")
    cv.text(96, e1 + 44, "n = 0 → 日志卡隐藏；extra 只会把空白压到 16du，不会把额度卡撑到 192du 以上。",
            12, INK, False, "lm")
    cv.text(96, e1 + 64, "infoH = 内容区高 − 操作区高 − 16；statusH = 20（1 行）或 40（2 行）。",
            12, SUB, False, "lm")
    cv.table(80, e1 + 96, [("变量", 0.8), ("含义", 2.2), ("取值范围", 1.4)], [
        ["infoH", "信息区高度 = 内容区 − 操作区 − 16", "400 – 711du"],
        ["statusH", "状态句高度，由实际行数决定", "20 或 40du"],
        ["n", "日志卡条数", "0 – 10"],
        ["extra", "额度卡增量，均分到三处行间距", "0 – 48du"],
        ["tilesH", "rows × tileH + (rows − 1) × 12", "0 / 72 / 156du"],
        ["opH", "24 + tilesH + 24 + 120", "168 / 240 / 324du"],
    ], width=900, size=12, row_h=27)

    # ---- 十种配置 ----
    c2 = card(cv, 1000, y, 940, 480, "十种配置的实际取值对照（S3 §4.2）")
    e2 = cv.table(1020, c2, [("场景", 2.5), ("内容区", 0.7), ("操作区", 0.7), ("infoH", 0.7),
                             ("statusH", 0.7), ("n", 0.4), ("extra", 0.6), ("内容总高", 0.8), ("空白", 0.6)], [
        ["B 板 · 4 指令", "848", "324", "508", "40", "5", "0", "492", "16"],
        ["B 板 · 2 指令", "848", "240", "592", "40", "8", "0", "588", "4"],
        ["B 板 · 0 指令", "848", "168", "664", "40", "10", "0", "652", "12"],
        ["B 板 · 4 指令 + Banner + Toast（单行）", "756", "324", "416", "40", "2", "4", "400", "16"],
        ["B 板 · 4 指令 + Toast（双行）", "784", "324", "444", "40", "3", "0", "428", "16"],
        ["B 板 · 4 指令 + Banner + Toast（双行）", "740", "324", "400", "40", "2", "0", "396", "4"],
        ["A 板 · 4 指令", "895", "324", "555", "40", "6", "15", "539", "16"],
        ["A 板 · 0 指令", "895", "168", "711", "40", "10", "43", "695", "16"],
        ["A 板 · 4 指令 + Banner + Toast（单行）", "803", "324", "463", "40", "4", "0", "460", "3"],
        ["A 板 · 4 指令 + Banner + Toast（双行）", "787", "324", "447", "40", "3", "3", "431", "16"],
    ], width=900, size=11, row_h=27)
    cv.rrect(1020, e2 + 16, 900, 76, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(1036, e2 + 38, "全部场景空白 ≤ 48du，满足 S2 §4.5 填充阶梯要求。statusH = 20 时 n 自动 +1，无需特殊处理。",
            12, AMB, True, "lm")
    cv.text(1036, e2 + 60, "infoH 下界 = 400du（B 板 · 4 指令 + Banner + 双行 Toast），仍落在 L3 内。",
            12, INK, False, "lm")
    cv.text(1036, e2 + 78, "statusH 一律按 40（2 行）计算；实际 1 行时 n 会 +1、空白更小。", 12, SUB, False, "lm")

    # ---- 档位对应 ----
    y2 = y + 500
    c3 = card(cv, 60, y2, 940, 820, "与 S2 填充阶梯档位的对应（§4.3）与 L1 / L2 兜底（§4.4）")
    e3 = cv.table(80, c3, [("S2 档位", 0.8), ("infoH 范围", 1.0), ("本页实际", 3.6)], [
        ["L5", "≥ 520", "B 板 2 指令（592）/ B 板 0 指令（664）/ A 板 4 指令（555）/ A 板 0 指令（711）"],
        ["L4", "450 – 519", "B 板 4 指令（508）/ B 板 + Banner（464）/ B 板 + Toast（460）/ A 板 + Banner + Toast（463）"],
        ["L3", "380 – 449", "B 板 + Toast 双行（444）/ A 板 + Banner + Toast 双行（447）/ B 板 + Banner + Toast 单行（416）/ B 板 + Banner + Toast 双行（400）"],
        ["L2", "310 – 379", "不出现（两板最小 infoH = 400）"],
        ["L1", "< 310", "不出现"],
    ], width=900, size=12, row_h=27)
    cv.text(80, e3 + 18, "infoH 下界 = 内容区最小值 − 操作区最大值 − 16 = 740 − 324 − 16 = 400du（B 板），",
            12, SUB, False, "lm")
    cv.text(80, e3 + 38, "A 板为 787 − 324 − 16 = 447du。因此本页只需实现 L3–L5。", 12, SUB, False, "lm")
    e3b = e3 + 60
    cv.text(80, e3b, "兜底（L1 / L2）—— 仅当操作区 > 324du 或内容区 < 740du 时触发", 13, INK, True, "lm")
    for i, t in enumerate([
            "n 降到 0（日志卡隐藏）",
            "状态句强制 1 行（statusH = 20）",
            "额度卡 extra = 0，且行 4（已用 / 总额）隐藏（−28du）",
            "仍超出则额度卡行 3（刻度条）隐藏（−20du）",
            "仍超出则裁剪（信息区不滚动，直接截断），并触发 onFrameChanged 上报"]):
        yy = e3b + 28 + i * 26
        cv.circle(92, yy, 10, fill=RED)
        cv.text(92, yy, str(i + 1), 11, "#FFFFFF", True, "mm")
        cv.text(112, yy, t, 12, INK, False, "lm")
    e3c = e3b + 28 + 5 * 26 + 10
    cv.rrect(80, e3c, 900, 76, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(96, e3c + 22, "按顺序裁剪，直到内容总高 ≤ infoH。", 12, RED, True, "lm")
    cv.text(96, e3c + 44, "裁剪是最后手段：信息区不滚动，直接截断，并上报 onFrameChanged 让框架重算 chrome。",
            12, INK, False, "lm")
    cv.text(96, e3c + 64, "v1 两板都不会触发兜底；保留它是为了 v1.1 新增页面 / chrome 时不必重写本页。",
            12, SUB, False, "lm")
    e3d = cv.table(80, e3c + 92, [("档位", 0.7), ("n", 0.7), ("extra", 0.8), ("本页实现要点", 3.2)], [
        ["L5", "5 – 10", "0 – 43", "n 与 extra 都吃满；额度卡随 extra 增高，日志卡顶到 10 条上限"],
        ["L4", "2 – 6", "0 – 15", "extra 归零或极小；额度卡回到 144du 基准高度"],
        ["L3", "2 – 4", "0 – 4", "n 降到 2–4 条；日志卡接近最小形态，额度卡不再伸缩"],
    ], width=900, size=12, row_h=27)
    cv.rrect(80, e3d + 16, 900, 100, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e3d + 40, "三档共用同一套常量（292 / 32 / 144 / 52），实现上只有一条布局路径。",
            12, INK, True, "lm")
    cv.text(96, e3d + 62, "页面只需在 onFrameChanged 里按 infoH 查一次档位，不需要为每档写分支。",
            12, INK, False, "lm")
    cv.text(96, e3d + 84, "S2 §4.5 要求空白 ≤ 48du；本页十种配置最大空白 16du，余量留给 v1.1。",
            12, SUB, False, "lm")

    # ---- 操作区 + 契约要点 ----
    c4 = card(cv, 1000, y2, 940, 820, "操作区几何（§5）与页面契约要点（§6）")
    e4 = cv.table(1020, c4, [("#", 0.3), ("元素", 1.3), ("高度", 1.8), ("说明", 2.2)], [
        ["1", "上内边距", "24du", "—"],
        ["2", "快捷指令网格", "rows × tileH + (rows − 1) × 12", "2 列，列间距 12du"],
        ["3", "语音提示行", "24du", "区间距，容纳提示文案"],
        ["4", "语音键", "120du", "圆形，居中，底边贴操作区底边"],
    ], width=900, size=12, row_h=27)
    e4b = kv_rows(cv, 1020, e4 + 18, 900, [
        ("列数 / 列间距", "2（固定）/ 12du"),
        ("tile 宽 / 高", "(222 − 12) / 2 = 105du / tileH ∈ [56, 72]du"),
        ("tile 圆角 / 背景", "12du（radius.control）/ bg.card + shadow.card"),
        ("tile 文字", "body 14du / 500 text.primary，水平垂直居中，上限 5 字（70du ≤ 81du）"),
        ("指令数上限", "4 个（2 行 × 2 列）；超出在配置阶段报错，不静默截断"),
        ("tileH 取值", "4 / 3 / 2 / 1 指令 → 72du；0 指令 → 网格隐藏"),
        ("空槽位", "1px line.strong 虚线描边、背景透明、中央「＋」text.tertiary 20du；不隐藏槽位"),
        ("语音提示行", "行高 16du，在 24du 内垂直居中（上下各 4du），水平居中；同一时刻只显示一个内容"),
        ("语音键", "直径 120du / 圆角 60du / accent.base；图标 40du 白色居中（待机 mic、聆听 stop）；无文字标签"),
    ], row_h=27, key_w=0.22)
    e4c = cv.table(1020, e4b + 18, [("手势声明", 1.4), ("类型", 1.4), ("含义", 2.6)], [
        ["voiceButton", "CONSUME_ALL", "语音键上的横向滑动不切页（上滑取消与左滑切页会冲突）"],
        ["commandTile", "CONSUME_TAP", "单击执行；横向滑动仍交给导航器"],
        ["commandTile", "LONG_PRESS 500ms", "长按进配置，与单击互斥（位移 > 10du 即转 swipe，长按取消）"],
        ["quotaCard / statusPill / statusLine", "CONSUME_TAP", "点击展开对应 Sheet"],
        ["logCardHeader / logRow", "CONSUME_TAP", "拆成两个目标；卡片空白处不声明、不可点"],
        ["进度条", "不声明", "只读槽位，横向滑动照常切页"],
        ["信息区", "不声明 vertical", "上下滑动无响应（内容不滚动，全部由填充阶梯消化）"],
    ], width=900, size=12, row_h=27)
    cv.rrect(1020, e4c + 16, 900, 60, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1036, e4c + 38, "「tap 归控件，swipe 归导航」：除语音键外，任何大面积控件都不得用 CONSUME_ALL 挡掉切页。",
            12, INK, True, "lm")
    cv.text(1036, e4c + 58, "预算：imageMaxPx = 0（无位图）、heapBytes = 96 KB；nav.order = 0。", 12, SUB, False, "lm")

    return cv.save(os.path.join(OUT, "s3-02-workbench-fill-v2.png"))


def _arrow(cv, x1, y1, x2, y2, color=SUB, width=1.5, head=7):
    import math
    cv.line(x1, y1, x2, y2, color, width)
    a = math.atan2(y2 - y1, x2 - x1)
    for s in (1, -1):
        cv.line(x2, y2, x2 - head * math.cos(a + s * 0.45), y2 - head * math.sin(a + s * 0.45),
                color, width)


def _node(cv, x, y, w, h, label, fill="#FFFFFF", edge=LINE, fg=INK, size=12):
    cv.rrect(x, y, w, h, 8, fill=fill, outline=edge, width=1)
    cv.text(x + w / 2, y + h / 2, label, size, fg, True, "mm")


STATE_COL = {
    "online": ("#34C759", "#0B7A3B"),
    "thinking": ("#007AFF", "#0060CC"),
    "executing": ("#007AFF", "#0060CC"),
    "pending": ("#FF9F0A", "#9A5B00"),
    "error": ("#FF3B30", "#B3261E"),
}


def big_pill(cv, x, cy, state, label, k=2.0, base="#F5F5F7"):
    dot, txt = STATE_COL[state]
    fs = 12 * k
    tw = cv.text_w(label, fs, True)
    w = 24 * k + tw + 10 * k
    h = 24 * k
    cv.rrect(x, cy - h / 2, w, h, h / 2, fill=soft(base, dot, 0.16))
    cv.circle(x + 13 * k, cy, 3 * k, fill=dot)
    cv.text(x + 24 * k, cy, label, fs, txt, True, "lm")
    return x + w


def big_voice(cv, cx, cy, phase, k=1.25, accent="#007AFF", page="#F5F5F7", cancel=0.0):
    """cancel ∈ [0,1]：上滑取消进度（scale 1→0.94、底色 accent→error、波形环 68→64du）。"""
    from icon_kit import icon_glyph
    base = blend(hexrgb("#FF3B30")[0], hexrgb(accent)[0], cancel)
    r = 60 * k * (1 - 0.06 * cancel)
    if phase == "listening":
        ring = 68 - 4 * cancel
        op = 0.35 * (1 - cancel)
        if op > 0.01:
            cv.circle(cx, cy, ring * k, outline=blend(hexrgb(accent)[0], hexrgb(page)[0], op),
                      width=max(1, 3 * k))
    cv.circle(cx, cy, r, fill=base)
    if phase in ("understanding", "executing"):
        cv.circle(cx, cy, 46 * k, outline=blend((255, 255, 255), hexrgb(accent)[0], 0.28),
                  width=max(1, 4 * k))
        if phase == "understanding":
            cv.arc(cx, cy, 46 * k, 270, 340, "#FFFFFF", max(1, 4 * k))
        else:
            cv.arc(cx, cy, 46 * k, 270, 460, "#FFFFFF", max(1, 4 * k))
    icon_glyph(cv, "stop" if phase == "listening" else "mic", cx, cy,
               (40 if phase in ("idle", "listening", "done") else 28) * k,
               "#FFFFFF", w=max(1.0, 2.2 * k))


# =====================================================================
# Sheet 绘制（几何全部按 S4 §4.4 / S5 §5.2–§5.6）
# =====================================================================
SHEET_H = {
    "auth": 141 + 48 * 2,
    "agent": 12 + 44 + 1 + 48 * 5 + 16 + 48 + 20,
    "quota": 12 + 44 + 1 + 88 + 16 + 48 * 5 + 16 + 48 + 20,
    "detail": 12 + 44 + 1 + 20 + 20 * 3 + 16 + 48 + 20,
    "all": 557,
    "cmd": 333,
}


def draw_sheet(cv, x, y, k, kind, dark=False):
    """x, y = 面板左上角（px），k = du→px。返回 (w, h) px。"""
    h_du = SHEET_H[kind]
    w, h = 262 * k, h_du * k

    def X(du):
        return x + du * k

    def Y(du):
        return y + du * k

    def L(du):
        return du * k

    def F(du):
        return max(1.0, du * k)

    cv.shadow(x, y, w, h, L(20), blur=22 * k, dy=-4 * k, opacity=0.12)
    cv.rrect(x, y, w, h, L(20), fill="#FFFFFF")
    cv.rect(x, y + h - L(20), w, L(20), fill="#FFFFFF")
    cv.rrect(X(113), Y(8), L(36), L(4), L(2), fill="#D9D9DE")

    title = {"auth": "需要授权", "agent": "Agent 状态", "quota": "本月额度",
             "detail": "已生成 Q4 评审摘要", "all": "全部活动", "cmd": "快捷指令"}[kind]
    right = {"all": "共 24 条"}.get(kind)
    cv.text(X(20), Y(34), title, F(17), INK, True, "lm")
    if right:
        cv.text(X(242), Y(34), right, F(12), SUB, False, "rm")
    if kind == "agent":
        dot, txt = STATE_COL["executing"]
        pw = 24 * k + cv.text_w("执行中", F(12), True) + 10 * k
        ph = 24 * k
        cv.rrect(X(242) - pw, Y(34) - ph / 2, pw, ph, ph / 2, fill=soft("#F5F5F7", dot, 0.16))
        cv.circle(X(242) - pw + 13 * k, Y(34), 3 * k, fill=dot)
        cv.text(X(242) - pw + 24 * k, Y(34), "执行中", F(12), txt, True, "lm")
    cv.line(X(20), Y(56), X(242), Y(56), "#D9D9DE", 1)

    def btn(labels, primary=1, width=105):
        by = h_du - 68
        if len(labels) == 1:
            bw = 222 if width == 222 else 105
            bx = 20 if width == 222 else (262 - bw) / 2
            cv.rrect(X(bx), Y(by), L(bw), L(48), L(12),
                     fill=ACC if primary else soft("#F5F5F7", "#000000", 0.06))
            cv.text(X(bx + bw / 2), Y(by + 24), labels[0], F(14),
                    "#FFFFFF" if primary else INK, True, "mm")
        else:
            for i, lb in enumerate(labels):
                bx = 20 + i * 117
                cv.rrect(X(bx), Y(by), L(105), L(48), L(12),
                         fill=ACC if i == primary else soft("#F5F5F7", "#000000", 0.06))
                cv.text(X(bx + 52.5), Y(by + 24), lb, F(14),
                        "#FFFFFF" if i == primary else INK, True, "mm")

    if kind == "auth":
        for i, (nm, ds) in enumerate([("日程写入", "允许 Agent 创建 3 条日程"),
                                      ("联系人读取", "允许读取 12 位联系人")]):
            ry = 57 + i * 48
            cv.rrect(X(20), Y(ry + 14), L(20), L(20), L(5), fill=alpha_on("#F5F5F7", "#00000014"))
            cv.text(X(48), Y(ry + 17), nm, F(14), INK, True, "lm")
            cv.text(X(48), Y(ry + 33), ds, F(12), SUB, False, "lm")
        btn(["拒绝", "允许"], primary=1)

    elif kind == "agent":
        rows = [("", "生成 Q4 评审会摘要", "进行中"),
                ("check", "读取会议录音", "0.8s"),
                ("check", "转写为文本", "3.2s"),
                ("check", "提炼 3 个要点", "1.4s"),
                ("clock", "写入日程", "—")]
        for i, (ic, nm, cost) in enumerate(rows):
            ry = 57 + i * 48
            if ic:
                cv.rrect(X(20), Y(ry + 14), L(20), L(20), L(5), fill=alpha_on("#F5F5F7", "#00000014"))
                cv.text(X(48), Y(ry + 24), nm, F(14), INK, False, "lm")
            else:
                cv.text(X(20), Y(ry + 24), nm, F(14), INK, True, "lm")
            cv.text(X(242), Y(ry + 24), cost, F(12), SUB, False, "rm")
        btn(["取消任务"], primary=0, width=105)

    elif kind == "quota":
        cv.text(X(20), Y(101), "68%", F(34), INK, True, "lm")
        cv.text(X(242), Y(101), "剩余 4,280 / 总额 10,000", F(12), SUB, False, "rm")
        for i, (d, v) in enumerate([("12-09 今天", "320"), ("12-08 昨天", "480"),
                                    ("12-07", "260"), ("12-06", "610"), ("12-05", "190")]):
            ry = 161 + i * 48
            cv.text(X(20), Y(ry + 24), d, F(14), INK, False, "lm")
            cv.text(X(242), Y(ry + 24), v, F(14), INK, True, "rm")
        btn(["知道了"], primary=1, width=222)

    elif kind == "detail":
        cv.text(X(20), Y(67), "09:38 · 额度消耗 320 点", F(12), SUB, False, "lm")
        for i, ln in enumerate(["已根据 12 分钟会议录音生成摘要，",
                                "提炼出 3 个要点与 2 条待办，",
                                "并写入本周日程。"]):
            cv.text(X(20), Y(87 + i * 20), ln, F(14), INK, False, "lm")
        btn(["知道了"], primary=1, width=222)

    elif kind == "all":
        items = [("已生成 Q4 评审摘要", "09:32"), ("录制 12 分钟会议", "09:20"),
                 ("额度用量刷新", "08:55"), ("已发送 3 条语音", "08:41"),
                 ("定时任务触发", "08:00"), ("录制 4 分钟备忘", "昨天"),
                 ("已生成周报摘要", "昨天"), ("额度用量刷新", "昨天"),
                 ("录制 18 分钟访谈", "12-06"), ("已生成访谈纪要", "12-06")]
        for i, (t, ts) in enumerate(items):
            ry = 57 + i * 48
            cv.rrect(X(20), Y(ry + 16), L(16), L(16), L(4), fill=alpha_on("#F5F5F7", "#00000014"))
            cv.text(X(44), Y(ry + 24), t, F(14), INK, False, "lm")
            cv.text(X(242), Y(ry + 24), ts, F(12), TER, False, "rm")

    elif kind == "cmd":
        slots = ["会议摘要", "待办提取", "周报生成", None]
        for i, nm in enumerate(slots):
            ry = 57 + i * 48
            cv.text(X(20), Y(ry + 24), str(i + 1), F(14), TER, True, "lm")
            cv.text(X(48), Y(ry + 24), nm if nm else "＋ 添加指令", F(14),
                    INK if nm else TER, bool(nm), "lm")
            cv.text(X(242), Y(ry + 24), "编辑", F(12), ACC, False, "rm")
        btn(["完成"], primary=1, width=222)

    return w, h


# =====================================================================
# s4-01  Agent 五态 · 语音五阶段 · 协同 · 时序 · 状态机
# =====================================================================
def s4_01():
    cv = Canvas(2000, 2460)
    y = title_block(cv, 60, 46, "4", "工作台 · 状态 · Agent 五态与语音五阶段",
                    "状态胶囊 / 状态句 / 进度条三态、语音键五阶段形态、七种协同组合、待授权与异常时序、状态机")

    # ---- Agent 五态 ----
    c1 = card(cv, 60, y, 940, 1030, "Agent 五态（§2）—— 状态胶囊 / 状态句 / 进度条")
    states = [
        ("online", "在线", "就绪", "上次：Q4 评审会摘要", "empty", "静态"),
        ("thinking", "思考中", "正在思考", "生成 Q4 评审会摘要", "empty", "脉动 1200ms"),
        ("executing", "执行中", "正在处理", "生成 Q4 评审会摘要", "det", "脉动 1200ms"),
        ("pending", "待授权 12s", "等待授权", "允许写入日程", "empty", "脉动 1200ms"),
        ("error", "异常", "执行失败", "服务连接超时", "empty", "静态"),
    ]
    for i, (st, pl, word, desc, prog, pulse) in enumerate(states):
        ry = c1 + i * 90
        cv.text(80, ry + 24, st and {"online": "在线", "thinking": "思考", "executing": "执行",
                                     "pending": "待授权", "error": "异常"}[st], 13, INK, True, "lm")
        cv.text(80, ry + 46, pulse, 11, SUB, False, "lm")
        big_pill(cv, 156, ry + 30, st, pl, k=2.0)
        cv.text(370, ry + 20, word, 21, SUB, False, "lm")
        cv.text(370, ry + 50, desc, 21, INK, False, "lm")
        bx = 620
        cv.rrect(bx, ry + 28, 333, 6, 3, fill=alpha_on("#F5F5F7", "#00000014"))
        if prog == "det":
            cv.rrect(bx, ry + 28, 333 * 0.42, 6, 3, fill=ACC)
        cv.text(620, ry + 56, "空轨道" if prog == "empty" else "确定进度 42%", 11, TER, False, "lm")

    e1 = c1 + 470
    cv.text(80, e1, "进度条三态（§2.3）—— 槽位始终保留，不塌陷", 13, INK, True, "lm")
    for i, (lb, mode) in enumerate([("空轨道", "empty"), ("确定进度", "det"), ("不确定进度", "ind")]):
        bx = 80 + i * 286
        cv.rrect(bx, e1 + 28, 266, 6, 3, fill=alpha_on("#F5F5F7", "#00000014"))
        if mode == "det":
            cv.rrect(bx, e1 + 28, 266 * 0.42, 6, 3, fill=ACC)
        elif mode == "ind":
            cv.rrect(bx + 120, e1 + 28, 29, 6, 3, fill=ACC)
        cv.text(bx, e1 + 52, lb, 11, SUB, False, "lm")

    e1b = cv.table(80, e1 + 80, [("状态", 0.8), ("底色", 1.4), ("文字色", 1.5), ("脉冲点", 1.3),
                                 ("文字", 1.5), ("脉冲动效", 1.2)], [
        ["在线", "pill.online", "stateText.online", "state.online", "在线", "静态"],
        ["思考", "pill.thinking", "stateText.thinking", "state.thinking", "思考中", "脉动"],
        ["执行", "pill.executing", "stateText.executing", "state.executing", "执行中", "脉动"],
        ["待授权", "pill.pending", "stateText.pending", "state.pending", "待授权 Ns", "脉动"],
        ["异常", "pill.error", "stateText.error", "state.error", "异常", "静态"],
    ], width=900, size=12, row_h=27)
    cv.rrect(80, e1b + 16, 900, 60, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e1b + 38, "几何不变：胶囊恒为 24du 高 / 圆角 999 / 内边距 0 10du / 脉冲点 6du + 间距 8du。",
            12, INK, True, "lm")
    cv.text(96, e1b + 58, "状态只换色与文字，不换尺寸——避免标题行抖动。", 12, SUB, False, "lm")
    e1c = kv_rows(cv, 80, e1b + 92, 900, [
        ("脉动属性", "脉冲点 scale 1.0 → 1.4 → 1.0，opacity 1.0 → 0.5 → 1.0"),
        ("脉动周期", "1200ms（motion.loop.pulse），ease-in-out"),
        ("相位", "胶囊内唯一点，不与其他元素同步"),
        ("秒数后缀", "「待授权 12s」tabular 每秒递减；≥ 100 显示「99s+」；归零转「异常」"),
    ], row_h=27, key_w=0.20)

    # ---- 语音五阶段 ----
    c2 = card(cv, 1000, y, 940, 1030, "语音五阶段（§3）—— 语音键形态与提示行")
    phases = [("idle", "待机", "点击说话"), ("listening", "聆听", "实时识别文本"),
              ("understanding", "理解", "锁定文本"), ("executing", "执行", "锁定文本"),
              ("done", "完成", "淡出回「点击说话」")]
    for i, (ph, nm, hint) in enumerate(phases):
        cx = 1020 + 90 + i * 180
        cy = c2 + 16 + 75
        big_voice(cv, cx, cy, ph, k=1.25)
        cv.text(cx, cy + 106, nm, 13, INK, True, "mm")
        cv.text(cx, cy + 126, hint, 11, SUB, False, "mm")
    e2 = cv.table(1020, c2 + 250, [("阶段", 0.8), ("中心图标", 1.4), ("内环", 2.0), ("外波形环", 1.6)], [
        ["待机", "mic 40du 白色", "无", "无"],
        ["聆听", "stop 40du 白色", "无", "有，半径 68du（圆外 8du）"],
        ["理解", "mic 28du 白色", "不确定环，半径 46du，线宽 4du", "无"],
        ["执行", "mic 28du 白色", "确定环，半径 46du，线宽 4du", "无"],
        ["完成", "mic 40du 白色", "无", "无"],
    ], width=900, size=12, row_h=27)
    e2b = kv_rows(cv, 1020, e2 + 18, 900, [
        ("内环半径 / 线宽", "46du（距边 14du）/ 4du，圆头端点"),
        ("内环轨道 / 填充", "rgba(255,255,255,0.28) / #FFFFFF"),
        ("不确定", "24du 弧段绕圆旋转，周期 1000ms，linear"),
        ("确定", "弧长 = 进度，变化 300ms standard"),
        ("起始角", "12 点钟方向，顺时针"),
        ("外波形环", "半径 68du、线宽 3du、accent.base opacity 0.35"),
        ("波形环表现", "半径随音量 64–76du 脉动，周期 ≤ 33ms；静音回 68du"),
    ], row_h=27, key_w=0.26)
    e2c = kv_rows(cv, 1020, e2b + 18, 900, [
        ("图标尺寸切换", "40du ↔ 28du，150ms fade + scale，不改圆本身尺寸"),
        ("环出现 / 消失", "内环 250ms fade；波形环 250ms fade"),
        ("提示行颜色", "待机 / 完成 text.secondary；聆听 / 理解 / 执行 text.primary"),
        ("待授权时", "提示行改「等待授权」，语音阶段冻结在「理解」"),
    ], row_h=27, key_w=0.26)
    e2d = kv_rows(cv, 1020, e2c + 18, 900, [
        ("直径 / 背景", "Ø120du 正圆，accent.base；无阴影、无描边、无渐变"),
        ("命中区", "120 × 120du（圆本身），不外扩——避免误触到提示行"),
        ("图标颜色", "#FFFFFF（浅色 / 深色一致）"),
        ("按压反馈", "scale 0.96，100ms linear（见 S5 §4）"),
    ], row_h=27, key_w=0.26)
    cv.rrect(1020, e2d + 16, 900, 60, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1036, e2d + 38, "语音键恒为 Ø120du 正圆、背景 accent.base——阶段只换内部图标与环，圆本身不变。",
            12, INK, True, "lm")
    cv.text(1036, e2d + 58, "「理解 / 执行」缩小图标但保留 mic，语音键身份不丢；进度由半径 46du 的内环承担。",
            12, SUB, False, "lm")

    # ---- 协同规则 ----
    y2 = y + 1050
    c3 = card(cv, 60, y2, 940, 760, "协同规则（§4.1 / §4.2）—— 两个正交维度同屏并存")
    e3 = cv.table(80, c3, [("组合", 1.0), ("胶囊", 1.3), ("语音键", 1.5), ("提示行", 1.3), ("进度条", 0.9)], [
        ["在线 + 待机", "在线", "mic 40du", "点击说话", "空轨道"],
        ["思考 + 理解", "思考中（脉动）", "mic 28du + 不确定环", "锁定文本", "空轨道"],
        ["执行 + 执行", "执行中（脉动）", "mic 28du + 确定环", "锁定文本", "填充"],
        ["待授权 + 理解", "待授权 12s（脉动）", "mic 28du + 不确定环", "等待授权", "空轨道"],
        ["异常 + 待机", "异常（静态）", "mic 40du", "点击说话", "空轨道"],
        ["在线 + 聆听", "在线", "stop 40du + 波形环", "实时识别文本", "空轨道"],
        ["在线 + 完成", "在线", "mic 40du", "点击说话", "空轨道"],
    ], width=900, size=12, row_h=27)
    cv.rrect(80, e3 + 16, 900, 76, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(96, e3 + 38, "Agent 状态优先级（高 → 低）：异常 > 待授权 > 执行 > 思考 > 在线。", 12, AMB, True, "lm")
    cv.text(96, e3 + 58, "同一时刻只有一个 Agent 状态；多个条件同时成立时取优先级最高者，", 12, INK, False, "lm")
    cv.text(96, e3 + 76, "其余通过 StatusBanner / Toast 表达。", 12, INK, False, "lm")
    cv.rrect(80, e3 + 108, 900, 100, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e3 + 130, "语义重合时只由胶囊表达：语音「理解」↔ Agent「思考」、语音「执行」↔ Agent「执行」。",
            12, INK, True, "lm")
    cv.text(96, e3 + 152, "状态文字只由胶囊表达；语音键只表达阶段动效，提示行只放识别文本，", 12, INK, False, "lm")
    cv.text(96, e3 + 172, "不重复状态词——避免同一屏出现「正在思考」与「理解中」两句同义文案。",
            12, SUB, False, "lm")
    kv_rows(cv, 80, e3 + 224, 900, [
        ("语音阶段迁移", "不修改 Agent 状态"),
        ("Agent 状态迁移", "不修改语音阶段，除非命中 §4.3 / §4.5 的中断规则"),
        ("异常发生时", "语音阶段强制回 idle，无论当前处于哪一阶段"),
        ("待授权发生时", "语音阶段冻结在 understanding，不前进也不回退"),
        ("完成回执", "2000ms 后语音阶段回 idle；Agent 状态不随回执改变"),
        ("状态句行数", "固定 2 行；描述超长省略号截断，不换第三行"),
        ("状态词长度", "最长 4 字：就绪 / 正在思考 / 正在处理 / 等待授权 / 执行失败"),
        ("信息区保留", "异常与断网都不清空信息区，始终保留最后一帧"),
    ], row_h=27, key_w=0.24)

    # ---- 时序 ----
    c4 = card(cv, 1000, y2, 940, 760, "待授权完整时序（§4.3 / §4.4）与异常时序（§4.5）")
    e4 = cv.table(1020, c4, [("时刻", 1.1), ("表现", 3.4)], [
        ["t = 0", "胶囊转「待授权 Ns」；语音阶段冻结在「理解」；提示行改「等待授权」"],
        ["t = 0–3s", "用户可继续操作；不弹 Sheet"],
        ["t ≥ 3s 空闲 / 切页", "升级为待授权 Sheet（4.4）"],
        ["用户允许", "Sheet 关闭；胶囊转「执行」；语音阶段继续到「执行」；Toast「已授权」"],
        ["用户拒绝", "Sheet 关闭；胶囊转「在线」；语音阶段回「待机」；Toast「已拒绝」"],
        ["倒计时归零", "胶囊转「异常」；StatusBanner「授权超时」+「重试」；语音阶段回「待机」"],
    ], width=900, size=12, row_h=27)
    e4b = kv_rows(cv, 1020, e4 + 18, 900, [
        ("触发", "空闲 3000ms（threshold.pendingAuth.escalateMs）或切页手势"),
        ("高度", "12 + 44 + 1 + 48·n + 16 + 48 + 20 = 141 + 48n；2 项 = 237du"),
        ("标题", "「需要授权」headline 17du / 600"),
        ("授权项", "每条 48du：图标 20du + 8du + 名称 body 14/500 + 描述 caption 12/400"),
        ("按钮", "拒绝（bg 次级）/ 允许（accent 主级），各 105 × 48du，间距 12du"),
        ("遮罩", "bg.scrim，仅覆盖状态栏以下"),
        ("材质", "bg.frosted + backdrop blur 20du（示意图按不透明渲染）"),
        ("不可下拉收起", "禁止拖拽关闭——授权必须显式选择；点遮罩不关闭"),
        ("关闭按钮", "无（同上）"),
    ], row_h=27, key_w=0.22)
    cv.table(1020, e4b + 18, [("时刻", 1.1), ("表现", 3.4)], [
        ["异常发生", "胶囊转「异常」（静态红点）；语音阶段立即中断回待机；提示行清空"],
        ["同时", "StatusBanner（error）常驻，含「重试」动作"],
        ["信息区", "保留最后一帧（不清空），状态句改为「执行失败 + 原因」"],
        ["用户点「重试」", "StatusBanner 转 pending「正在重试…」；成功后 300ms 淡出"],
        ["异常解除", "StatusBanner 300ms 淡出；胶囊转「在线」；Toast「已恢复」"],
    ], width=900, size=12, row_h=27)

    # ---- 状态机 ----
    y3 = y2 + 780
    c5 = card(cv, 60, y3, 1880, 420, "状态机（§10，实现参考）—— 两个维度互不修改")
    cv.text(80, c5 + 8, "Agent 状态", 13, INK, True, "lm")
    ax, ay = 80, c5 + 28
    for (bx, by, lb) in [(0, 0, "online"), (170, 0, "thinking"), (340, 0, "executing"),
                         (510, 0, "online"), (170, 62, "pending"), (170, 124, "error"),
                         (340, 124, "online")]:
        _node(cv, ax + bx, ay + by, 120, 40, lb)
    _arrow(cv, ax + 120, ay + 20, ax + 170, ay + 20)
    _arrow(cv, ax + 290, ay + 20, ax + 340, ay + 20)
    _arrow(cv, ax + 460, ay + 20, ax + 510, ay + 20)
    _arrow(cv, ax + 230, ay + 40, ax + 230, ay + 62)
    _arrow(cv, ax + 290, ay + 82, ax + 400, ay + 82)
    _arrow(cv, ax + 400, ay + 82, ax + 400, ay + 40)
    _arrow(cv, ax + 230, ay + 102, ax + 230, ay + 124)
    _arrow(cv, ax + 290, ay + 144, ax + 340, ay + 144)
    cv.text(ax + 400, ay + 62, "pending → executing", 11, SUB, False, "lm")
    cv.text(ax + 230, ay + 190, "任何状态都可直接进入 error；error 只能回到 online。",
            12, SUB, False, "lm")

    cv.text(1020, c5 + 8, "语音阶段", 13, INK, True, "lm")
    vx, vy = 1020, c5 + 28
    vnames = ["idle", "listening", "understanding", "executing", "done"]
    for i, nm in enumerate(vnames):
        _node(cv, vx + i * 170, vy, 120, 40, nm)
        if i:
            _arrow(cv, vx + i * 170 - 50, vy + 20, vx + i * 170, vy + 20)
    for i in (1, 2, 3, 4):
        cv.line(vx + i * 170 + 60, vy + 40, vx + i * 170 + 60, vy + 86, SUB, 1.5)
    cv.line(vx + 60, vy + 86, vx + 4 * 170 + 60, vy + 86, SUB, 1.5)
    _arrow(cv, vx + 60, vy + 86, vx + 60, vy + 40)
    cv.text(vx + 230, vy + 98, "上滑取消", 11, SUB, False, "mm")
    cv.text(vx + 485, vy + 98, "异常中断", 11, SUB, False, "mm")
    cv.text(vx + 740, vy + 98, "回执 2000ms", 11, SUB, False, "mm")
    cv.text(vx, vy + 190, "断网时语音阶段在 understanding 之后直接入队并回 done，不进入 executing（§7.1）。",
            12, SUB, False, "lm")

    cv.rrect(80, c5 + 250, 1840, 96, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, c5 + 274, "两个维度互不修改：语音阶段迁移不改 Agent 状态；Agent 状态迁移不改语音阶段。",
            12, INK, True, "lm")
    cv.text(96, c5 + 296, "唯一的例外是 §4.3（待授权冻结在 understanding）与 §4.5（异常强制回 idle）——",
            12, INK, False, "lm")
    cv.text(96, c5 + 318, "这两条是「用户必须先处理」的语义，不是状态耦合。", 12, SUB, False, "lm")

    return cv.save(os.path.join(OUT, "s4-01-agent-voice-states-v2.png"))


# =====================================================================
# s4-02  四态视觉 · 额度预警 · 断网 · 深色 · 动效总表
# =====================================================================
def s4_02():
    cv = Canvas(2000, 2700)
    y = title_block(cv, 60, 46, "4", "工作台 · 状态 · 四态视觉与额度 / 断网 / 深色",
                    "四态只替换信息区、加载骨架规格、空态与错误态、额度预警三档、离线队列、深色模式、动效总表")

    # ---- 四态视觉 ----
    c1 = card(cv, 60, y, 940, 1010, "四态视觉（§5）—— 铁律：四态只替换信息区")
    k = 0.60
    devs = [
        ("加载态", "信息区整体骨架；操作区不骨架化", dict(skeleton=True, n=5)),
        ("空态", "仅日志卡槽位替换；其余保持真实", dict(empty_log=True, n=5)),
        ("错误态", "信息区整体替换；操作区仍可录音", dict(error=True)),
        ("待授权", "信息区不替换；Sheet 模态覆盖", dict(agent="pending", pill_text="待授权", seconds=12,
                                                    word="等待授权", desc="允许写入日程",
                                                    voice="understanding", hint="等待授权")),
    ]
    for i, (nm, ds, kw) in enumerate(devs):
        ox = 162 + i * 193
        wb = Workbench(cv, ox, c1 + 16, k, cmds=4)
        wb.page(**kw)
        if i == 3:
            cv.tint(ox, wb.Y(40), wb.L(262), wb.L(928 - 40 - 237), "#000000", 0.32)
            draw_sheet(cv, ox, wb.Y(928 - 237), k, "auth")
        cv.text(ox + 78, c1 + 16 + 557 + 22, nm, 13, INK, True, "mm")
        cv.text(ox + 78, c1 + 16 + 557 + 42, ds, 11, SUB, False, "mm")
    e1 = c1 + 16 + 557 + 66
    cv.rrect(80, e1, 900, 76, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(96, e1 + 22, "铁律：操作区（快捷指令网格 + 语音提示行 + 语音键）在任何状态下都保持完整可用。",
            12, AMB, True, "lm")
    cv.text(96, e1 + 44, "口播器的核心动作是「说话」——加载中、空态、断网、待授权时用户都应当能录音。",
            12, INK, False, "lm")
    cv.text(96, e1 + 64, "唯一例外：待授权 Sheet 打开时操作区被遮罩覆盖（模态），Sheet 关闭后立即恢复。",
            12, SUB, False, "lm")
    cv.table(80, e1 + 92, [("元素", 1.2), ("骨架", 3.6)], [
        ["标题行 32du", "左 96 × 22du 圆角 6du；右 64 × 24du 圆角 999"],
        ["状态句 40du", "222 × 16du + 8du 间距 + 150 × 16du（固定 2 行）"],
        ["进度条 4du", "222 × 4du 圆角 2du"],
        ["额度卡 144+extra", "卡片保持 bg.card + shadow.card；内部 4 行骨架条 96 / 72 / 188 / 140du"],
        ["日志卡 52+32n", "卡片保持 bg.card + shadow.card；标题条 96 × 16du + n 条行骨架"],
        ["操作区", "不骨架化（command.slots 是 STATIC 订阅，语音键必须可点）"],
    ], width=900, size=12, row_h=27)

    # ---- 空态 / 错误态 / 额度预警 ----
    c2 = card(cv, 1000, y, 940, 1010, "空态（§5.3）、错误态（§5.4）与额度预警（§6）")
    e2 = kv_rows(cv, 1020, c2, 900, [
        ("空态触发", "无任何历史活动（首次开机 / 清空日志）"),
        ("空态范围", "仅日志卡槽位替换；标题行 / 状态句 / 进度条 / 额度卡保持真实内容"),
        ("空态高度", "= 52 + 32n（与日志卡同高），日志到达时不跳变"),
        ("空态图标", "emptyBox 48du，text.tertiary"),
        ("空态文案", "「还没有活动」body 14/400 text.secondary"),
        ("空态主操作", "无（提示行已显示「点击说话」，不重复给按钮）"),
        ("空态布局", "48du 图标 + 12du + 20du 文案，整体垂直居中于槽位内"),
    ], row_h=27, key_w=0.22)
    e2b = kv_rows(cv, 1020, e2 + 18, 900, [
        ("错误态触发", "Agent 服务不可用（requires 缺失或初始化失败）"),
        ("错误态范围", "信息区整体替换（仅状态胶囊保留为「异常」）"),
        ("错误态图标", "error 48du，state.error"),
        ("错误态文案", "「Agent 服务不可用」body 14/500 + 原因 caption 12/400"),
        ("错误态主操作", "「重试」96 × 44du，accent.base 底白字（高度取 touch.min）"),
        ("错误态配合", "StatusBanner（error）常驻，含「重试」；文案用短形式，不与信息区标题重复"),
        ("错误态布局", "标题行 32du 之下，垂直居中于剩余的 infoH − 48 内"),
        ("错误态操作区", "保持可用——语音键仍可录音，发送会失败并出 error Toast"),
    ], row_h=27, key_w=0.22)
    e2c = cv.table(1020, e2b + 18, [("情况", 1.6), ("表现", 3.2)], [
        ["骨架 2 行 → 真实 2 行", "零跳变"],
        ["骨架 2 行 → 真实 1 行", "statusH 由 40 收到 20，下方额度卡 / 日志卡以 300ms standard 上移 20du；onFrameChanged 上报"],
    ], width=900, size=12, row_h=27)
    e2d = cv.table(1020, e2c + 18, [("阈值", 1.2), ("表现", 3.6)], [
        ["已用 < 80%", "正常：百分比 text.primary，已用段 accent.base，「剩余 N」text.tertiary"],
        ["已用 ≥ 80%", "预警：百分比 → stateText.pending；已用段 → state.pending；「剩余 N」→ stateText.pending"],
        ["已用 ≥ 100%", "耗尽：百分比 → stateText.error；已用段 → state.error；StatusBanner（error）常驻"],
    ], width=900, size=12, row_h=27)
    e2e = kv_rows(cv, 1020, e2d + 18, 900, [
        ("颜色切换动效", "300ms standard"),
        ("预警 Toast", "跨过 80% 那一刻出一次 warn Toast「本月额度仅剩 X%」，4000ms"),
        ("耗尽 Toast", "不重复出 Toast，由 StatusBanner 常驻表达"),
        ("回退", "额度补充后立即恢复常态色，无动效延迟"),
        ("刻度条", "已用段数 = round(已用比例 × 12)；≥ 80% 时至少 10 段着色"),
    ], row_h=27, key_w=0.22)
    cv.rrect(1020, e2e + 16, 900, 60, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(1036, e2e + 38, "错误态 ≠ 异常：错误态是页面级（states.error），信息区整体替换、没有数据可显示；",
            12, RED, True, "lm")
    cv.text(1036, e2e + 58, "异常是 Agent 级（agent.state = error），信息区保留最后一帧、只换胶囊与状态句。两者可同时出现。",
            12, INK, False, "lm")

    # ---- 断网 + 离线队列 ----
    y2 = y + 1030
    c3 = card(cv, 60, y2, 940, 900, "断网（§7）与离线队列（§7.1）")
    e3 = kv_rows(cv, 80, c3, 900, [
        ("触发", "网络不可达"),
        ("StatusBanner", "pending 类型「正在重连…」常驻，含「取消」动作"),
        ("信息区", "保留最后一帧，不清空、不转骨架"),
        ("状态胶囊", "保持断网前的状态；若断网前是「执行」，转为「异常」"),
        ("语音键", "仍可录音；本地识别正常，提示行正常显示识别文本"),
        ("发送", "入本地队列，不出 error Toast；出 info Toast「已加入待发送队列」"),
        ("提示行", "队列非空且处于待机时，改为「待发送 N 条」（text.secondary）"),
        ("语音阶段", "在「理解」之后直接入队并回「完成」，不进入「执行」"),
        ("恢复", "Banner 300ms 淡出；队列按序自动重发；全部成功后 Toast「已发送 N 条」"),
        ("取消", "点 Banner「取消」= 停止重连并清空队列，出 warn Toast「已放弃 N 条待发送语音」"),
        ("队列可见性", "队列是全局的，切页不丢失；只有工作台提示行表达队列"),
    ], row_h=27, key_w=0.20)
    e3b = kv_rows(cv, 80, e3 + 18, 900, [
        ("容量", "20 条；超出时拒绝新入队，出 warn Toast「待发送队列已满」并丢弃该条"),
        ("单条时长上限", "60s（threshold.voice.maxMs）"),
        ("顺序", "严格 FIFO，按入队时间"),
        ("存储", "本地环形缓冲；是否掉电持久化上机阶段确认"),
        ("重发触发", "网络恢复后 300ms 开始"),
        ("重发方式", "串行不并发，一条成功后再发下一条"),
        ("失败退避", "队首条目失败后指数退避 1s / 2s / 4s / 8s，上限 8s"),
        ("单条最大重试", "5 次；超过则移出队列，出 warn Toast「N 条语音发送失败」"),
        ("去重", "每条带本地生成的 uuid，服务端按 uuid 幂等去重"),
        ("过期", "入队超过 24h 仍未发送成功的条目自动丢弃，不提示"),
        ("重发期间语音键", "可用——新录音入队尾，排在已入队条目之后"),
    ], row_h=27, key_w=0.20)
    cv.rrect(80, e3b + 16, 900, 76, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e3b + 38, "队列只影响提示行文案与 Toast，不新增任何常驻 UI 元素。",
            12, INK, True, "lm")
    cv.text(96, e3b + 58, "不引入「待发送」列表、不引入队列角标——用户只需知道「录了、还没发出去、网好了会自动发」。",
            12, INK, False, "lm")
    cv.text(96, e3b + 76, "页面契约增量：subscriptions += voice.queue THROTTLED；actions += voice.queue.flush / clear。",
            12, SUB, False, "lm")

    # ---- 深色模式 ----
    c4 = card(cv, 1000, y2, 940, 900, "深色模式（§8）—— 浅色 / 深色对照")
    e4 = cv.table(1020, c4, [("项", 1.3), ("浅色", 1.8), ("深色", 1.9)], [
        ["页面底色", "#F5F5F7", "#000000"],
        ["卡片", "#FFFFFF + shadow.card", "rgba(255,255,255,0.08)，阴影不生效"],
        ["骨架", "rgba(0,0,0,0.08)", "rgba(255,255,255,0.08)"],
        ["语音键", "#007AFF", "#0A84FF"],
        ["进度条轨道", "rgba(0,0,0,0.08)", "rgba(255,255,255,0.08)"],
        ["进度条填充", "#007AFF", "#0A84FF"],
        ["内环轨道", "rgba(255,255,255,0.28)", "rgba(255,255,255,0.28)（不变）"],
        ["状态色", "浅色令牌", "#30D158 / #0A84FF / #FF9F0A / #FF453A"],
        ["状态文字色", "stateText 浅色", "stateText 深色（对比度 ≥ 4.5:1）"],
    ], width=900, size=12, row_h=27)
    cv.rrect(1020, e4 + 16, 900, 60, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(1036, e4 + 38, "深色下禁止：彩色阴影、渐变、发光、边框高光。", 12, RED, True, "lm")
    cv.text(1036, e4 + 58, "卡片只靠 8% 白底与页面底色区分。", 12, INK, False, "lm")
    dk = 0.45
    for i, (dark, nm) in enumerate([(False, "浅色"), (True, "深色")]):
        ox = 1020 + 120 + i * 300
        wb = Workbench(cv, ox, e4 + 96, dk, dark=dark, cmds=4)
        wb.page(agent="executing", pill_text="执行中", word="正在处理",
                desc="生成 Q4 评审会摘要", prog="det", prog_p=0.42, n=5,
                voice="executing", hint="生成 Q4 评审会摘要", hint_primary=True)
        cv.text(ox + 59, e4 + 96 + 418 + 20, nm, 13, INK, True, "mm")
    cv.text(1020, e4 + 96 + 418 + 46, "深色下卡片阴影不生效，靠 8% 白底与纯黑页面底色区分层级。",
            12, SUB, False, "lm")

    # ---- 动效总表 ----
    y3 = y2 + 920
    c5 = card(cv, 60, y3, 1880, 580, "状态切换动效总表（§9）—— 全部时长取自 motion.duration.*")
    rows_a = [
        ["胶囊底色变化", "background-color", "250ms", "fade"],
        ["胶囊文字变化", "opacity", "250ms", "fade"],
        ["胶囊脉冲点", "transform + opacity", "1200ms 循环", "ease-in-out"],
        ["状态句文本变化", "opacity", "250ms", "fade"],
        ["进度条填充变化", "width", "300ms", "standard"],
        ["进度条不确定滑动", "transform", "1200ms 循环", "ease-in-out"],
        ["语音键图标切换", "opacity + transform", "150ms", "fade"],
        ["内环出现 / 消失", "opacity", "250ms", "fade"],
        ["内环确定进度变化", "stroke-dashoffset", "300ms", "standard"],
        ["波形环出现 / 消失", "opacity", "250ms", "fade"],
        ["波形环脉动", "r", "≤ 33ms 跟随", "—"],
        ["提示行文本变化", "opacity", "250ms", "fade"],
    ]
    rows_b = [
        ["额度颜色切换", "color / background-color", "300ms", "standard"],
        ["骨架 ↔ 真实内容", "opacity", "250ms", "fade"],
        ["状态句行数变化", "布局重排（位移 20du）", "300ms", "standard"],
        ["空态 ↔ 日志卡", "opacity", "250ms", "fade"],
        ["错误态 ↔ 信息区", "opacity", "250ms", "fade"],
        ["StatusBanner 出现 / 消失", "高度 + opacity", "300ms", "standard"],
        ["Toast 出现", "opacity + transform", "250ms 淡入 + 300ms 滑入 8du", "fade + standard"],
        ["Toast 消失 / 被替换", "opacity", "150ms", "toastOut"],
        ["Toast 带高度变化", "高度（48 ↔ 64）", "300ms", "standard"],
        ["Sheet 展开 / 收起", "transform + 遮罩 opacity", "300ms", "spring / standard"],
        ["切页完成", "transform", "300ms", "standard"],
        ["切页回弹", "transform", "300ms", "spring"],
    ]
    cols = [("切换", 2.0), ("属性", 2.0), ("时长", 1.7), ("曲线", 1.5)]
    e5 = cv.table(80, c5, cols, rows_a, width=900, size=12, row_h=27)
    cv.table(1020, c5, cols, rows_b, width=900, size=12, row_h=27)
    cv.rrect(80, e5 + 18, 1840, 96, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(96, e5 + 42, "反馈上限：任何状态变化必须在 200ms 内给出第一帧可见反馈（motion.feedbackMax）。",
            12, INK, True, "lm")
    cv.text(96, e5 + 64, "动效时长只允许取 motion.duration.* 的五个值（standard 300 / spring 300 / press 100 / fade 250 / toastOut 150）",
            12, INK, False, "lm")
    cv.text(96, e5 + 86, "与三个循环周期（pulse 1200 / skeleton 1200 / indeterminate 1600）；组合不是新时长。",
            12, SUB, False, "lm")

    return cv.save(os.path.join(OUT, "s4-02-four-states-v2.png"))


# =====================================================================
# s5-01  手势仲裁 · 语音键 · 按压反馈 · 反馈时序
# =====================================================================
def s5_01():
    cv = Canvas(2000, 2580)
    y = title_block(cv, 60, 46, "5", "工作台 · 交互 · 手势仲裁与语音键",
                    "三层优先级、起点判定分区、swipe 判定、语音键完整时序、可点性、按压反馈、200ms 反馈时序")

    # ---- 手势仲裁 ----
    c1 = card(cv, 60, y, 940, 920, "手势仲裁（§2.1 / §2.3）—— 三层优先级与 swipe 判定")
    e1 = cv.table(80, c1, [("层", 0.4), ("名称", 1.2), ("说明", 3.4)], [
        ["1", "控件手势", "语音键、tile、卡片、Sheet、Toast 动作、Banner 动作。命中即独占，不再向下传递"],
        ["2", "页面内容手势", "信息区内容滚动（本页无）、Sheet 内滚动"],
        ["3", "导航手势", "横向切页。仅在前两层都未消费时生效"],
    ], width=900, size=12, row_h=27)
    cv.text(80, e1 + 18, "判定顺序：按触点起点定位控件 → 声明 CONSUME_ALL 则独占 → 否则按位移与角度判定 tap / swipe → tap 归控件，swipe 继续向下传递。",
            12, ACC, True, "lm")

    dk = 0.5
    ox, oy = 110, e1 + 44
    wb = Workbench(cv, ox, oy, dk, cmds=4)
    wb.page()
    zones = [(0, 40, "#FF3B30", "状态栏 40du", "CONSUME_ALL · 吞掉", -8),
             (40, 20, "#FF3B30", "PageIndicator 20du", "CONSUME_ALL · 吞掉", 12),
             (60, 524, "#007AFF", "信息区 60–584du", "tap 归控件 / swipe 切页", 0),
             (584, 180, "#34C759", "指令 tile 608–764du", "CONSUME_TAP · swipe 切页", 0),
             (764, 24, "#8E8E93", "语音提示行 764–788du", "无手势 · swipe 切页", 0),
             (788, 120, "#FF3B30", "语音键 788–908du", "CONSUME_ALL · 不切页", 0),
             (908, 20, "#8E8E93", "底部安全区 20du", "无手势 · swipe 切页", 0)]
    for y0, hh, col, nm, ds, dy in zones:
        cv.tint(wb.X(0), wb.Y(y0), wb.L(262), wb.L(hh), col, 0.22)
        cv.rect(wb.X(0), wb.Y(y0), wb.L(262), max(1, wb.L(1)), fill=col)
        zy = wb.Y(y0 + hh / 2)
        ly = zy + dy
        cv.line(wb.X(262) + 4, zy, wb.X(262) + 40, ly, col, 1)
        cv.circle(wb.X(262) + 40, ly, 4, fill=col)
        cv.text(wb.X(262) + 52, ly - 8, nm, 12, INK, True, "lm")
        cv.text(wb.X(262) + 52, ly + 9, ds, 11, SUB, False, "lm")
    cv.text(ox + 66, oy + 464 + 20, "分区示意（B 板 · 4 指令）", 11, TER, False, "mm")

    kv_rows(cv, 80, oy + 464 + 44, 900, [
        ("触发阈值", "位移 ≥ 24du（threshold.gesture.swipe）"),
        ("方向判定", "与水平线夹角 ≤ 30° 判横向；≥ 60° 判纵向；30°–60° 不判定，继续等待"),
        ("方向锁定", "一旦判定为横向或纵向，本次触摸内方向不再改变"),
        ("提交条件", "横向位移 ≥ 屏宽 × 0.35（= 92du）或释放速度 ≥ 600 du/s"),
        ("未达提交", "回弹到原页，300ms spring"),
        ("边界阻尼", "首页向右滑、末页向左滑时，位移 × 0.3（edgeDamping）"),
        ("跟手", "页面随手指实时平移，无延迟"),
    ], row_h=27, key_w=0.18)

    # ---- 语音键 ----
    c2 = card(cv, 1000, y, 940, 920, "语音键（§3）—— 核心规则、完整时序与可点性")
    e2 = kv_rows(cv, 1020, c2, 900, [
        ("开始", "单击（不用长按）"),
        ("结束并发送", "再次单击"),
        ("取消", "上滑超过 48du（voiceCancel），松开即取消"),
        ("最短录音", "300ms（voice.minMs）——不足视为误触，不发送"),
        ("最长录音", "60s（voice.maxMs）——到时自动结束并发送"),
        ("开始回执", "按下后 200ms 内必须出现聆听态第一帧（stop 图标 + 波形环）"),
        ("结束回执", "抬起后 200ms 内必须出现理解态第一帧（内环 + 锁定文本）"),
    ], row_h=27, key_w=0.22)
    e2b = cv.table(1020, e2 + 18, [("阶段", 0.8), ("用户动作", 1.5), ("系统响应", 3.2)], [
        ["待机", "单击", "100ms 按压 → 切「聆听」：stop 图标 + 波形环淡入 250ms + 提示行清空"],
        ["聆听", "说话", "提示行实时显示识别文本；波形环半径随音量 64–76du 脉动"],
        ["聆听", "再次单击", "切「理解」：图标缩到 28du + 不确定内环；提示行锁定已识别文本"],
        ["聆听", "上滑 > 48du 后松开", "切「待机」；提示行淡出回「点击说话」；出 info Toast「已取消」"],
        ["聆听", "上滑中（未松开）", "语音键不位移：scale 收到 0.94 + 底色渐变到 state.error + 波形环 68→64du 淡出；越过阈值提示行变「松开取消」"],
        ["聆听", "录音 < 300ms 就结束", "不发送，切「待机」，出 info Toast「说话时间太短」"],
        ["聆听", "满 60s", "自动切「理解」并发送；出 info Toast「已达最长录音时间」"],
        ["理解", "等待", "内环不确定旋转；Agent 胶囊转「思考中」"],
        ["理解 / 执行", "单击语音键", "取消当前任务：切「待机」，胶囊转「在线」，出 info Toast「已取消」"],
        ["执行", "等待", "内环确定进度；Agent 胶囊转「执行中」；进度条填充"],
        ["完成", "—", "回执 2000ms 后切「待机」；提示行淡出回「点击说话」"],
    ], width=900, size=12, row_h=27)
    cv.table(1020, e2b + 18, [("Agent 状态", 1.0), ("语音键", 0.8), ("说明", 3.2)], [
        ["在线", "可点", "正常开始录音"],
        ["思考", "可点", "上一条任务进行中；单击开始新录音会取消上一条，出 info Toast"],
        ["执行", "可点", "同上"],
        ["待授权", "可点", "语音键处于「理解」阶段冻结中；单击 = 取消当前任务"],
        ["异常", "可点", "正常录音；发送会入离线队列（断网）或失败出 error Toast"],
        ["断网", "可点", "正常录音；本地识别可用；录完入离线队列"],
        ["错误态 / 加载态", "可点", "同「异常」/ 同「在线」"],
        ["待授权 Sheet 打开", "不可点", "模态遮罩覆盖——唯一不可点的情况"],
    ], width=900, size=12, row_h=27)

    # ---- 起点判定表 ----
    y2 = y + 940
    c3 = card(cv, 60, y2, 1880, 500, "起点判定表（§2.2）—— tap 归控件，swipe 归导航")
    cols = [("起点", 2.0), ("声明", 1.3), ("tap", 1.5), ("横向 swipe", 1.0), ("纵向 swipe", 1.0)]
    cv.table(80, c3, cols, [
        ["状态栏 40du", "CONSUME_ALL", "吞掉", "吞掉", "吞掉"],
        ["PageIndicator 带", "CONSUME_ALL", "吞掉", "吞掉", "吞掉"],
        ["StatusBanner", "动作可点", "命中动作", "吞掉", "吞掉"],
        ["Toast", "不可点（error 动作可点）", "命中动作", "吞掉", "吞掉"],
        ["标题行 / 状态胶囊 / 状态句", "CONSUME_TAP", "打开 Agent 状态 Sheet", "切页", "无"],
        ["进度条", "无", "无", "切页", "无"],
        ["额度卡", "CONSUME_TAP", "打开额度 Sheet", "切页", "无"],
        ["日志卡标题「查看全部」", "CONSUME_TAP", "打开全部活动 Sheet", "切页", "无"],
        ["日志行", "CONSUME_TAP", "打开该条详情 Sheet", "切页", "无"],
        ["日志卡空白处", "无", "无", "切页", "无"],
    ], width=900, size=12, row_h=27)
    e3 = cv.table(1020, c3, cols, [
        ["指令 tile（有指令）", "CONSUME_TAP + 长按", "执行指令", "切页", "无"],
        ["指令 tile（空槽位）", "CONSUME_TAP", "打开指令配置 Sheet", "切页", "无"],
        ["语音提示行", "无", "无", "切页", "无"],
        ["语音键", "CONSUME_ALL", "开始 / 结束 / 取消", "不切页", "上滑取消"],
        ["Sheet 遮罩", "CONSUME_ALL", "关闭 Sheet（待授权除外）", "吞掉", "吞掉"],
        ["Sheet 拖拽柄 / 标题行", "CONSUME_ALL", "无", "吞掉", "下拉收起"],
        ["Sheet 内容区", "滚动", "命中项", "吞掉", "到顶下拉 = 收起"],
        ["信息区空白处", "无", "无", "切页", "无"],
        ["操作区空白处", "无", "无", "切页", "无"],
        ["底部安全区 20du", "无", "无", "切页", "无"],
    ], width=900, size=12, row_h=27)
    cv.rrect(80, e3 + 18, 1840, 76, 10, fill="#FFF8EC", outline="#FFD9A0", width=1)
    cv.text(96, e3 + 40, "只有语音键、状态栏、PageIndicator、Sheet 相关、Toast、Banner 会吞掉横向滑动。",
            12, AMB, True, "lm")
    cv.text(96, e3 + 60, "其余元素上横向滑动一律切页——包括额度卡、日志卡标题与日志行、指令 tile。",
            12, INK, False, "lm")
    cv.text(96, e3 + 78, "日志卡不是整卡可点：只有标题行的「查看全部」与每一条日志行是点击目标，卡片内边距与行间距是空白处。",
            12, SUB, False, "lm")

    # ---- 按压反馈 + 上滑取消 ----
    y3 = y2 + 520
    c4 = card(cv, 60, y3, 940, 940, "按压反馈（§4）与上滑取消的视觉（§3.3）")
    e4 = cv.table(80, c4, [("元素", 1.3), ("按下", 1.9), ("抬起", 1.5), ("备注", 1.9)], [
        ["语音键", "scale 0.96，100ms linear", "scale 1.0，100ms linear", "圆心不动"],
        ["指令 tile", "scale 0.96，100ms linear", "scale 1.0，100ms linear", "以 tile 中心为原点"],
        ["额度卡 / 日志卡", "scale 0.98，100ms linear", "scale 1.0，100ms linear", "面积大，0.96 会显得塌陷"],
        ["日志行", "底色 accent.soft，100ms", "恢复，100ms linear", "行不缩放，只换底色"],
        ["状态胶囊", "scale 0.96，100ms linear", "scale 1.0，100ms linear", "—"],
        ["状态句", "底色 accent.soft，100ms", "恢复，100ms linear", "与日志行一致"],
        ["Sheet 按钮", "scale 0.96，100ms linear", "scale 1.0，100ms linear", "—"],
        ["Sheet 拖拽柄", "变宽 36 → 44du，100ms", "恢复", "表示可拖拽"],
        ["Banner / Toast 动作", "文字透明度 0.5，100ms", "恢复", "文字按钮不做缩放"],
        ["进度条", "无反馈", "—", "只读"],
        ["空槽位", "scale 0.96，100ms linear", "scale 1.0，100ms linear", "空槽位也可点（进配置）"],
        ["状态栏 / PageIndicator", "无反馈", "—", "不可点"],
    ], width=900, size=12, row_h=27)
    e4b = kv_rows(cv, 80, e4 + 18, 900, [
        ("缩放曲线 / 时长", "linear（motion.curve.press）/ 100ms（motion.duration.press）"),
        ("缩放比例", "0.96（motion.pressScale），大卡片 0.98"),
        ("触觉反馈", "设备是否带马达上机阶段确认；若有，每次按压给一次 10ms 短震"),
        ("按下即反馈", "按压反馈在手指落下的同一帧启动，不等抬起"),
    ], row_h=27, key_w=0.24)
    cv.text(80, e4b + 20, "上滑取消的视觉（§3.3）—— 语音键不位移，改为四件事同时变", 13, INK, True, "lm")
    for i, (d, lb) in enumerate([(0, "位移 0du"), (24, "位移 24du"), (48, "位移 48du · 松开取消")]):
        cx = 150 + i * 220
        cy = e4b + 46 + 70
        big_voice(cv, cx, cy, "listening", k=1.0, cancel=d / 48.0)
        cv.text(cx, cy + 88, lb, 12, INK if i == 2 else SUB, i == 2, "mm")
    cv.text(700, e4b + 46 + 30, "scale 1.0 → 0.94", 12, INK, True, "lm")
    cv.text(700, e4b + 46 + 52, "底色 accent → state.error", 12, INK, False, "lm")
    cv.text(700, e4b + 46 + 74, "波形环 68 → 64du 淡出", 12, INK, False, "lm")
    cv.text(700, e4b + 46 + 96, "提示行 → 「松开取消」", 12, INK, False, "lm")
    cv.text(700, e4b + 46 + 122, "滑回 < 48du 全部复原", 12, SUB, False, "lm")
    cv.rrect(80, e4b + 230, 900, 76, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(96, e4b + 252, "为什么语音键不跟手位移：语音键只要上移 ≥ 24du 就会完全盖住提示行——",
            12, RED, True, "lm")
    cv.text(96, e4b + 272, "而越过阈值时提示行正好要显示「松开取消」，用户恰恰需要读到它。",
            12, INK, False, "lm")
    cv.text(96, e4b + 290, "上滑取消只在聆听阶段有效；理解 / 执行阶段的上滑不产生任何效果。",
            12, SUB, False, "lm")
    kv_rows(cv, 80, e4b + 324, 900, [
        ("长按计时期间", "第 1 层控件手势独占，横向滑动不切页"),
        ("长按失败", "手指移出 10du 或抬起即取消计时，无任何反馈"),
    ], row_h=27, key_w=0.24)

    # ---- 反馈时序 + 切页 ----
    c5 = card(cv, 1000, y3, 940, 940, "反馈时序（§10）、长按（§10.3）与切页规则（§9.2）")
    e5 = cv.table(1020, c5, [("环节", 2.2), ("时长", 1.3), ("计入 200ms 上限", 1.5)], [
        ["触摸事件 → 按压反馈启动", "≤ 16ms（1 帧）", "否（按下即反馈）"],
        ["按压反馈", "100ms linear", "否"],
        ["抬起 → 状态变化启动", "≤ 16ms", "是"],
        ["状态变化 → 第一帧可见", "≤ 84ms", "是"],
        ["抬起后合计", "≤ 100ms", "≤ 200ms ✓"],
    ], width=900, size=12, row_h=27)
    e5b = cv.table(1020, e5 + 18, [("动作", 1.6), ("反馈链", 3.4)], [
        ["单击语音键（待机 → 聆听）", "按压 100ms → stop 图标 150ms fade + 波形环 250ms fade → 提示行清空"],
        ["单击语音键（聆听 → 理解）", "按压 100ms → 图标 150ms fade/scale → 内环 250ms fade → 提示行锁定"],
        ["上滑取消", "跟手实时（无固定时长）→ 松开后 300ms spring 回位 + 切待机"],
        ["单击指令 tile", "按压 100ms → 胶囊 250ms fade 转「思考中」→ 状态句 250ms fade"],
        ["单击额度卡", "按压 100ms → Sheet 300ms spring 展开 + 遮罩淡入"],
        ["切页", "跟手实时 → 释放后 300ms standard 完成"],
        ["长按 tile 500ms", "500ms 后 tile 放大到 1.02（100ms）作为长按确认 → Sheet 300ms spring"],
        ["点 Banner「重试」", "文字变淡 100ms → Banner 300ms 转 pending「正在重试…」"],
    ], width=900, size=12, row_h=27)
    e5c = kv_rows(cv, 1020, e5b + 18, 900, [
        ("长按触发时长", "500ms"),
        ("长按位移容差", "手指移动 < 10du 才算长按；超过则转为 swipe 或 tap"),
        ("长按确认反馈", "元素 scale 1.0 → 1.02，100ms linear"),
        ("长按适用范围", "仅指令 tile（有指令时）；其他元素无长按行为"),
    ], row_h=27, key_w=0.24)
    e5d = kv_rows(cv, 1020, e5c + 18, 900, [
        ("方向", "横向滑动；向左 = 下一页，向右 = 上一页"),
        ("提交", "位移 ≥ 92du 或速度 ≥ 600 du/s"),
        ("跟手", "页面随手指实时平移；PageIndicator 同步插值（w₀ = 16 − 10p，w₁ = 6 + 10p，总宽恒 30du）"),
        ("边界", "首页向右 / 末页向左：位移 × 0.3 阻尼，释放后回弹"),
        ("回弹 / 完成", "300ms spring / 300ms standard"),
        ("页面生命周期", "切走 on_exit，切入 on_enter；工作台的语音任务不因切页中断"),
        ("待授权时切页", "升级为待授权 Sheet——切页手势被 Sheet 接管，不再切页"),
    ], row_h=27, key_w=0.20)
    cv.rrect(1020, e5d + 16, 900, 76, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1036, e5d + 38, "v1 只交付前 2 页（workbench / playing），因此使用点状指示器、20du 带，",
            12, INK, True, "lm")
    cv.text(1036, e5d + 58, "内容区 848du / 895du 成立。v1.1 交付 library / settings 时切到分段形态（32du 带），",
            12, INK, False, "lm")
    cv.text(1036, e5d + 76, "内容区全部 −12du（B 板 836du / A 板 883du），S3 的填充阶梯需重算。",
            12, SUB, False, "lm")

    return cv.save(os.path.join(OUT, "s5-01-gestures-voice-v2.png"))


# =====================================================================
# s5-02  五个 Sheet · Sheet 交互 · Toast 四型 · StatusBanner 两型
# =====================================================================
def s5_02():
    cv = Canvas(2000, 1780)
    y = title_block(cv, 60, 46, "5", "工作台 · 交互 · Sheet / Toast / StatusBanner",
                    "六个 Sheet 的实际形态与高度、Sheet 展开收起与关闭方式、Toast 四型、StatusBanner 两型")

    # ---- 六个 Sheet ----
    c1 = card(cv, 60, y, 1880, 680, "Sheet 实际形态（S4 §4.4 / S5 §5.2–§5.6）—— 同一时刻最多 1 个")
    kinds = [("auth", "待授权 Sheet", "237du · 不可拖拽 / 不可点遮罩"),
             ("agent", "Agent 状态 Sheet", "381du · 可下拉 / 可点遮罩"),
             ("quota", "额度明细 Sheet", "485du · 可下拉 / 可点遮罩"),
             ("detail", "活动详情 Sheet", "221du · 可下拉 / 可点遮罩"),
             ("all", "全部活动 Sheet", "557du · 固定最大 · 内容可滚动"),
             ("cmd", "指令配置 Sheet", "333du · 可下拉 / 可点遮罩")]
    base = c1 + 16 + 557
    for i, (kd, nm, ds) in enumerate(kinds):
        ox = 80 + i * 292
        draw_sheet(cv, ox, base - SHEET_H[kd], 1.0, kd)
        cv.text(ox + 131, base + 22, nm, 13, INK, True, "mm")
        cv.text(ox + 131, base + 42, ds, 11, SUB, False, "mm")

    # ---- Sheet 交互 ----
    y2 = y + 700
    c2 = card(cv, 60, y2, 940, 880, "Sheet 交互（§6）与高度 / 关闭方式")
    e2 = kv_rows(cv, 80, c2, 900, [
        ("展开", "300ms spring（overshoot），遮罩同步淡入"),
        ("收起", "300ms standard，遮罩同步淡出"),
        ("下拉收起阈值", "距离 ≥ 96du 或速度 ≥ 600 du/s（threshold.sheet）"),
        ("未达阈值", "回弹，300ms spring"),
        ("点遮罩", "关闭（待授权 Sheet 除外）"),
        ("拖拽柄", "拖拽中变宽 36 → 44du；全程可拖"),
        ("内容区下拉", "内容滚动到顶后继续下拉 = 收起 Sheet"),
        ("高度上限", "0.6 屏高；超出则内容区内部滚动，Sheet 高度不变"),
        ("高度下限", "200du"),
        ("Sheet 打开时", "吞掉所有切页手势；语音键被遮罩覆盖不可点"),
        ("多个 Sheet", "不可叠加——同一时刻最多 1 个 Sheet"),
    ], row_h=27, key_w=0.22)
    e2b = cv.table(80, e2 + 18, [("Sheet", 1.4), ("高度公式", 2.6), ("典型值", 1.0)], [
        ["待授权", "12 + 44 + 1 + 48·n + 16 + 48 + 20", "237du（n=2）"],
        ["Agent 状态", "12 + 44 + 1 + 48·k + 16 + 48 + 20", "381du（k=5）"],
        ["额度明细", "12 + 44 + 1 + 88 + 16 + 48·k + 16 + 48 + 20", "485du（k=5）"],
        ["活动详情", "12 + 44 + 1 + 20 + 20·L + 16 + 48 + 20", "221du（L=3）"],
        ["全部活动", "固定最大 0.6 屏高", "557du"],
        ["指令配置", "12 + 44 + 1 + 48·4 + 16 + 48 + 20", "333du"],
    ], width=900, size=12, row_h=27)
    e2c = cv.table(80, e2b + 18, [("Sheet", 1.4), ("下拉收起", 1.2), ("点遮罩关闭", 1.2), ("关闭按钮", 1.2), ("主操作", 2.0)], [
        ["待授权", "禁止", "禁止", "无", "拒绝 / 允许"],
        ["Agent 状态", "可", "可", "无", "取消任务（次级）"],
        ["额度明细", "可", "可", "无", "知道了（通栏）"],
        ["活动详情", "可", "可", "无", "知道了（通栏）"],
        ["全部活动", "可", "可", "无", "无"],
        ["指令配置", "可", "可", "无", "完成（通栏）"],
    ], width=900, size=12, row_h=27)
    cv.rrect(80, e2c + 16, 900, 76, 10, fill="#FFF4F4", outline="#FFC7C7", width=1)
    cv.text(96, e2c + 38, "待授权 Sheet 是唯一不可拖拽收起、不可点遮罩关闭的 Sheet。", 12, RED, True, "lm")
    cv.text(96, e2c + 58, "授权必须显式选择——无关闭按钮、拖拽柄不可下拉、点遮罩不关闭；唯一出口是「允许」或「拒绝」。",
            12, INK, False, "lm")
    cv.text(96, e2c + 76, "其余 Sheet 均可下拉收起、可点遮罩关闭。", 12, SUB, False, "lm")

    # ---- Toast + Banner ----
    c3 = card(cv, 1000, y2, 940, 880, "Toast 四型（§7）与 StatusBanner 两型（§8）")
    toasts = [("success", "已授权", None, None), ("info", "已加入待发送队列", None, None),
              ("warn", "本月额度仅剩 12%", "请及时补充额度", None),
              ("error", "发送失败", "网络不可达，请稍后重试", "知道了")]
    ty = c3
    for i, (kind, t, sub, act) in enumerate(toasts):
        h = 56 if sub else 40
        col = {"success": "#34C759", "info": "#007AFF", "warn": "#FF9F0A", "error": "#FF3B30"}[kind]
        cv.shadow(1020, ty, 222, h, 12, blur=14, dy=4, opacity=0.10)
        cv.rrect(1020, ty, 222, h, 12, fill="#FFFFFF", outline="#E5E5EA", width=1)
        icon_glyph(cv, {"success": "check", "info": "info", "warn": "warning", "error": "error"}[kind],
                   1020 + 24, ty + (20 if not sub else 22), 16, col, w=1.5)
        cv.text(1020 + 40, ty + 20, t, 14, INK, False, "lm")
        if sub:
            cv.text(1020 + 40, ty + 38, sub, 12, SUB, False, "lm")
        if act:
            cv.text(1020 + 222 - 16, ty + 20, act, 13, ACC, True, "rm")
        cv.text(1262, ty + h / 2, {"success": "success · 2000ms", "info": "info · 2000ms",
                                   "warn": "warn · 4000ms", "error": "error · 常驻 + 动作"}[kind],
                12, SUB, False, "lm")
        ty += h + 12
    cv.text(1020, ty + 6, "Toast 带高 = Toast 高 + 8du：单行 48du / 双行 64du（推挤内容，不覆盖）。",
            12, ACC, True, "lm")

    by = ty + 34
    for i, (kind, t, act) in enumerate([("error", "Agent 连接异常", "重试"),
                                        ("pending", "正在重连…", "取消")]):
        col = {"error": "#FF3B30", "pending": "#FF9F0A"}[kind]
        cv.rrect(1020, by, 222, 44, 12, fill=soft("#F5F5F7", col, 0.14),
                 outline=soft("#F5F5F7", col, 0.30), width=1)
        icon_glyph(cv, "error" if kind == "error" else "warning", 1020 + 26, by + 22, 20, col, w=1.8)
        cv.text(1020 + 44, by + 22, t, 14, INK, False, "lm")
        cv.text(1020 + 222 - 16, by + 22, act, 13, ACC, True, "rm")
        cv.text(1262, by + 22, "%s · 44du 固定 · 推挤内容" % kind, 12, SUB, False, "lm")
        by += 56

    e3 = kv_rows(cv, 1020, by + 14, 900, [
        ("Toast 数量", "最多 1 条（toast.maxVisible）"),
        ("Toast 替换", "新 Toast 出现时，旧 Toast 150ms 淡出后新 Toast 淡入"),
        ("Toast 时长", "success 2000ms · info 2000ms · warn 4000ms · error 常驻"),
        ("error Toast", "带「知道了」动作，可点；点击后 150ms 淡出"),
        ("其他 Toast", "不可点，不消费任何手势（横向滑动照常切页）"),
        ("Toast 位置", "推挤内容，不覆盖：单行 48du / 双行 64du"),
        ("Toast 出现 / 消失", "250ms fade"),
        ("Banner 数量", "最多 1 条，error > pending"),
        ("Banner 高度", "44du 固定，推挤内容"),
        ("Banner 动作", "可点（重试 / 知道了 / 取消）；文字透明度 0.5，100ms linear"),
        ("Banner 关闭", "不可滑动关闭、不可点空白关闭——只能通过动作按钮或条件解除"),
    ], row_h=27, key_w=0.22)
    cv.rrect(1020, e3 + 16, 900, 76, 10, fill="#F2F7FF", outline="#BBD9FF", width=1)
    cv.text(1036, e3 + 38, "分工：StatusBanner 表达「需要用户处理的持续状态」（断网 / 异常 / 额度耗尽），固定 44du 常驻；",
            12, INK, True, "lm")
    cv.text(1036, e3 + 58, "Toast 表达「已经发生的一次性事件回执」（已授权 / 已取消 / 已加入队列），48 / 64du 自动消失。",
            12, INK, False, "lm")
    cv.text(1036, e3 + 76, "两者都推挤内容、都不覆盖内容；Banner 不可滑动关闭，Toast 不可点（error 除外）。",
            12, SUB, False, "lm")

    return cv.save(os.path.join(OUT, "s5-02-sheets-v2.png"))


FIGS = {
    "s1-01": s1_01, "s1-02": s1_02, "s1-03": s1_03,
    "s2-01": s2_01, "s2-02": s2_02, "s2-03": s2_03, "s2-04": s2_04,
    "s3-01": s3_01, "s3-02": s3_02,
    "s4-01": s4_01, "s4-02": s4_02,
    "s5-01": s5_01, "s5-02": s5_02,
}

if __name__ == "__main__":
    keys = sys.argv[1:] or list(FIGS)
    for k in keys:
        print("->", FIGS[k]())
