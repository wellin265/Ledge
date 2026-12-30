# -*- coding: utf-8 -*-
"""
生成 S6–S9 约束文档的示意图。

    python design/src/gen_mockups.py            # 全部
    python design/src/gen_mockups.py s6-01      # 单张

输出到 assets/。所有数值取自 06–09 号约束文档正文，脚本与文档保持一致。
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from mockup_kit import (Canvas, Device, alpha_on, caption, chip, hexrgb, note,
                        title_block, DU_W, DU_H)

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


def card(cv, x, y, w, h, title=None, r=14):
    cv.rrect(x, y, w, h, r, fill=CARD, outline=LINE, width=1)
    if title:
        cv.text(x + 20, y + 26, title, 15, INK, True, "lm")
        return y + 50
    return y + 20


def formula(cv, x, y, lines, w, title=None):
    h = 26 * len(lines) + 40
    cv.rrect(x, y, w, h, 12, fill="#0F172A")
    if title:
        cv.text(x + 18, y + 22, title, 13, "#94A3B8", True, "lm")
        yy = y + 42
    else:
        yy = y + 18
    for ln in lines:
        cv.text(x + 18, yy, ln, 13, "#E2E8F0")
        yy += 26
    return y + h


# =====================================================================
# s6-01  页面拆解
# =====================================================================
def s6_01():
    cv = Canvas(2000, 1250)
    y = title_block(cv, 60, 46, "6", "正在播放 · 布局", "页面拆解：三个信息区元素 + 四个操作区元素，全部几何取自令牌")

    k = 1.05
    d1 = Device(cv, 150, y + 10, k)
    d1.page(view="lyrics")
    d2 = Device(cv, 500, y + 10, k)
    d2.page(view="queue", rows=4)

    cv.text(150, y - 6, "歌词态（默认）", 14, INK, True)
    cv.text(500, y - 6, "队列态（lyric 按钮切换）", 14, INK, True)

    X, Y = d1.X, d1.Y
    cv.dim_v(X(0) - 30, Y(60), Y(696), "信息区 636", RED)
    cv.dim_v(X(0) - 30, Y(712), Y(908), "操作区 196", RED)
    cv.dim_h(X(20), X(242), Y(928) + 20, "内容宽 222", RED, above=False)

    # 编号角标 + 引线
    badges = [(177, 0, "①"), (334, 0, "②"), (553, 0, "③"), (742, 0, "④"),
              (764, 30, "⑤"), (816, 0, "⑥"), (886, 0, "⑦")]
    bx = X(262) + 30
    for du, dx, tag in badges:
        cv.line(X(242), Y(du), bx + dx - 12, Y(du), GRN, 1)
        cv.circle(bx + dx, Y(du), 12, fill=GRN)
        cv.text(bx + dx, Y(du), tag, 13, "#FFFFFF", True, "mm")

    cv.para(150, Y(928) + 46,
            "内容区 848 = 信息区 636 + 分区间隙 16 + 操作区 196\n"
            "操作区恒定 196du：24 + 12 + 4 + 16 + 16 + 64 + 16 + 44",
            12, SUB, 400, 1.6)

    # 右侧规格表
    tx = 820
    ty = card(cv, tx, y - 6, 1120, 1010, "元素规格表")
    cv.table(tx + 20, ty, [("元素", 1.0), ("几何", 1.7), ("字号 / 颜色", 1.5), ("手势", 1.2)], [
        ["① 封面", "210×210du，x=26，圆角 20，shadow.card", "图片 210×210 解码", "不声明（只读）"],
        ["① 封面 · 无图", "bg.card + quota 图标 48du", "text.tertiary", "不声明"],
        ["② 曲目名", "222du 宽，居中，1–2 行", "title 22/600 · text.primary", "不声明"],
        ["② 来源", "222du 宽，居中，固定 1 行", "body 14/400 · text.secondary", "不声明"],
        ["③ 歌词区", "222 × slotH，行步进 26du", "body 14/400 · 三档着色", "CONSUME_VERTICAL"],
        ["③ 队列区", "222 × slotH，标题 16 + 条目 48", "caption 12/500 + body 14/500", "CONSUME_VERTICAL"],
        ["③ 队列缩略图", "40×40du，圆角 8du", "skeleton 底", "—"],
        ["④ 进度条轨道", "222×4du，圆角 2du", "skeleton → accent.base", "CONSUME_ALL"],
        ["④ 进度条柄", "直径 12du（拖拽 16du）", "bg.elevated + hairline", "CONSUME_ALL"],
        ["④ 进度条命中区", "222×44du（上下外扩 16）", "—", "CONSUME_ALL"],
        ["⑤ 时间行", "222×16du，左右各 111du", "caption 12/400 tabular", "不声明"],
        ["⑥ 播放键", "64du 正圆，居中", "accent.base + 图标 28du 白", "CONSUME_TAP"],
        ["⑥ 侧键", "48du 正圆，命中 48×64du", "图标 24du · text.primary", "CONSUME_TAP"],
        ["⑦ 辅助行", "44du 高，speaker / lyric 各 44×44", "图标 24du", "CONSUME_TAP"],
    ], width=1080, size=12, row_h=28)

    ny = ty + 430
    cv.rrect(tx + 20, ny, 1080, 108, 12, fill="#FFF8E6", outline="#F0D9A0", width=1)
    cv.text(tx + 40, ny + 26, "关键约束", 14, AMB, True, "lm")
    cv.para(tx + 40, ny + 44,
            "① 操作区恒定 196du，不随数据、不随视图变化——拇指热区在 B 板与 A 板位置完全一致。\n"
            "② 切视图只替换第三段：封面 210du、曲目信息 metaH、操作区 196du 全部不动。\n"
            "③ 信息区内容总高 ≡ infoH（恒等），歌词态空白恒为 0。",
            12, INK, 1020, 1.6)

    ny2 = ny + 124
    cv.rrect(tx + 20, ny2, 1080, 96, 12, fill="#EAF3FF", outline="#B8D4F5", width=1)
    cv.text(tx + 40, ny2 + 26, "为什么封面不可点", 14, ACC, True, "lm")
    cv.para(tx + 40, ny2 + 44,
            "封面 210×210du 是本页最大的区域。让它可点会让「想滚歌词却误触封面」成为高频误触，"
            "而封面本身没有任何独立语义需要点击。视图切换由 lyric 按钮独占，入口唯一。",
            12, INK, 1020, 1.6)

    return cv.save(os.path.join(OUT, "s6-01-playing-anatomy-v2.png"))


# =====================================================================
# s6-02  弹性规则
# =====================================================================
def s6_02():
    cv = Canvas(2000, 1320)
    y = title_block(cv, 60, 46, "6", "正在播放 · 布局", "弹性规则：11 种配置下的填充结果、三条公式、封面降档、队列留白例外")

    ty = card(cv, 60, y, 1180, 1120, "实际取值对照（S6 §4.2）")
    cv.table(60 + 20, ty, [("场景", 2.6), ("内容区", 0.8), ("infoH", 0.8), ("t", 0.5),
                           ("metaH", 0.8), ("slotH", 0.8), ("L", 0.6), ("Q", 0.6),
                           ("gap", 0.7), ("封面", 0.7), ("空白", 0.7)], [
        ["B 板 · 无覆盖层", "848", "636", "2", "104", "286", "11", "4", "23", "C0", "1"],
        ["B 板 · 无覆盖层", "848", "636", "1", "76", "314", "12", "5", "12", "C0", "2"],
        ["B 板 + Banner", "804", "592", "2", "104", "242", "9", "4", "8", "C0", "2"],
        ["B 板 + Toast（单行）", "800", "588", "2", "104", "238", "9", "3", "24", "C0", "22"],
        ["B 板 + Toast（双行）", "784", "572", "2", "104", "222", "8", "3", "24", "C0", "6"],
        ["B 板 + Banner + Toast（单行）", "756", "544", "2", "104", "194", "7", "3", "13", "C0", "0"],
        ["B 板 + Banner + Toast（双行）", "740", "528", "2", "104", "178", "7", "2", "24", "C0", "34"],
        ["B 板 + Banner + Toast（双行）", "740", "528", "1", "76", "206", "8", "3", "19", "C0", "0"],
        ["A 板 · 无覆盖层", "895", "683", "2", "104", "333", "13", "5", "17", "C0", "1"],
        ["A 板 · 无覆盖层", "895", "683", "1", "76", "361", "14", "6", "9", "C0", "4"],
        ["A 板 + Banner + Toast（双行）", "787", "575", "2", "104", "225", "8", "3", "24", "C0", "9"],
    ], width=1140, size=12, row_h=26)

    ny = ty + 336
    cv.rrect(80, ny, 1140, 96, 12, fill="#EAF7EE", outline="#B5DDBF", width=1)
    cv.text(100, ny + 26, "结论", 14, GRN, True, "lm")
    cv.para(100, ny + 44,
            "全部 11 种配置：L ≥ 7、Q ≥ 2、封面恒为 C0（210du）、队列空白 ≤ 34du（≤ maxBlank 48du）。"
            "歌词态空白恒为 0。infoH 下界 = 528du（B 板 · Banner + 双行 Toast）。",
            12, INK, 1100, 1.6)

    # 极端配置对照
    cy = ny + 130
    cv.text(80, cy, "极端配置对照：歌词区随 infoH 收缩，操作区不动", 14, INK, True, "lm")
    for i, (nm, ih, L, sh) in enumerate([("B 板 · 无覆盖层", 636, 11, 286),
                                         ("B 板 + Banner + 双行 Toast", 528, 7, 178)]):
        ox = 180 + i * 240
        d = Device(cv, ox, cy + 30, 0.62)
        d.page(view="lyrics", info_h=ih)
        cv.text(ox, cy + 12, nm, 12, INK, True)
        cv.dim_v(d.X(0) - 16, d.Y(410), d.Y(410 + sh), "slotH %d" % sh, GRN)

    cv.para(660, cy + 40,
            "操作区恒定 196du——无论歌词区剩 11 行还是 7 行，拇指热区位置完全一致。\n\n"
            "· 上：infoH = 636du → slotH 286du → L = 11 行\n"
            "· 下：infoH = 528du → slotH 178du → L = 7 行\n\n"
            "封面不降档（恒 210du）：slotH 下界 178du 仍容得下 7 行歌词，"
            "降档只会让封面在窄屏上显得更小、且破坏与队列态的几何一致性。\n\n"
            "A 板（内容区 895du）同一套公式给出 slotH 333du → L = 13 行，"
            "封面同样 210du，不放大到 300du——放大后两侧会各留 6du 以上空白，"
            "且与 cover.max = 300du 的语义（横屏上限）冲突。",
            12, INK, 580, 1.65)

    # 右列
    rx = 1280
    ry = card(cv, rx, y, 660, 330, "三条公式（S6 §4.1）")
    formula(cv, rx + 20, ry, [
        "metaH  = 24 + 28·t + 4 + 20",
        "slotH  = infoH − 12 − coverD − metaH − 24",
        "L      = floor( (slotH + 6) / 26 )",
        "",
        "avail  = slotH − 24",
        "Qmax   = floor( (avail + 8) / 56 )",
        "Q      = min( 队列长度 , Qmax )",
        "base   = 48·Q + 8·(Q − 1)",
        "extra  = avail − base",
    ], 620, "du 为单位；t = 曲目名行数")

    ry2 = card(cv, rx, y + 350, 660, 250, "封面降档（仅 L1–L4 兜底）")
    cv.table(rx + 20, ry2, [("档", 0.6), ("coverD", 1.0), ("触发条件", 2.0)], [
        ["C0", "210du", "L ≥ 4（默认，v1 全部配置）"],
        ["C1", "180du", "L < 4"],
        ["C2", "150du", "仍 L < 4"],
        ["C3", "120du", "仍 L < 4"],
        ["C4", "96du", "仍 L < 4（下界，不再下调）"],
    ], width=620, size=12, row_h=24)

    ry3 = card(cv, rx, y + 620, 660, 230, "队列态空白分配")
    cv.para(rx + 20, ry3,
            "Q == Qmax（队列足够长）：\n"
            "  gap = clamp(8 + extra/(Q−1), 8, 24)\n"
            "  空白 = extra − (gap−8)·(Q−1) ≤ 48du\n\n"
            "Q < Qmax（队列不足）：\n"
            "  rowH = clamp(48 + extra/Q, 48, 72)\n"
            "  仍不足 → 保留底部留白 + 尾部提示「没有更多内容了」",
            12, INK, 620, 1.6)

    ry4 = card(cv, rx, y + 870, 660, 280, "队列区留白例外（S6 §4.5）")
    cv.rrect(rx + 20, ry4, 620, 190, 10, fill="#FFF4F4", outline="#F2C2C2", width=1)
    cv.para(rx + 38, ry4 + 16,
            "当队列条目数 Q 小于 Qmax 时，条目高度先在 48–72du 内自适应放大；仍不足时保留底部留白。"
            "该留白不受 layout.maxBlank = 48du 约束。\n\n"
            "理由：队列是「有多少显示多少」的列表，条目不足是真实数据状态（用户只有两条录音），"
            "不是布局缺陷。把空白塞满会误导用户以为还有内容。\n\n"
            "这是 layout.maxBlank 的唯一例外，写入 lint L08 白名单。",
            12, INK, 584, 1.6)

    return cv.save(os.path.join(OUT, "s6-02-playing-fill-v2.png"))


# =====================================================================
# s7-01  状态总览
# =====================================================================
def s7_01():
    cv = Canvas(1760, 2900)
    y = title_block(cv, 60, 46, "7", "正在播放 · 状态", "播放四态 · 视图两态 · 歌词四态 · 四态视觉 · 深色模式")

    k = 0.82
    cw, gap = DU_W * k, 56
    cols = 5
    x0 = 60
    rows = [
        [("播放中", dict(player="playing")),
         ("已暂停", dict(player="paused")),
         ("缓冲中", dict(player="buffering")),
         ("已结束", dict(player="ended", progress=1.0)),
         ("队列态", dict(view="queue", rows=4))],
        [("歌词 · 手动滚动中", dict(lyric="manual")),
         ("歌词 · 无歌词", dict(lyric="none")),
         ("加载态", dict(page_state="loading")),
         ("空态", dict(page_state="empty")),
         ("错误态", dict(page_state="error"))],
        [("深色 · 播放中", dict(dark=True)),
         ("深色 · 队列态", dict(view="queue", rows=4, dark=True)),
         ("深色 · 错误态", dict(page_state="error", dark=True)),
         ("静音（speaker 转 tertiary）", dict(muted=True)),
         ("队列 · 云端不可用", dict(view="queue", rows=4, unavailable=(1, 2)))],
    ]

    cy = y
    for ri, row in enumerate(rows):
        for ci, (name, opts) in enumerate(row):
            ox = x0 + ci * (cw + gap)
            opts = dict(opts)
            dark = opts.pop("dark", False)
            d = Device(cv, ox, cy + 30, k, dark=dark)
            d.page(**opts)
            cv.text(ox, cy + 4, name, 13, INK, True)
        cy += DU_H * k + 100

    # 右下角说明
    bx = 60
    by = cy + 10
    cv.rrect(bx, by, 1640, 150, 12, fill=CARD, outline=LINE, width=1)
    cv.text(bx + 24, by + 28, "铁律：四态只替换信息区", 15, INK, True, "lm")
    cv.para(bx + 24, by + 48,
            "状态栏 / PageIndicator / 覆盖层 / 操作区几何在任何状态下都不变；操作区控件在四态下只允许置灰"
            "（LV_OPA_40 + 清除 CLICKABLE），不允许移动或隐藏。speaker 在四态下始终可点——音量与页面状态正交。",
            12, INK, 1590, 1.6)

    return cv.save(os.path.join(OUT, "s7-01-playing-states-v2.png"))


# =====================================================================
# s7-02  动效总表 + 状态机 + 自动回归 + 音量 Sheet
# =====================================================================
def s7_02():
    cv = Canvas(2000, 1420)
    y = title_block(cv, 60, 46, "7", "正在播放 · 状态", "状态切换动效总表 · 状态机 · 自动回归时序 · 音量 Sheet")

    ty = card(cv, 60, y, 1020, 1110, "状态切换动效总表（S7 §10）")
    cv.table(60 + 20, ty, [("从 → 到", 2.0), ("元素", 1.5), ("动效", 2.0), ("时长", 1.1)], [
        ["播放中 → 已暂停", "播放键图标", "交叉淡入 pause → play", "250ms fade"],
        ["播放中 → 已暂停", "播放键", "scale 1.0 → 0.94 → 1.0", "100 + 100ms"],
        ["播放中 → 缓冲中", "播放键", "淡入 12du 不确定环（半径 18）", "250ms fade"],
        ["缓冲中 → 播放中", "播放键", "淡出不确定环", "250ms fade"],
        ["已结束 → 播放中", "进度条填充", "回退到 0 后重新推进", "300ms standard"],
        ["任意 → 切条", "封面 / 曲目名 / 来源 / 第三段", "交叉淡入替换", "250ms fade"],
        ["任意 → 切条", "进度条填充", "回退到 0", "300ms standard"],
        ["任意 → 切条", "播放键", "保持 pause，不闪动", "—"],
        ["歌词态 <-> 队列态", "第三段", "交叉淡入", "250ms fade"],
        ["歌词态 <-> 队列态", "lyric 图标", "换色（填充 <-> 线性）", "250ms fade"],
        ["歌词态 <-> 队列态", "歌词滚动位置", "回归当前句居中", "300ms standard"],
        ["同步中 → 手动滚动中", "提示条", "淡入", "250ms fade"],
        ["手动滚动中 → 同步中", "提示条 + 歌词滚动", "淡出 + 回归居中", "250 + 300ms"],
        ["歌词加载中 → 有歌词", "歌词区", "骨架 → 真实歌词", "250ms fade"],
        ["有歌词 → 无歌词", "歌词区", "歌词 → noLyrics 空态", "250ms fade"],
        ["正常 → 静音", "speaker 图标", "换色 text.secondary → tertiary", "250ms fade"],
        ["正常 → 加载 / 空 / 错误态", "信息区", "真实内容 → 骨架 / 空态 / 错误态", "250ms fade"],
        ["任意 → 拖拽中", "拖拽柄", "12 → 16du", "100ms linear"],
        ["拖拽中 → 任意", "拖拽柄", "16 → 12du", "100ms linear"],
        ["断网 → 联网", "歌词区 / 队列条目", "换内容 / 换色", "250ms fade"],
        ["浅色 <-> 深色", "全页", "重刷样式（无过渡）", "—"],
    ], width=980, size=12, row_h=24)

    # 自动回归时序（放在左卡下半）
    cv.text(80, ty + 620, "自动回归时序（lyric.autoReturnMs = 5000ms）", 14, INK, True, "lm")
    bx, bw = 80, 960
    by = ty + 680
    cv.line(bx, by, bx + bw, by, LINE, 2)
    for i, t in enumerate(["0s 松手", "1s", "2s", "3s", "4s", "5s"]):
        x = bx + bw * i / 5.0
        cv.line(x, by - 6, x, by + 6, LINE, 2)
        cv.text(x, by + 16, t, 11, SUB, False, "ma")
    cv.rrect(bx, by - 26, bw, 20, 6, fill="#EAF3FF")
    cv.text(bx + 10, by - 16, "手动滚动中 · 提示条「N 秒后回到当前句」每秒更新一次", 11, ACC, True, "lm")
    cv.rrect(bx + bw * 5 / 6.0, by - 26, bw / 6.0, 20, 6, fill="#EAF7EE")
    cv.text(bx + bw * 5 / 6.0 + 8, by - 16, "回归", 11, GRN, True, "lm")

    cv.para(80, by + 50,
            "· 触发：用户纵向滚动歌词区并松手 → 进入「手动滚动中」，提示条 250ms fade 出现\n"
            "· 倒计时：文字显示 5 / 4 / 3 / 2 / 1 秒，每秒更新一次（不是每帧）\n"
            "· 回归：300ms standard 滚回当前句居中，提示条 250ms fade 消失\n"
            "· 中断：回归前再次滚动 → 计时重置为 5000ms\n"
            "· 手动触发：点击提示条 → 立即回归（不等 5 秒）\n"
            "· 提示条 222×24du，浮在渐隐遮罩之上，不占布局高度",
            12, INK, 960, 1.6)

    ny2 = by + 178
    cv.rrect(80, ny2, 960, 140, 10, fill="#FFF8E6", outline="#F0D9A0", width=1)
    cv.text(98, ny2 + 24, "动效取值约束（S1 §7）", 13, AMB, True, "lm")
    cv.para(98, ny2 + 42,
            "时长只能取 motion.duration.* 五个值：press 100ms / fade 250ms / standard 300ms / spring 300ms / "
            "sheet 300ms；循环动效只允许 1200ms（缓冲环）与 1600ms（骨架呼吸）。\n"
            "缓动只能取 lv_anim_path_linear / ease_out / ease_in_out / overshoot；"
            "禁止自定义贝塞尔。禁止超过 300ms 的状态过渡——超过会让 262du 宽的屏显得迟钝。",
            12, INK, 924, 1.6)

    # 状态机
    rx = 1120
    ry = card(cv, rx, y, 820, 500, "状态机（S7 §11）")
    cv.table(rx + 20, ry, [("事件", 1.6), ("迁移", 2.6)], [
        ["player.toggle", "Playing <-> Paused；Ended → Playing（从头）"],
        ["player.prev", "positionMs > 3000 → seek 0；否则 currentIndex − 1"],
        ["player.next", "currentIndex + 1；越界则回弹 + Toast"],
        ["player.seek(ms)", "positionMs = ms；manualScrollMs = 0；status = Synced"],
        ["lyric.seek(index)", "positionMs = lines[index].startMs；status = Synced"],
        ["positionMs ≥ durationMs", "有下一条 → 切条；无 → Ended"],
        ["纵向滚动歌词松手", "status = ManualScroll；manualScrollMs = 5000"],
        ["manualScrollMs 归零", "status = Synced"],
        ["view.toggle", "Lyrics <-> Queue"],
        ["queue.play(index)", "currentIndex = index；seek 0；Playing；view = Lyrics"],
        ["player.retry", "page.state = Loading → 重新加载"],
    ], width=780, size=12, row_h=24)

    ny = ry + 336
    cv.rrect(rx + 20, ny, 780, 110, 10, fill="#EAF3FF", outline="#B8D4F5", width=1)
    cv.text(rx + 38, ny + 24, "四条不变量", 13, ACC, True, "lm")
    cv.para(rx + 38, ny + 42,
            "① lyric.currentIndex 永远由 positionMs 推导，不独立存储。\n"
            "② view.mode 在 queue.play 后强制回 Lyrics。\n"
            "③ page.state ≠ Normal 时 player.state 固定 Paused 且三键置灰。\n"
            "④ volume 与 page.state 正交——四态下 speaker 始终可点。",
            12, INK, 744, 1.55)

    # 音量 Sheet
    ry3 = card(cv, rx, y + 520, 820, 590, "音量 Sheet（S7 §6.1，总高 209du）")
    kk = 1.7
    sx, sy = rx + 30, ry3 + 20
    sw, sh = 262 * kk, 209 * kk
    cv.rrect(sx, sy, sw, sh, 20 * kk, fill="#FFFFFF", outline=LINE, width=1)
    cv.rrect(sx + 113 * kk, sy + 8 * kk, 36 * kk, 4 * kk, 2 * kk, fill="#C7C7CC")
    cv.text(sx + 20 * kk, sy + (12 + 22) * kk, "音量", 17 * kk, INK, True, "lm")
    cv.rect(sx, sy + (12 + 44) * kk, sw, 1, fill="#00000014")
    r0 = sy + (12 + 44 + 1 + 12) * kk
    Device(cv, sx, sy, kk)._icon("speaker", 30, 91, 20, "#6E6E73")
    cv.rrect(sx + 48 * kk, r0 + 20 * kk, 146 * kk, 4 * kk, 2 * kk, fill="#00000014")
    cv.rrect(sx + 48 * kk, r0 + 20 * kk, 146 * 0.6 * kk, 4 * kk, 2 * kk, fill=ACC)
    cv.circle(sx + (48 + 146 * 0.6) * kk, r0 + 22 * kk, 8 * kk, fill="#FFFFFF",
              outline="#00000029", width=1)
    cv.text(sx + 242 * kk, r0 + 22 * kk, "60%", 12 * kk, SUB, False, "rm")
    byy = r0 + (44 + 16) * kk
    cv.rrect(sx + 20 * kk, byy, 222 * kk, 48 * kk, 12 * kk, fill=ACC)
    cv.text(sx + 131 * kk, byy + 24 * kk, "完成", 14 * kk, "#FFFFFF", True, "mm")

    cv.para(sx + sw + 24, ry3 + 16,
            "· 拖拽柄 36×4du\n  （拖拽中 44×4du）\n"
            "· 标题「音量」\n  headline 17/600\n"
            "· 分隔线 line.hairline\n"
            "· 滑块行 44du：\n  speaker 20 + 8 +\n  轨道 146 + 8 +\n  百分比 40\n"
            "· 轨道 4du 圆角 2du\n  柄 16du（拖拽 20du）\n"
            "· 主操作「完成」\n  222×48du 通栏\n"
            "· 下内边距 20du\n"
            "· 命中区 146×44du\n  无刻度\n"
            "· 拖到 0 = 静音\n  不设独立静音键\n"
            "· 打开 / 调整音量\n  均不暂停播放",
            12, INK, 220, 1.55)

    cv.rrect(rx + 20, ry3 + 400, 780, 150, 10, fill="#F7F7F9", outline=LINE, width=1)
    cv.text(rx + 38, ry3 + 424, "深色模式（S7 §9）", 13, INK, True, "lm")
    cv.para(rx + 38, ry3 + 442,
            "· 深色下阴影全部失效（material.shadow 在深色不生效），卡片改用 bg.card = #FFFFFF14 描边区分\n"
            "· 歌词三档色改用 text.tertiary / text.primary / text.secondary，深色下对比度仍 ≥ 4.5:1\n"
            "· 封面图片不叠暗化层；无图占位改用 skeleton 底 + hairline 描边\n"
            "· 切换深浅色不做过渡动画，直接重刷样式——过渡会让 262du 宽的屏在 250ms 内出现两次全屏重绘",
            12, INK, 744, 1.6)

    return cv.save(os.path.join(OUT, "s7-02-playing-motion-v2.png"))


# =====================================================================
# s8-01  手势仲裁 + 动作总表
# =====================================================================
def s8_01():
    cv = Canvas(2000, 1560)
    y = title_block(cv, 60, 46, "8", "正在播放 · 交互", "手势仲裁三层 · 起点判定分区 · 40 条用户动作总表 · TransportBar 与进度条时序")

    # 起点判定分区
    ty = card(cv, 60, y, 640, 800, "起点判定分区（S8 §3.2）")
    d = Device(cv, 90, ty + 6, 0.82)
    d.page(view="lyrics")

    def zone(x0, y0, w, h, color, alpha):
        cv.tint(d.X(x0), d.Y(y0), d.L(w), d.L(h), color, alpha)
        cv.rrect(d.X(x0), d.Y(y0), d.L(w), d.L(h), d.L(6), outline=color, width=1.5)

    zone(20, 718, 222, 44, "#FF3B30", 0.18)      # 进度条命中区（含时间行上半）
    zone(20, 410, 222, 286, "#34C759", 0.10)     # 歌词区
    zone(99, 784, 64, 64, "#007AFF", 0.20)       # 播放键
    zone(27, 784, 48, 64, "#007AFF", 0.14)       # 上一条
    zone(187, 784, 48, 64, "#007AFF", 0.14)      # 下一条
    zone(20, 864, 44, 44, "#FF9F0A", 0.20)       # speaker
    zone(198, 864, 44, 44, "#FF9F0A", 0.20)      # lyric
    zone(26, 72, 210, 210, "#8E8E93", 0.14)      # 封面
    zone(20, 306, 222, 80, "#8E8E93", 0.14)      # 曲目信息
    zone(20, 764, 222, 16, "#8E8E93", 0.20)      # 时间行下半

    lx = 340
    ly = ty + 10
    for c, n, s in [("#FF3B30", "CONSUME_ALL", "横向滑动不切页（进度条）"),
                    ("#34C759", "CONSUME_VERTICAL", "纵向滚动 · 横向切页"),
                    ("#007AFF", "CONSUME_TAP", "tap 归控件 · swipe 归导航"),
                    ("#FF9F0A", "CONSUME_TAP", "辅助行两个按钮"),
                    ("#8E8E93", "不声明", "只读，横向滑动照常切页")]:
        cv.rrect(lx, ly, 14, 14, 4, fill=c)
        cv.text(lx + 24, ly + 7, n, 12, INK, True, "lm")
        cv.text(lx + 24, ly + 24, s, 11, SUB, False, "lm")
        ly += 46

    cv.para(lx, ly + 10,
            "三层优先级\n"
            "① 覆盖层：Sheet 打开 → 吞掉一切\n"
            "② 控件声明：起点命中控件 → 按声明消费\n"
            "③ 导航器：未被消费 → 横向 swipe 切页\n\n"
            "swipe 判定（沿用 S2 §5.2）\n"
            "· 阈值 24du\n"
            "· ≤ 30° 横向 / ≥ 60° 纵向\n"
            "· 30°–60° 死区，不判定",
            12, INK, 340, 1.6)

    cv.para(lx, ly + 200,
            "进度条命中区 222×44du 以轨道为中线上下各外扩 16du，覆盖 718–762du，与时间行（752–768du）重叠 10du。"
"时间行不声明手势，重叠部分按进度条处理——时间行是只读文本，没有可被抢走的语义。",
            11, SUB, 340, 1.55)

    # 动作总表
    ty2 = card(cv, 740, y, 1200, 800, "用户动作总表（S8 §2，40 条）")
    left = [
        ["1", "单击播放键（播放中）", "暂停"],
        ["2", "单击播放键（已暂停）", "继续播放"],
        ["3", "单击播放键（缓冲中）", "暂停，缓冲环消失"],
        ["4", "单击播放键（已结束）", "从 0 重新播放本条"],
        ["5", "单击上一条（已播 > 3s）", "回到本条开头，不切条"],
        ["6", "单击上一条（≤ 3s，有上一条）", "切到上一条，从 0 播放"],
        ["7", "单击上一条（≤ 3s，无上一条）", "spring 回弹 + Toast「已经是第一条」"],
        ["8", "单击下一条（有下一条）", "切到下一条，从 0 播放"],
        ["9", "单击下一条（无下一条）", "spring 回弹 + Toast「已经是最后一条」"],
        ["10", "按下进度条轨道任意位置", "跳位 + 柄放大 + 进入跟手"],
        ["11", "横向拖拽进度条", "填充跟手 · 时间实时 · 歌词跟随"],
        ["12", "松开进度条", "提交 seek · 柄缩回 · 歌词回归"],
        ["13", "拖拽到 0% / 100% 之外", "钳制到边界，不做阻尼"],
        ["14", "单击歌词行", "seek 到该句 + 转当前句 + 滚到居中"],
        ["15", "纵向滑动歌词区", "跟手滚动 → 惯性 → 手动滚动中"],
        ["16", "横向滑动歌词区", "交给导航器 → 切页（播放不中断）"],
        ["17", "30°–60° 斜向滑动歌词区", "死区：歌词不动、页面不动"],
        ["18", "单击「N 秒后回到当前句」", "立即回归，提示条淡出"],
        ["19", "手动滚动后等待 5 秒", "自动回归当前句"],
        ["20", "单击队列条目（后续）", "切条并播放 + 强制回歌词态"],
    ]
    right = [
        ["21", "单击队列条目（当前）", "player.seek(0)，播放状态不变"],
        ["22", "单击队列条目（云端不可用）", "Toast「该内容在云端，联网后可播放」"],
        ["23", "纵向滑动队列区", "跟手滚动 + 惯性（无自动回归）"],
        ["24", "横向滑动队列区", "交给导航器 → 切页"],
        ["25", "单击 lyric 按钮", "歌词态 <-> 队列态"],
        ["26", "单击 speaker 按钮", "打开音量 Sheet（209du）"],
        ["27", "拖拽音量滑块", "实时调音量，不暂停播放"],
        ["28", "音量拖到 0", "进入静音态，speaker 转 tertiary"],
        ["29", "点遮罩 / 下拉 / 「完成」", "关闭 Sheet（300ms standard）"],
        ["30", "横向滑动封面", "交给导航器 → 切页"],
        ["31", "横向滑动曲目名 / 来源 / 时间行", "交给导航器 → 切页"],
        ["32", "纵向滑动封面 / 曲目信息", "无响应（只有第三段可纵向滚动）"],
        ["33", "单击封面", "无响应（210×210du 可点区会高频误触）"],
        ["34", "长按任意元素", "无响应（本页不做长按）"],
        ["35", "从本页切到工作台", "播放继续；工作台不受影响"],
        ["36", "从工作台切回本页", "进度 / 时间 / 歌词立即同步，无追赶动画"],
        ["37", "单击空态「去工作台」", "切到工作台页"],
        ["38", "单击错误态「重试」", "player.retry → 加载态"],
        ["39", "播完（无用户动作）", "有下一条自动切条；无则停在已结束 + Toast"],
        ["40", "拖拽 Sheet 下拉 > 96du", "收起 Sheet"],
    ]
    for i, rows in enumerate((left, right)):
        cv.table(760 + i * 590, ty2, [("#", 0.35), ("用户动作", 2.0), ("系统响应", 2.3)], rows,
                 width=570, size=11, row_h=22)

    cv.rrect(760, ty2 + 560, 1160, 62, 10, fill="#FFF4F4", outline="#F2C2C2", width=1)
    cv.text(780, ty2 + 586, "任何不在表中的动作都是无响应——包括长按、双击、捏合、摇一摇。",
            13, RED, True, "lm")

    # 时序
    ty3 = card(cv, 60, y + 820, 1880, 570, "TransportBar 与进度条时序（S8 §4 / §5）")
    rows = [
        ["播放键 · 播放中", "单击", "切「已暂停」；音频暂停；填充停住",
         "按压 100ms → 图标 pause→play 250ms 交叉淡入 + 键 scale 1.0→0.94→1.0"],
        ["播放键 · 已暂停", "单击", "切「播放中」；从停住处继续",
         "按压 100ms → 图标 play→pause 250ms 交叉淡入 + 键 scale 脉冲"],
        ["播放键 · 缓冲中", "单击", "切「已暂停」；缓冲环 250ms fade 消失", "同「播放中」"],
        ["播放键 · 已结束", "单击", "seek(0) + 切「播放中」", "按压 100ms → 进度条 300ms 回退 → 图标切换"],
        ["上一条 · > 3s", "单击", "seek(0)，不切条", "按压 100ms → 填充 300ms 回退 → 歌词 300ms 回归第 0 句"],
        ["上一条 · ≤ 3s 有上一条", "单击", "切到上一条，从 0 播放", "按压 100ms → 切条动效 250ms fade"],
        ["上一条 · ≤ 3s 无上一条", "单击", "不切条", "按压 100ms → 侧键 300ms spring 回弹 → info Toast"],
        ["进度条 · 按下", "按下轨道某处", "填充跳位；currentIndex 推导更新",
         "柄 12→16du 100ms linear，与跳位同帧"],
        ["进度条 · 拖拽中", "横向移动", "填充跟手；时间行实时；歌词当前句跟随",
         "跟手实时（无固定时长）；音频继续播放，不暂停"],
        ["进度条 · 移出命中区", "纵向 > 44du", "继续跟手，x 仍有效；不取消", "—"],
        ["进度条 · 松手", "松开", "提交 seek；音频从新位置继续",
         "柄 16→12du 100ms；歌词 300ms standard 回归居中"],
        ["进度条 · 边界", "拖到 0% / 100% 之外", "钳制到边界", "柄贴边，无阻尼"],
    ]
    cv.table(80, ty3, [("场景", 1.5), ("用户动作", 1.1), ("系统响应", 2.4), ("反馈链", 3.0)], rows,
             width=1840, size=12, row_h=24)

    ny = ty3 + 366
    cv.rrect(80, ny, 1840, 90, 10, fill="#EAF3FF", outline="#B8D4F5", width=1)
    cv.text(100, ny + 24, "为什么进度条两端不做阻尼", 13, ACC, True, "lm")
    cv.para(100, ny + 42,
            "切页的边界阻尼（×0.3）是为了表达「没有下一页」。进度条的两端是真实的数据边界（0% 和 100%），"
            "钳制到边界并保持跟手，用户能明确知道「拖到头了」。加阻尼反而会让用户以为还能拖得更远。",
            12, INK, 1800, 1.6)

    return cv.save(os.path.join(OUT, "s8-01-playing-gestures-v2.png"))


# =====================================================================
# s8-02  歌词手势 + 视图切换 + 音量 + 按压反馈
# =====================================================================
def s8_02():
    cv = Canvas(2000, 1470)
    y = title_block(cv, 60, 46, "8", "正在播放 · 交互", "歌词区四种手势 · 视图切换 · 按压反馈 · 反馈时序")

    # ---- 左：歌词区四种手势 ----
    ty = card(cv, 60, y, 900, 760, "歌词区四种手势（S8 §6）")
    d = Device(cv, 90, ty, 0.64)
    d.page(view="lyrics", lyric="manual")
    # 手势示意：设备上只画箭头与命中区，不放文字（文字放在下方图例）
    cv.tint(d.X(20), d.Y(410), d.L(222), d.L(286), "#007AFF", 0.10)
    cv.rrect(d.X(20), d.Y(410), d.L(222), d.L(286), d.L(8), outline=ACC, width=1.5)
    ax, ay = d.X(131), d.Y(430)
    cv.line(ax, ay, ax, ay + 90, "#34C759", 3)
    cv.poly([(ax - 8, ay + 82), (ax + 8, ay + 82), (ax, ay + 98)], fill="#34C759")
    bx, by = d.X(60), d.Y(600)
    cv.line(bx, by, bx + 90, by, "#FF9F0A", 3)
    cv.poly([(bx + 82, by - 8), (bx + 82, by + 8), (bx + 98, by)], fill="#FF9F0A")
    cv.circle(d.X(131), d.Y(520), 10, outline=RED, width=2)

    ly = d.Y(928) + 18
    for i, (col, txt) in enumerate([("#34C759", "纵向拖动 → 滚动歌词"),
                                     ("#FF9F0A", "横向拖动 → 交给导航器切页"),
                                     (RED, "单击歌词行 → seek 到该句")]):
        yy = ly + i * 20
        cv.circle(98, yy, 5, fill=col)
        cv.text(112, yy, txt, 12, INK, False, "lm")

    lx = 330
    cv.para(lx, ty,
            "① 单击歌词行\n"
            "· 命中区 222×26du（多行条目按实际占位）\n"
            "· 动作 lyric.seek(index) → positionMs = startMs\n"
            "· 按下底色 accent.soft 100ms → 该行 250ms fade 转 text.primary\n"
            "· 300ms standard 滚到歌词区垂直中心\n"
            "· 音频从该句起点继续；暂停态保持暂停\n"
            "· 不启动自动回归计时（用户主动点击 = 明确意图）\n\n"
            "② 纵向滚动\n"
            "· 纵向位移 ≥ 24du 且角度 ≥ 60°\n"
            "· 跟手平移；首尾阻尼 ×0.3（与切页一致）\n"
            "· 松手惯性滚动 → 进入「手动滚动中」\n"
            "· 滚动中不暂停音频；当前句仍按 50ms 精度更新\n\n"
            "③ 横向滑动\n"
            "· 横向位移 ≥ 24du 且角度 ≤ 30° → 交给导航器切页\n"
            "· 切页期间音频继续、进度条继续推进\n"
            "· 30°–60° 死区：不判定，歌词不动、页面不动\n\n"
            "④ 提示条\n"
            "· 222×24du，浮在渐隐遮罩之上，不占布局高度\n"
            "· 点击立即回归；5 秒无操作自动回归\n"
            "· 命中区 24du 是 touch.min 的唯一例外（lint L11 白名单）",
            12, INK, 600, 1.62)

    # ---- 右上：视图切换 ----
    ty2 = card(cv, 1000, y, 940, 300, "视图切换（S8 §8）")
    e2 = cv.table(1020, ty2, [("用户动作", 1.3), ("系统响应", 1.0), ("反馈链", 3.0)], [
        ["单击 lyric（歌词态）", "切到队列态",
         "按压 100ms → 图标 250ms fade 换色 → 第三段 250ms fade 交叉 → 队列当前条目 300ms 滚到顶部"],
        ["单击 lyric（队列态）", "切回歌词态",
         "按压 100ms → 图标换色 → 第三段 250ms fade 交叉 → 歌词 300ms 回归当前句居中"],
    ], width=900, size=12, row_h=26)
    cv.para(1020, e2 + 12,
            "· 几何零变化：封面 210du、曲目信息 metaH、操作区 196du 全部不动\n"
            "· 音频不受影响（不暂停、不 seek）；进度条拖拽在切换期间可用\n"
            "· 连点保护：250ms 内重复单击合并为一次，避免交叉淡入被打断成闪烁\n"
            "· 加载 / 空 / 错误态下 lyric 置灰不可点\n"
            "· 视图态不跨条记忆：queue.play 后强制回歌词态",
            12, INK, 900, 1.62)

    # ---- 右下：按压反馈 ----
    ty3 = card(cv, 1000, y + 320, 940, 440, "按压反馈（S8 §13）")
    e3 = cv.table(1020, ty3, [("元素", 1.5), ("按下", 2.0), ("抬起", 1.4)], [
        ["播放键 / 上一条 / 下一条", "scale 0.96，100ms linear", "scale 1.0"],
        ["speaker / lyric 按钮", "scale 0.96，100ms linear", "scale 1.0"],
        ["Sheet 按钮 / 空态 / 错误态按钮", "scale 0.96，100ms linear", "scale 1.0"],
        ["进度条拖拽柄", "直径 12 → 16du，100ms linear", "恢复 12du"],
        ["进度条轨道", "无缩放（缩放会改变命中区）", "—"],
        ["歌词行 / 提示条 / 队列条目", "底色 accent.soft，100ms linear", "恢复"],
        ["音量滑块柄", "直径 16 → 20du，100ms linear", "恢复 16du"],
        ["Sheet 拖拽柄", "变宽 36 → 44du，100ms linear", "恢复"],
        ["封面 / 曲目名 / 来源 / 时间行", "无反馈（只读）", "—"],
        ["状态栏 / PageIndicator", "无反馈（不可点）", "—"],
    ], width=900, size=12, row_h=22)
    cv.rrect(1020, e3 + 14, 900, 62, 10, fill="#F7F7F9", outline=LINE, width=1)
    cv.text(1040, e3 + 34, "通用取值", 12, INK, True, "lm")
    cv.text(1040, e3 + 56,
            "曲线 linear（motion.curve.press）· 时长 100ms（motion.duration.press）· 比例 0.96（motion.pressScalePermille）",
            12, SUB, False, "lm")

    # ---- 下：反馈时序 ----
    ty4 = card(cv, 60, y + 780, 1880, 500, "200ms 反馈上限与各动作反馈链（S8 §14）")
    cv.rrect(80, ty4, 880, 130, 10, fill="#F7F7F9", outline=LINE, width=1)
    cv.text(100, ty4 + 24, "200ms 分解", 13, INK, True, "lm")
    for i, (name, dur, inc) in enumerate([("触摸 → 按压反馈启动", "≤ 16ms", False),
                                          ("按压反馈", "100ms", False),
                                          ("抬起 → 状态变化启动", "≤ 16ms", True),
                                          ("状态变化 → 第一帧可见", "≤ 84ms", True)]):
        yy = ty4 + 44 + i * 20
        cv.text(100, yy, name, 12, INK)
        cv.text(460, yy, dur, 12, ACC if inc else SUB, True)
        cv.text(600, yy, "计入 200ms" if inc else "不计入", 11, RED if inc else TER)
    cv.text(100, ty4 + 120, "抬起后合计 ≤ 100ms ≤ 200ms（达标）", 12, GRN, True)

    ny = ty4 + 150
    cv.rrect(80, ny, 880, 130, 10, fill="#FFF8E6", outline="#F0D9A0", width=1)
    cv.text(100, ny + 24, "长按：本页不做长按（S8 §12）", 13, AMB, True, "lm")
    cv.para(100, ny + 42,
            "· 误触风险：进度条命中区 44du 与播放键 64du 相邻，长按 500ms 期间手指微动可能落到相邻控件\n"
            "· 语义冲突：播放控制全部是单击语义，长按没有对应功能\n"
            "· 一致性：工作台的长按只用于「指令 tile → 配置」，是同一目标两种语义；本页没有这种需求\n"
            "· 实现：UiGesture::declare() 的 longPressMs 一律传 0",
            12, INK, 840, 1.6)

    ny2 = ny + 150
    cv.rrect(80, ny2, 880, 130, 10, fill="#EAF3FF", outline="#B8D4F5", width=1)
    cv.text(100, ny2 + 24, "触觉反馈（S8 §13，待上机确认）", 13, ACC, True, "lm")
    cv.para(100, ny2 + 42,
            "· 设备是否带马达上机阶段确认；若有，每次按压给一次 10ms 短震\n"
            "· 未确认前不实现，避免无马达的板子上空转驱动\n"
            "· 震动与按压反馈同帧触发，不计入 200ms 上限的独立预算",
            12, INK, 840, 1.6)

    cv.table(980, ty4, [("动作", 1.4), ("反馈链", 3.4)], [
        ["单击播放键", "按压 100ms → 图标 250ms 交叉淡入 + 键 scale 0.94 脉冲 → 音频状态切换"],
        ["单击上一条（回到开头）", "按压 100ms → 进度条 300ms standard 回退到 0 → 歌词 300ms 回归"],
        ["单击上一条 / 下一条（切条）", "按压 100ms → 封面 / 曲目名 / 来源 / 第三段 250ms fade → 进度条 300ms 回退"],
        ["单击上一条 / 下一条（边界）", "按压 100ms → 侧键 300ms spring 回弹 → info Toast 250ms fade"],
        ["按下进度条", "柄 100ms 放大到 16du + 填充跳位（同帧）"],
        ["松开进度条", "柄 100ms 缩回 12du + seek 提交 + 歌词 300ms standard 回归"],
        ["单击歌词行", "底色 100ms → 250ms fade 转当前句 + 300ms standard 滚到居中"],
        ["纵向滚歌词", "跟手实时 → 松手惯性 → 提示条 250ms fade 出现 → 每秒倒计时"],
        ["单击提示条", "底色 100ms → 300ms standard 回归 + 提示条 250ms fade 消失"],
        ["单击队列条目（后续）", "底色 100ms → 切条 250ms fade → 第三段 250ms fade 回歌词态"],
        ["单击 lyric", "按压 100ms → 图标 250ms fade 换色 + 第三段 250ms fade 交叉"],
        ["单击 speaker", "按压 100ms → Sheet 300ms spring 展开 + 遮罩淡入"],
        ["拖拽音量滑块", "柄 100ms 放大 + 音量跳位（同帧）→ 跟手实时"],
        ["切页 / 切回本页", "跟手实时 → 释放后 300ms standard 完成 / 立即同步无动画"],
    ], width=900, size=12, row_h=24)

    return cv.save(os.path.join(OUT, "s8-02-playing-sheets-v2.png"))


# =====================================================================
# s9-01  lint
# =====================================================================
def s9_01():
    cv = Canvas(2000, 1150)
    y = title_block(cv, 60, 46, "9", "v1 走查与交付", "静态走查：20 条 lint 规则、两条白名单、检查方式")

    ty = card(cv, 60, y, 1880, 930, "lint L01–L20")
    rows = [
        ["L01", "颜色必须取自令牌，禁止字面量", "构建期 grep 6/8 位十六进制", "—"],
        ["L02", "字号必须取自字号轨道，禁止自定义 px", "构建期检查 lv_font_t* 来源", "—"],
        ["L03", "字重只有 400 / 500 / 600，禁止合成加粗", "构建期检查字体文件", "—"],
        ["L04", "会跳动的数字必须 tabular", "人工 review", "—"],
        ["L05", "间距取自令牌（4/8/12/16/24/32/48du），禁止自由数值", "构建期检查 ui::size / ui::gap", "—"],
        ["L06", "圆角取自 radius.card / control / skeleton / pill", "构建期检查", "—"],
        ["L07", "阴影取自 material.shadow.*；深色模式不生效", "人工 review", "—"],
        ["L08", "信息区内容总高与 infoH 之差 ≤ 48du", "走查阶段人工核对（运行时打印）", "S6 §4.5 队列区留白"],
        ["L09", "截断一律省略号，禁止半字裁切", "构建期检查 LV_LABEL_LONG_MODE_*", "—"],
        ["L10", "正文最多 2 行，标签最多 1 行", "人工 review", "—"],
        ["L11", "可点元素命中区 ≥ 44du，相邻可点元素间距 ≥ 8du", "走查阶段人工核对", "S8 §6.4 歌词提示条 24du"],
        ["L12", "动效时长只能取 motion.duration.* 五个值 + 循环 1200/1600ms", "构建期检查 lv_anim_set_duration", "—"],
        ["L13", "任何用户动作的第一帧反馈 ≤ 200ms", "上机实测", "—"],
        ["L14", "页面不得自备字体", "构建期检查 lv_font_create 位置", "—"],
        ["L15", "禁止页面自绘图标，图标只能来自图标库", "构建期检查", "—"],
        ["L16", "页面不得直接操作状态栏 / PageIndicator", "构建期检查符号引用", "—"],
        ["L17", "覆盖层只能通过 UiOverlay 唯一入口调用", "构建期检查", "—"],
        ["L18", "页面不得写死页面顺序 / 页数", "构建期检查", "—"],
        ["L19", "页面契约必须声明 fill.ladder", "构建期检查", "—"],
        ["L20", "页面必须声明 budget.heapBytes / imageMaxPx 且构建期校验", "构建期检查", "—"],
    ]
    e = cv.table(80, ty, [("#", 0.4), ("规则", 3.4), ("检查方式", 2.4), ("白名单", 1.8)], rows,
                 width=1840, size=12, row_h=24)

    ny = e + 40
    cv.rrect(80, ny, 900, 240, 12, fill="#FFF4F4", outline="#F2C2C2", width=1)
    cv.text(100, ny + 26, "两条白名单（全部登记在案）", 14, RED, True, "lm")
    cv.para(100, ny + 46,
            "L08 · 队列区留白（S6 §4.5）\n"
            "队列条目数 Q 小于 Qmax 时，条目高度先在 48–72du 内自适应放大；仍不足则保留底部留白。"
            "理由：条目不足是真实数据状态，把空白塞满会误导用户以为还有内容。\n\n"
            "L11 · 歌词提示条 24du（S8 §6.4）\n"
            "提示条是可选加速入口，5 秒后自动回归已覆盖全部需求；撑到 44du 会吃掉歌词区 1.7 行。",
            12, INK, 860, 1.6)

    cv.rrect(1020, ny, 900, 240, 12, fill="#EAF3FF", outline="#B8D4F5", width=1)
    cv.text(1040, ny + 26, "走查方式：双轨", 14, ACC, True, "lm")
    cv.para(1040, ny + 46,
            "· 构建期脚本：L01 / L02 / L05 / L06 / L12 / L14 / L15 / L16 / L17 / L18 / L19 / L20\n"
            "  → tools/lint_ui.py（待实施）\n\n"
            "· 走查阶段人工核对：L08 / L11（几何类，需运行时打印实际高度）\n\n"
            "· 上机实测：L13（200ms 反馈上限）\n\n"
            "当前状态：L01 / L02 / L05 / L06 / L12 / L15 已在 S1–S5 实现中遵守；"
            "L08 / L11 / L13 待上机；其余需在 S9 阶段补齐自动化脚本。",
            12, INK, 860, 1.6)

    return cv.save(os.path.join(OUT, "s9-01-lint-v2.png"))


# =====================================================================
# s9-02  验收清单 + 预算 + 限制
# =====================================================================
def s9_02():
    cv = Canvas(2000, 1340)
    y = title_block(cv, 60, 46, "9", "v1 走查与交付", "上机验收清单 · 交付物 · 资源预算 · 已知限制与 v1.1 计划 · 文档与代码对应")

    ty = card(cv, 60, y, 940, 740, "上机验收清单（按章节）")
    e = cv.table(80, ty, [("章节", 1.0), ("验收项数", 0.7), ("关键判据", 3.6)], [
        ["S2 框架", "7", "状态栏 40du；指示器 20du 带；切页 24du/92du/600du·s⁻¹；边界阻尼 ×0.3；覆盖层推挤不覆盖"],
        ["S3 布局", "7", "十行几何表逐行核对；进度条槽位不塌陷；额度卡 extra ∈ [0,48]；空白 ≤ 48du"],
        ["S4 状态", "9", "胶囊五态；状态句 20/40du；进度条三态；语音五阶段；四态只替换信息区；额度三档；断网 Banner"],
        ["S5 交互", "8", "按压反馈全表；语音键六条规则；五个 Sheet；待授权切页否决；Toast 四型；长按 500ms"],
        ["S6 布局", "10", "十一行几何表；封面 210×210 x=26；歌词步进 26du；操作区恒定 196du；A 板 infoH 683"],
        ["S7 状态", "12", "播放四态；暂停不叠加图标；缓冲环半径 18；切条动效；视图两态零位移；歌词三档色；自动回归；四态；深色"],
        ["S8 交互", "16", "40 条动作逐条实测；进度条按下即跳位且横向不切页；拖拽中音频不暂停；上一条 >3s；死区；队列三态；200ms"],
    ], width=900, size=12, row_h=26)

    ny = e + 20
    cv.rrect(80, ny, 900, 110, 10, fill="#FFF8E6", outline="#F0D9A0", width=1)
    cv.text(100, ny + 24, "待清理的临时调试代码", 13, AMB, True, "lm")
    cv.para(100, ny + 42,
            "S3 实施时在 page_workbench.cpp::onFrame 加了临时 ESP_LOGI 用于打印几何，"
            "验收通过后必须删除——调试代码留在发布版本里会持续刷串口。",
            12, INK, 860, 1.6)

    ny2 = ny + 130
    cv.rrect(80, ny2, 900, 200, 10, fill="#EAF7EE", outline="#B5DDBF", width=1)
    cv.text(100, ny2 + 24, "验收判据", 13, GRN, True, "lm")
    cv.para(100, ny2 + 42,
            "· 静态走查：20 条 lint 全部通过，或例外项有白名单登记\n"
            "· 上机验收：S1–S8 的验收清单逐条通过，异常项必须有书面说明，不允许「基本通过」\n"
            "· 资源预算：Flash / RAM 在预算内，且记录实测值\n"
            "· 文档一致性：文档与代码逐条对应，无「文档写了但代码没做」\n"
            "· 已知限制：全部登记，并给出 v1.1 计划",
            12, INK, 860, 1.65)

    # 交付物清单
    ty5 = card(cv, 60, y + 760, 940, 382, "交付物清单（S9 §2）")
    cv.table(80, ty5, [("#", 0.35), ("交付物", 2.3), ("归属", 0.7), ("状态判据", 2.2)], [
        ["1", "docs/01–09 九份约束文档", "文档", "全部定稿，交叉引用无失效"],
        ["2", "docs/assets/s1–s9 示意图", "设计", "每份文档的图都能打开，且与正文数值一致"],
        ["3", "docs/design/src/* 示意图源文件", "设计", "可复现（重跑脚本得到相同 PNG）"],
        ["4", "themes/tokens.json", "令牌", "gen_tokens.py --check 通过"],
        ["5", "components/UI/** 框架层", "代码", "单元自检通过；页面侧无写死颜色 / 字号 / 间距"],
        ["6", "PAGE_WORKBENCH/**", "代码", "S3–S5 全部实现"],
        ["7", "PAGE_PLAYING/**", "代码", "S6–S8 全部实现"],
        ["8", "构建产物", "代码", "idf.py build 通过，Flash / RAM 在预算内"],
        ["9", "上机验收记录", "测试", "逐条勾选，异常项有说明"],
    ], width=900, size=12, row_h=30)

    # 资源预算
    rx = 1040
    ry = card(cv, rx, y, 900, 430, "资源预算（S9 §5）")
    e2 = cv.table(rx + 20, ry, [("项", 2.0), ("预算", 1.4), ("实测", 1.4), ("状态", 0.8)], [
        ["S1–S5（框架 + 工作台）", "—", "0x11fca0 · 42% 空闲", "已通过"],
        ["S6–S8 增量 Flash", "≤ 96 KB", "待回填", "待回填"],
        ["封面位图缓冲（RGB565）", "88 KB", "待实测", "待回填"],
        ["队列缩略图缓冲（4×40×40）", "12.8 KB", "待实测", "待回填"],
        ["歌词文本缓冲", "≤ 8 KB", "待实测", "待回填"],
        ["页面堆预算 heapBytes", "160 KB", "待实测", "待回填"],
        ["应用分区剩余", "≥ 15%", "待实测", "待回填"],
    ], width=860, size=12, row_h=24)

    cv.rrect(rx + 20, e2 + 16, 860, 110, 10, fill="#FFF4F4", outline="#F2C2C2", width=1)
    cv.text(rx + 38, e2 + 40, "封面缓冲是本页最大的单项开销，已定为 210×210", 13, RED, True, "lm")
    cv.para(rx + 38, e2 + 58,
            "210du 恰好等于屏宽下的 1:1 显示尺寸：RGB565 占 88 KB，比 420×420 的 353 KB 省 265 KB。"
            "源图必须预缩放到 210×210，禁止设备端缩放。",
            12, INK, 824, 1.6)

    # 已知限制
    ry2 = card(cv, rx, y + 450, 900, 362, "已知限制与 v1.1 计划（S9 §6）")
    cv.table(rx + 20, ry2, [("#", 0.35), ("限制", 2.2), ("影响", 2.0), ("v1.1 计划", 2.2)], [
        ["1", "无横屏 builder", "横屏不显示或显示竖屏布局", "补 landscape builder；封面触及 cover.max 300du"],
        ["2", "只有 2 页", "指示器为点状 20du 带", "补 library / settings；指示器切分段 32du，内容区 −12du"],
        ["3", "无 speakerOff 图标", "静音态靠着色表达", "补图标到图标库并附 24du 网格对齐检查"],
        ["4", "指令配置只做增删", "不能排序、不能改参数模板", "补排序与模板"],
        ["5", "队列不能拖拽排序", "只能按默认顺序播放", "补拖拽排序"],
        ["6", "歌词无大字档", "长句换行后占 2 个 26du 步进", "评估 lyricLarge 字号档（需先加令牌）"],
        ["7", "触觉反馈未确认", "设备是否带马达未知", "上机确认；有马达则每次按压 10ms 短震"],
        ["8", "串口不可用", "S1–S8 上机验收全部挂起", "硬件恢复后统一验收"],
    ], width=860, size=12, row_h=24)

    # 文档与代码对应
    ry3 = card(cv, rx, y + 832, 900, 310, "文档与代码的对应关系（S9 §7）")
    cv.table(rx + 20, ry3, [("文档", 1.4), ("代码位置", 2.4), ("对应判据", 1.6)], [
        ["S1 基础规范", "components/UI/TOKENS · FONT · ICON · THEME · MATERIAL", "gen_tokens.py --check"],
        ["S2 竖屏全局框架", "components/UI/FRAME · PAGING · STATUSBAR · OVERLAY · GESTURE", "框架层单元自检"],
        ["S3 工作台 · 布局", "PAGE_WORKBENCH/workbench_view.cpp", "§4.2 几何表"],
        ["S4 工作台 · 状态", "workbench_ctl.cpp + workbench_view.cpp", "§4.3"],
        ["S5 工作台 · 交互", "page_workbench.cpp + workbench_sheets.cpp + ui_press.cpp", "§4.4"],
        ["S6–S8 正在播放", "main/APP/UI_APP/PAGE_PLAYING/（待实施）", "§4.5–§4.7"],
    ], width=860, size=12, row_h=24)

    return cv.save(os.path.join(OUT, "s9-02-acceptance-v2.png"))


FIGS = {
    "s6-01": s6_01, "s6-02": s6_02,
    "s7-01": s7_01, "s7-02": s7_02,
    "s8-01": s8_01, "s8-02": s8_02,
    "s9-01": s9_01, "s9-02": s9_02,
}

if __name__ == "__main__":
    keys = sys.argv[1:] or list(FIGS)
    for k in keys:
        print("->", FIGS[k]())
