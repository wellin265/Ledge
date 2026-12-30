# -*- coding: utf-8 -*-
"""
UI 约束文档示意图绘制工具。

用法：见 gen_mockups.py。所有坐标以「逻辑像素」传入，内部 3x 超采样后
用 LANCZOS 缩小，保证圆角、描边、文字边缘平滑。

字体：Microsoft YaHei Regular / Bold（Windows 自带）。示意用，不代表最终
上机字体（S1 §4.5 字体选型在上机阶段确认）。
"""
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

SS = 3  # 超采样倍数

FONT_REG = r"C:\Windows\Fonts\msyh.ttc"
FONT_BOLD = r"C:\Windows\Fonts\msyhbd.ttc"

_font_cache = {}


def font(size, bold=False):
    key = (round(size * SS), bold)
    if key not in _font_cache:
        path = FONT_BOLD if bold else FONT_REG
        _font_cache[key] = ImageFont.truetype(path, max(1, key[0]))
    return _font_cache[key]


def hexrgb(s):
    s = s.lstrip("#")
    if len(s) == 8:
        a = int(s[6:8], 16) / 255.0
        rgb = tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))
        return rgb, a
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4)), 1.0


def blend(fg, bg, alpha):
    return tuple(int(round(fg[i] * alpha + bg[i] * (1 - alpha))) for i in range(3))


class Canvas:
    """逻辑像素坐标系画布。"""

    def __init__(self, w, h, bg="#F5F5F7"):
        self.w, self.h = w, h
        self.img = Image.new("RGB", (w * SS, h * SS), hexrgb(bg)[0])
        self.d = ImageDraw.Draw(self.img)
        self._shadows = []

    # ---------- 基础图元 ----------
    def rect(self, x, y, w, h, fill=None, outline=None, width=1):
        box = [x * SS, y * SS, (x + w) * SS - 1, (y + h) * SS - 1]
        self.d.rectangle(box, fill=fill, outline=outline, width=max(1, int(round(width * SS))))

    def rrect(self, x, y, w, h, r, fill=None, outline=None, width=1):
        r = min(r, w / 2.0, h / 2.0)
        box = [x * SS, y * SS, (x + w) * SS - 1, (y + h) * SS - 1]
        self.d.rounded_rectangle(
            box,
            radius=r * SS,
            fill=fill,
            outline=outline,
            width=max(1, int(round(width * SS))),
        )

    def circle(self, cx, cy, r, fill=None, outline=None, width=1):
        box = [(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS]
        self.d.ellipse(box, fill=fill, outline=outline, width=max(1, int(round(width * SS))))

    def poly(self, pts, fill=None):
        """多边形。pts 用逻辑像素，内部按超采样倍数放大。"""
        self.d.polygon([(x * SS, y * SS) for x, y in pts], fill=fill)

    def line(self, x1, y1, x2, y2, color="#000000", width=1):
        self.d.line([x1 * SS, y1 * SS, x2 * SS, y2 * SS], fill=color, width=max(1, int(round(width * SS))))

    def tint(self, x, y, w, h, color, alpha):
        """把一块区域按 alpha 向 color 混合（用于渐隐遮罩）。"""
        box = (int(x * SS), int(y * SS), int((x + w) * SS), int((y + h) * SS))
        if box[2] <= box[0] or box[3] <= box[1]:
            return
        region = self.img.crop(box)
        solid = Image.new("RGB", region.size, hexrgb(color)[0])
        self.img.paste(Image.blend(region, solid, alpha), box)
        self.d = ImageDraw.Draw(self.img)

    def dashed(self, x1, y1, x2, y2, color="#000000", width=1, dash=6, gap=4):
        import math
        total = math.hypot(x2 - x1, y2 - y1)
        if total <= 0:
            return
        ux, uy = (x2 - x1) / total, (y2 - y1) / total
        t = 0.0
        while t < total:
            e = min(t + dash, total)
            self.line(x1 + ux * t, y1 + uy * t, x1 + ux * e, y1 + uy * e, color, width)
            t += dash + gap

    def arc(self, cx, cy, r, a0, a1, color="#000000", width=2):
        box = [(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS]
        self.d.arc(box, a0, a1, fill=color, width=max(1, int(round(width * SS))))

    # ---------- 阴影 ----------
    def shadow(self, x, y, w, h, r, blur=16, dy=4, opacity=0.08, color="#000000"):
        pad = int(blur * 2.5) + 4
        bw, bh = int(w + 2 * pad), int(h + 2 * pad)
        m = Image.new("L", (bw * SS, bh * SS), 0)
        md = ImageDraw.Draw(m)
        md.rounded_rectangle(
            [pad * SS, pad * SS, (pad + w) * SS - 1, (pad + h) * SS - 1],
            radius=r * SS,
            fill=int(255 * opacity),
        )
        m = m.filter(ImageFilter.GaussianBlur(blur * SS / 2.2))
        layer = Image.new("RGB", m.size, hexrgb(color)[0])
        self.img.paste(layer, (int((x - pad) * SS), int((y - pad + dy) * SS)), m)
        self.d = ImageDraw.Draw(self.img)

    # ---------- 文字 ----------
    def text(self, x, y, s, size=14, color="#1D1D1F", bold=False, anchor="la", opacity=1.0):
        if opacity < 1.0:
            bg = self.img.getpixel((max(0, min(self.img.width - 1, int(x * SS))),
                                    max(0, min(self.img.height - 1, int(y * SS)))))
            color = blend(hexrgb(color)[0], bg, opacity)
        self.d.text((x * SS, y * SS), s, font=font(size, bold), fill=color, anchor=anchor)

    def text_w(self, s, size=14, bold=False):
        return font(size, bold).getlength(s) / SS

    def wrap(self, s, size, max_w, bold=False):
        lines, cur = [], ""
        for ch in s:
            if ch == "\n":
                lines.append(cur)
                cur = ""
                continue
            if self.text_w(cur + ch, size, bold) > max_w and cur:
                lines.append(cur)
                cur = ch
            else:
                cur += ch
        if cur:
            lines.append(cur)
        return lines

    def para(self, x, y, s, size=14, color="#1D1D1F", max_w=400, lh=1.5, bold=False):
        lines = self.wrap(s, size, max_w, bold)
        cy = y
        for ln in lines:
            self.text(x, cy, ln, size, color, bold)
            cy += size * lh
        return cy

    # ---------- 标注 ----------
    def dim_h(self, x1, x2, y, label, color="#D70015", tick=5, size=11, above=True):
        self.line(x1, y, x2, y, color, 1)
        self.line(x1, y - tick, x1, y + tick, color, 1)
        self.line(x2, y - tick, x2, y + tick, color, 1)
        tw = self.text_w(label, size, True)
        cx = (x1 + x2) / 2
        ty = y - size - 4 if above else y + 4
        self.rect(cx - tw / 2 - 3, ty - 1, tw + 6, size + 4, fill="#FFFFFF")
        self.text(cx, ty, label, size, color, True, "ma")

    def dim_v(self, x, y1, y2, label, color="#D70015", tick=5, size=11, left=True):
        self.line(x, y1, x, y2, color, 1)
        self.line(x - tick, y1, x + tick, y1, color, 1)
        self.line(x - tick, y2, x + tick, y2, color, 1)
        tw = self.text_w(label, size, True)
        cy = (y1 + y2) / 2
        tx = x - tw - 6 if left else x + 6
        self.rect(tx - 3, cy - size / 2 - 2, tw + 6, size + 4, fill="#FFFFFF")
        self.text(tx, cy, label, size, color, True, "lm")

    def leader(self, x1, y1, x2, y2, label, color="#0F7B6C", size=11):
        self.line(x1, y1, x2, y2, color, 1)
        self.circle(x1, y1, 2.2, fill=color)
        tw = self.text_w(label, size, True)
        ax = x2 + 5 if x2 >= x1 else x2 - tw - 5
        self.text(ax, y2, label, size, color, True, "lm")

    # ---------- 表格 ----------
    def table(self, x, y, cols, rows, width, header_bg="#1D1D1F", header_fg="#FFFFFF",
              size=12, row_h=26, pad=8, zebra="#FFFFFF", zebra2="#F7F7F9",
              grid="#D9D9DE", head_size=None):
        """cols: [(标题, 相对权重)]；rows: [[单元格文本, ...]]"""
        head_size = head_size or size
        total = sum(c[1] for c in cols)
        widths = [width * c[1] / total for c in cols]
        xs = [x]
        for wdt in widths:
            xs.append(xs[-1] + wdt)

        hh = row_h + 4
        self.rrect(x, y, width, hh, 6, fill=header_bg)
        for i, (title, _) in enumerate(cols):
            self.text(xs[i] + pad, y + hh / 2, title, head_size, header_fg, True, "lm")

        cy = y + hh
        for ri, row in enumerate(rows):
            cells = []
            maxlines = 1
            for i, cell in enumerate(row):
                lines = self.wrap(str(cell), size, widths[i] - pad * 2)
                cells.append(lines)
                maxlines = max(maxlines, len(lines))
            rh = max(row_h, maxlines * size * 1.45 + 10)
            self.rect(x, cy, width, rh, fill=zebra if ri % 2 == 0 else zebra2)
            for i, lines in enumerate(cells):
                ty = cy + (rh - len(lines) * size * 1.45) / 2
                for ln in lines:
                    self.text(xs[i] + pad, ty, ln, size, "#1D1D1F")
                    ty += size * 1.45
            self.line(x, cy + rh, x + width, cy + rh, grid, 1)
            cy += rh
        for i in range(1, len(xs) - 1):
            self.line(xs[i], y, xs[i], cy, grid, 1)
        self.rrect(x, y, width, cy - y, 6, outline=grid, width=1)
        return cy

    # ---------- 输出 ----------
    def save(self, path):
        out = self.img.resize((self.w, self.h), Image.LANCZOS)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        out.save(path, "PNG")
        return path


# =====================================================================
# 设备渲染：把 S6–S8 的 du 几何画成 262 x 928 的页面
# =====================================================================

DU_W, DU_H = 262, 928
STATUSBAR = 40
INDICATOR = 20
CONTENT_TOP = 60
SAFE_BOTTOM = 20
OP_H = 196
SECTION_GAP = 16
INSET = 20
CONTENT_W = 222

COVER_D = 210
COVER_GAP_TOP = 12
META_GAP_TOP = 24
TITLE_LH = 28
SOURCE_GAP = 4
SOURCE_H = 20
SLOT_GAP_TOP = 24

LYRIC_STEP = 26
QUEUE_HEADER = 16
QUEUE_HEADER_GAP = 8
QUEUE_ROW = 48
QUEUE_ROW_GAP = 8

PROG_H = 4
PROG_HANDLE = 12
TIME_GAP = 4
TIME_H = 16
TRANS_GAP = 16
PLAY_D = 64
SIDE_D = 48
TRANS_GAP_KEY = 24
AUX_GAP = 16
AUX_H = 44
AUX_ICON = 24

LIGHT = {
    "bg": "#F5F5F7", "card": "#FFFFFF", "skeleton": "#00000014",
    "hair": "#00000014", "strong": "#00000029",
    "t1": "#1D1D1F", "t2": "#6E6E73", "t3": "#AEAEB2",
    "accent": "#007AFF", "accentSoft": "#007AFF24",
    "ok": "#34C759", "warn": "#FF9F0A", "err": "#FF3B30",
}
DARK = {
    "bg": "#000000", "card": "#FFFFFF14", "skeleton": "#FFFFFF14",
    "hair": "#FFFFFF1F", "strong": "#FFFFFF3D",
    "t1": "#F5F5F7", "t2": "#EBEBF599", "t3": "#EBEBF54D",
    "accent": "#0A84FF", "accentSoft": "#0A84FF33",
    "ok": "#30D158", "warn": "#FF9F0A", "err": "#FF453A",
}


def alpha_on(base, hexc):
    rgb, a = hexrgb(hexc)
    return blend(rgb, hexrgb(base)[0], a)


def soft(base, hexc, a=0.16):
    """把一个不透明色按固定透明度叠到 base 上（用于图标底衬）。"""
    return blend(hexrgb(hexc)[0], hexrgb(base)[0], a)


class Device:
    """在画布上按 du 坐标画一个 262 x 928 的页面。"""

    def __init__(self, cv, ox, oy, k, dark=False, radius=28):
        self.cv = cv
        self.ox, self.oy, self.k = ox, oy, k
        self.c = DARK if dark else LIGHT
        self.dark = dark
        self.radius = radius * k
        self.W, self.H = DU_W * k, DU_H * k

    # du -> 逻辑 px
    def X(self, du):
        return self.ox + du * self.k

    def Y(self, du):
        return self.oy + du * self.k

    def L(self, du):
        return du * self.k

    def f(self, du):
        return max(1.0, du * self.k)

    # ---- 外框 ----
    def frame(self, shadow=True):
        cv = self.cv
        if shadow and not self.dark:
            cv.shadow(self.ox, self.oy, self.W, self.H, self.radius, blur=22 * self.k, dy=8 * self.k, opacity=0.16)
        cv.rrect(self.ox, self.oy, self.W, self.H, self.radius, fill=self.c["bg"],
                 outline="#C7C7CC" if not self.dark else "#3A3A3C", width=1)

    # ---- 状态栏 + 指示器 ----
    def chrome(self, time_text="09:41", page=1):
        cv, c = self.cv, self.c
        cv.text(self.X(20), self.Y(20), time_text, self.f(13), c["t1"], True, "lm")
        # 右侧图标：信号 / wifi / 电量
        x = 242
        for kind in ("batt", "wifi", "sig"):
            if kind == "batt":
                cv.rrect(self.X(x - 22), self.Y(14), self.L(22), self.L(12), self.L(3),
                         outline=c["t1"], width=1)
                cv.rrect(self.X(x - 20), self.Y(16), self.L(14), self.L(8), self.L(1.5), fill=c["t1"])
                cv.rect(self.X(x - 0.5), self.Y(17), self.L(1.5), self.L(6), fill=c["t1"])
            elif kind == "wifi":
                for i, r in enumerate((2, 5, 8)):
                    cv.arc(self.X(x - 34), self.Y(24), self.L(r), 225, 315, c["t1"], max(1, self.L(1.2)))
                cv.circle(self.X(x - 34), self.Y(24), self.L(1.4), fill=c["t1"])
            else:
                for i in range(4):
                    hh = (3 + i * 2.4)
                    cv.rect(self.X(x - 54 + i * 4.6), self.Y(24 - hh), self.L(3), self.L(hh), fill=c["t1"])
            x -= 0
        # PageIndicator 20du 带（v1 = 2 页，点状）
        y = 40
        total = 30
        x0 = (DU_W - total) / 2
        if page == 0:
            cv.circle(self.X(x0 + 3), self.Y(y + 10), self.L(3), fill=c["t1"])
            cv.rrect(self.X(x0 + 6 + 8), self.Y(y + 7), self.L(16), self.L(6), self.L(3), fill=c["t3"])
        else:
            cv.rrect(self.X(x0), self.Y(y + 7), self.L(16), self.L(6), self.L(3), fill=c["t1"])
            cv.circle(self.X(x0 + 16 + 8 + 3), self.Y(y + 10), self.L(3), fill=c["t3"])

    # ---- 封面 ----
    def cover(self, y_du=COVER_GAP_TOP, d_du=COVER_D, label=True, art=True):
        cv, c = self.cv, self.c
        x = (DU_W - d_du) / 2
        px, py, s = self.X(x), self.Y(CONTENT_TOP + y_du), self.L(d_du)
        if art:
            if not self.dark:
                cv.shadow(px, py, s, s, self.L(20), blur=16 * self.k, dy=4 * self.k, opacity=0.08)
            cv.rrect(px, py, s, s, self.L(20), fill="#2B4C7E" if not self.dark else "#1C3A5E")
            # 简易「会议白板」示意纹理
            cv.rrect(px + s * 0.12, py + s * 0.16, s * 0.76, s * 0.42, s * 0.05, fill="#EAF1FF")
            for i in range(4):
                cv.rect(px + s * 0.18, py + s * (0.24 + i * 0.08), s * (0.62 - i * 0.09), self.L(3), fill="#9DB7E8")
            cv.rrect(px + s * 0.12, py + s * 0.66, s * 0.34, s * 0.2, s * 0.04, fill="#FFC857")
            cv.rrect(px + s * 0.52, py + s * 0.66, s * 0.36, s * 0.2, s * 0.04, fill="#F28F3B")
        else:
            cv.rrect(px, py, s, s, self.L(20), fill=alpha_on(c["bg"], c["skeleton"]))
            if self.dark:
                cv.rrect(px, py, s, s, self.L(20), outline=c["hair"], width=1)
        if label:
            cv.text(px + s / 2, py + s / 2, "封面 210×210", self.f(11), "#FFFFFF" if art else c["t3"], True, "mm")

    # ---- 曲目信息 ----
    def meta(self, title_lines=2, title="Q4 产品评审会", source="AI 摘要 · 12 分钟"):
        cv, c = self.cv, self.c
        y = CONTENT_TOP + COVER_GAP_TOP + COVER_D + META_GAP_TOP
        for i in range(title_lines):
            cv.text(self.X(131), self.Y(y + i * TITLE_LH + TITLE_LH / 2),
                    title if i == 0 else "· 第二行 ·", self.f(22), c["t1"], True, "mm")
        ys = y + title_lines * TITLE_LH + SOURCE_GAP
        cv.text(self.X(131), self.Y(ys + SOURCE_H / 2), source, self.f(14), c["t2"], False, "mm")

    def meta_bottom(self, title_lines=2):
        return (CONTENT_TOP + COVER_GAP_TOP + COVER_D + META_GAP_TOP
                + title_lines * TITLE_LH + SOURCE_GAP + SOURCE_H)

    def slot_top(self, title_lines=2):
        return self.meta_bottom(title_lines) + SLOT_GAP_TOP

    def slot_h(self, title_lines=2, info_h=636):
        return info_h - COVER_GAP_TOP - COVER_D - self.meta_h(title_lines) - SLOT_GAP_TOP

    @staticmethod
    def meta_h(title_lines=2):
        return META_GAP_TOP + title_lines * TITLE_LH + SOURCE_GAP + SOURCE_H

    # ---- 歌词区 ----
    def lyrics(self, title_lines=2, info_h=636, cur=3, manual=False, hint="5 秒后回到当前句"):
        cv, c = self.cv, self.c
        top = self.slot_top(title_lines)
        h = self.slot_h(title_lines, info_h)
        lines = ["今天我们过一遍 Q4 的三个目标",
                 "第一个是把手持口播器的续航拉长",
                 "第二个是把转写准确率做到 95% 以上",
                 "第三个是完成固件的双分区 OTA",
                 "先说续航这一块",
                 "现在的瓶颈在 AMOLED 的静态功耗",
                 "我们打算把息屏时间压到 8 秒",
                 "然后把背光曲线再调一档",
                 "接着是转写准确率",
                 "离线模型要换一版",
                 "最后是 OTA 的双分区",
                 "这一条已经跑通了"]
        n = int((h + 6) // LYRIC_STEP)
        start = max(0, min(cur - n // 2, max(0, len(lines) - n)))
        for i in range(n):
            idx = start + i
            if idx >= len(lines):
                break
            cy = top + i * LYRIC_STEP + LYRIC_STEP / 2
            if idx < cur:
                col = c["t3"]
            elif idx == cur:
                col = c["t1"]
            else:
                col = c["t2"]
            cv.text(self.X(131), self.Y(cy), lines[idx], self.f(14), col, idx == cur, "mm")
        # 上下渐隐遮罩：各 24du，从 bg.base 不透明渐变到透明
        for i in range(12):
            a = 1.0 - i / 12.0
            cv.tint(self.X(20), self.Y(top + i * 2), self.L(CONTENT_W), self.L(2), c["bg"], a * 0.92)
            cv.tint(self.X(20), self.Y(top + h - 24 + i * 2), self.L(CONTENT_W), self.L(2),
                    c["bg"], (i / 12.0) * 0.92)
        if manual:
            cv.rrect(self.X(20), self.Y(top), self.L(CONTENT_W), self.L(24), self.L(6),
                     fill=alpha_on(c["bg"], c["card"]))
            # 回归箭头：先画，避免字体缺字
            ax, ay = self.X(30), self.Y(top + 12)
            r = self.L(5)
            cv.arc(ax, ay, r, 200, 500, c["accent"], max(1, self.L(1.5)))
            cv.poly([(ax + r * 0.55, ay - r * 1.25), (ax + r * 1.45, ay - r * 0.75),
                          (ax + r * 0.45, ay - r * 0.35)], fill=c["accent"])
            cv.text(self.X(42), self.Y(top + 12), hint, self.f(12), c["t2"], False, "lm")

    def no_lyrics(self, title_lines=2, info_h=636, sub="该条录音没有生成转写"):
        cv, c = self.cv, self.c
        top = self.slot_top(title_lines)
        h = self.slot_h(title_lines, info_h)
        cy = top + h / 2
        cv.rrect(self.X(131 - 16), self.Y(cy - 34), self.L(32), self.L(32), self.L(8),
                 outline=c["t3"], width=1)
        cv.text(self.X(131), self.Y(cy - 18), "无歌词", self.f(11), c["t3"], False, "mm")
        cv.text(self.X(131), self.Y(cy + 8), "暂无转写文本", self.f(14), c["t2"], False, "mm")
        cv.text(self.X(131), self.Y(cy + 28), sub, self.f(12), c["t3"], False, "mm")

    # ---- 队列区 ----
    def queue(self, title_lines=2, info_h=636, rows=4, cur=0, unavailable=None):
        cv, c = self.cv, self.c
        top = self.slot_top(title_lines)
        h = self.slot_h(title_lines, info_h)
        cv.text(self.X(20), self.Y(top + 8), "接下来播放", self.f(12), c["t2"], True, "lm")
        cv.text(self.X(242), self.Y(top + 8), "共 6 条", self.f(12), c["t3"], False, "rm")
        y = top + QUEUE_HEADER + QUEUE_HEADER_GAP
        items = [("Q4 产品评审会", "AI 摘要 · 今天", "12:04"),
                 ("周三晨会", "会议录音 · 昨天", "08:31"),
                 ("客户访谈纪要", "AI 摘要 · 12-06", "24:15"),
                 ("技术方案评审", "会议录音 · 12-05", "41:02"),
                 ("月度复盘", "AI 摘要 · 12-01", "18:47"),
                 ("需求对齐会", "会议录音 · 11-28", "33:20")]
        for i in range(rows):
            if i >= len(items):
                break
            t, s, d = items[i]
            ry = y + i * (QUEUE_ROW + QUEUE_ROW_GAP)
            is_cur = (i == cur)
            if is_cur:
                cv.rrect(self.X(20), self.Y(ry), self.L(CONTENT_W), self.L(QUEUE_ROW), self.L(10),
                         fill=alpha_on(c["bg"], c["accentSoft"]))
                cv.rrect(self.X(20), self.Y(ry + 12), self.L(3), self.L(24), self.L(1.5), fill=c["accent"])
            unav = unavailable is not None and i in unavailable
            tcol = c["t3"] if unav else c["t1"]
            scol = c["t3"] if unav else c["t2"]
            cv.rrect(self.X(32), self.Y(ry + 4), self.L(40), self.L(40), self.L(8),
                     fill=alpha_on(c["bg"], c["skeleton"]))
            cv.text(self.X(84), self.Y(ry + 16), t, self.f(14), tcol, True, "lm")
            cv.text(self.X(84), self.Y(ry + 34), s, self.f(12), scol, False, "lm")
            cv.text(self.X(234), self.Y(ry + 24), "云端" if unav else d, self.f(12), c["t3"], False, "rm")

    # ---- 操作区 ----
    def op_top(self):
        return DU_H - SAFE_BOTTOM - OP_H

    def progress(self, p=0.42, buffered=0.68, handle=PROG_HANDLE, ring=False, empty=False):
        cv, c = self.cv, self.c
        y = self.op_top() + 24
        cv.rrect(self.X(20), self.Y(y + 4), self.L(CONTENT_W), self.L(PROG_H), self.L(2),
                 fill=alpha_on(c["bg"], c["skeleton"]))
        if not empty:
            cv.rrect(self.X(20), self.Y(y + 4), self.L(CONTENT_W * buffered), self.L(PROG_H), self.L(2),
                     fill=alpha_on(c["bg"], c["strong"]))
            cv.rrect(self.X(20), self.Y(y + 4), self.L(max(PROG_H, CONTENT_W * p)), self.L(PROG_H), self.L(2),
                     fill=c["accent"])
        hx = 20 + CONTENT_W * (0 if empty else p)
        cv.circle(self.X(hx), self.Y(y + 6), self.L(handle / 2), fill=hexrgb(c["card"])[0],
                  outline=alpha_on(c["bg"], c["hair"]), width=1)
        if ring:
            cv.arc(self.X(hx), self.Y(y + 6), self.L(9), 0, 270, c["accent"], max(1, self.L(1.5)))

    def time_row(self, cur="05:02", total="12:04", dim=False):
        cv, c = self.cv, self.c
        y = self.op_top() + 24 + 12 + TIME_GAP
        col = c["t3"] if dim else c["t2"]
        cv.text(self.X(20), self.Y(y + 8), cur, self.f(12), col, False, "lm")
        cv.text(self.X(242), self.Y(y + 8), total, self.f(12), col, False, "rm")

    def transport(self, icon="pause", enabled=True, pulse=False, ring=False):
        cv, c = self.cv, self.c
        y = self.op_top() + 24 + 12 + TIME_GAP + TIME_H + TRANS_GAP
        total = SIDE_D * 2 + PLAY_D + TRANS_GAP_KEY * 2
        x0 = 20 + (CONTENT_W - total) / 2
        op = 1.0 if enabled else 0.4
        # 侧键
        for i, name in enumerate(("prev", "next")):
            cx = x0 + SIDE_D / 2 + i * (SIDE_D + TRANS_GAP_KEY + PLAY_D)
            self._icon(name, cx, y + 32, 24, c["t1"], op)
        # 播放键
        cx = x0 + SIDE_D + TRANS_GAP_KEY + PLAY_D / 2
        r = PLAY_D / 2 * (0.94 if pulse else 1.0)
        cv.circle(self.X(cx), self.Y(y + 32), self.L(r), fill=blend(hexrgb(c["accent"])[0],
                                                                   hexrgb(c["bg"])[0], op))
        if ring:
            # 缓冲中：半径 18du 的不确定环取代图标
            cv.arc(self.X(cx), self.Y(y + 32), self.L(18), 20, 290, "#FFFFFF",
                   max(1, self.L(3)))
        else:
            self._icon(icon, cx, y + 32, 28, "#FFFFFF", op)

    def aux(self, lyric_active=True, muted=False, enabled=True):
        cv, c = self.cv, self.c
        y = self.op_top() + 24 + 12 + TIME_GAP + TIME_H + TRANS_GAP + PLAY_D + AUX_GAP
        op = 1.0 if enabled else 0.4
        self._icon("speaker", 42, y + 22, AUX_ICON, c["t3"] if muted else c["t2"], op)
        self._icon("lyric", 220, y + 22, AUX_ICON, c["accent"] if lyric_active else c["t2"], op,
                   filled=lyric_active)

    def _icon(self, name, cx_du, cy_du, size_du, color, op=1.0, filled=False):
        cv = self.cv
        cx, cy, s = self.X(cx_du), self.Y(cy_du), self.L(size_du)
        w = max(1.0, self.L(1.6))
        if name == "play":
            cv.poly([(cx - s * 0.22, cy - s * 0.30), (cx - s * 0.22, cy + s * 0.30),
                          (cx + s * 0.30, cy)], fill=color)
        elif name == "pause":
            cv.rrect(cx - s * 0.26, cy - s * 0.30, s * 0.18, s * 0.60, s * 0.05, fill=color)
            cv.rrect(cx + s * 0.08, cy - s * 0.30, s * 0.18, s * 0.60, s * 0.05, fill=color)
        elif name == "prev":
            cv.poly([(cx + s * 0.10, cy - s * 0.30), (cx + s * 0.10, cy + s * 0.30),
                          (cx - s * 0.30, cy)], fill=color)
            cv.rrect(cx - s * 0.38, cy - s * 0.30, s * 0.11, s * 0.60, s * 0.03, fill=color)
        elif name == "next":
            cv.poly([(cx - s * 0.10, cy - s * 0.30), (cx - s * 0.10, cy + s * 0.30),
                          (cx + s * 0.30, cy)], fill=color)
            cv.rrect(cx + s * 0.27, cy - s * 0.30, s * 0.11, s * 0.60, s * 0.03, fill=color)
        elif name == "speaker":
            cv.poly([(cx - s * 0.30, cy - s * 0.12), (cx - s * 0.16, cy - s * 0.12),
                          (cx + s * 0.02, cy - s * 0.30), (cx + s * 0.02, cy + s * 0.30),
                          (cx - s * 0.16, cy + s * 0.12), (cx - s * 0.30, cy + s * 0.12)], fill=color)
            for r in (0.14, 0.26):
                cv.arc(cx + s * 0.04, cy, s * r, -45, 45, color, w)
        elif name == "lyric":
            if filled:
                cv.rrect(cx - s * 0.30, cy - s * 0.30, s * 0.60, s * 0.60, s * 0.14, fill=color)
                cv.text(cx, cy, "词", self.f(13), "#FFFFFF", True, "mm")
            else:
                cv.rrect(cx - s * 0.30, cy - s * 0.30, s * 0.60, s * 0.60, s * 0.14, outline=color, width=w)
                for i in range(3):
                    cv.rect(cx - s * 0.18, cy - s * 0.14 + i * s * 0.14, s * (0.36 - i * 0.10),
                            max(1, self.L(2)), fill=color)

    # ---- 整页 ----
    def page(self, view="lyrics", player="playing", lyric="synced", page_state="normal",
             title_lines=2, info_h=636, progress=0.42, cur=3, muted=False, rows=4,
             unavailable=None, pulse=False, time_text="09:41"):
        self.frame()
        self.chrome(time_text)
        if page_state == "loading":
            self._skeleton(title_lines, info_h)
        elif page_state == "empty":
            self._empty(info_h)
        elif page_state == "error":
            self._error(info_h)
        else:
            self.cover(label=False)
            self.meta(title_lines)
            if view == "lyrics":
                if lyric == "none":
                    self.no_lyrics(title_lines, info_h)
                else:
                    self.lyrics(title_lines, info_h, cur=cur, manual=(lyric == "manual"))
            else:
                self.queue(title_lines, info_h, rows=rows, cur=0, unavailable=unavailable)
        icon = {"playing": "pause", "paused": "play", "buffering": "pause", "ended": "play"}[player]
        en = page_state == "normal"
        self.progress(p=progress, buffered=min(0.95, progress + 0.26), empty=not en)
        self.time_row("--:--" if not en else ("%02d:%02d" % (int(progress * 12), int(progress * 724) % 60)),
                      "--:--" if not en else "12:04", dim=not en)
        self.transport(icon=icon, enabled=en, pulse=pulse, ring=(player == "buffering"))
        self.aux(lyric_active=(view == "lyrics"), muted=muted, enabled=en)

    # ---- 四态 ----
    def _skeleton(self, title_lines=2, info_h=636):
        cv, c = self.cv, self.c
        sk = alpha_on(c["bg"], c["skeleton"])
        cv.rrect(self.X(26), self.Y(CONTENT_TOP + 12), self.L(210), self.L(210), self.L(20), fill=sk)
        y = CONTENT_TOP + 12 + 210 + 24
        cv.rrect(self.X(47), self.Y(y), self.L(168), self.L(22), self.L(6), fill=sk)
        cv.rrect(self.X(71), self.Y(y + 28), self.L(120), self.L(22), self.L(6), fill=sk)
        cv.rrect(self.X(83), self.Y(y + 56 + 4), self.L(96), self.L(16), self.L(6), fill=sk)
        top = self.slot_top(title_lines)
        for i, w in enumerate((222, 168, 198)):
            cv.rrect(self.X(20), self.Y(top + i * 26 + 5), self.L(w), self.L(16), self.L(6), fill=sk)

    def _empty(self, info_h=636):
        cv, c = self.cv, self.c
        cy = CONTENT_TOP + 12 + 105
        cv.rrect(self.X(26), self.Y(CONTENT_TOP + 12), self.L(210), self.L(210), self.L(20),
                 fill=alpha_on(c["bg"], c["skeleton"]))
        cv.rrect(self.X(131 - 24), self.Y(cy - 24), self.L(48), self.L(48), self.L(10),
                 outline=c["t3"], width=1)
        cv.text(self.X(131), self.Y(cy), "空", self.f(13), c["t3"], True, "mm")
        cv.text(self.X(131), self.Y(cy + 44), "还没有可播放的内容", self.f(14), c["t2"], False, "mm")
        cv.text(self.X(131), self.Y(cy + 66), "去工作台创建一条录音", self.f(12), c["t3"], False, "mm")
        cv.rrect(self.X(131 - 66), self.Y(cy + 88), self.L(132), self.L(44), self.L(12), fill=c["accent"])
        cv.text(self.X(131), self.Y(cy + 110), "去工作台", self.f(14), "#FFFFFF", True, "mm")

    def _error(self, info_h=636):
        cv, c = self.cv, self.c
        cy = CONTENT_TOP + 12 + 105
        cv.rrect(self.X(26), self.Y(CONTENT_TOP + 12), self.L(210), self.L(210), self.L(20),
                 fill=alpha_on(c["bg"], c["skeleton"]))
        cv.circle(self.X(131), self.Y(cy), self.L(24), fill=soft(c["bg"], c["err"]))
        cv.text(self.X(131), self.Y(cy), "!", self.f(20), c["err"], True, "mm")
        cv.text(self.X(131), self.Y(cy + 44), "音频加载失败", self.f(14), c["t1"], False, "mm")
        cv.text(self.X(131), self.Y(cy + 66), "解码器初始化超时（err 0x1F）", self.f(12), c["t3"], False, "mm")
        cv.rrect(self.X(131 - 48), self.Y(cy + 88), self.L(96), self.L(44), self.L(12), fill=c["accent"])
        cv.text(self.X(131), self.Y(cy + 110), "重试", self.f(14), "#FFFFFF", True, "mm")


# =====================================================================
# 工作台页面（S3–S5）：262 x 928，opH = 24 + tilesH + 24 + voiceD
# =====================================================================

WB_TILE_W = 105
WB_TILE_GAP = 12
WB_OP_PAD = 24
WB_HINT_H = 24
WB_VOICE_D = 120


class Workbench(Device):
    """工作台页面。几何全部按 S3 的十行元素表推导。"""

    def __init__(self, cv, ox, oy, k, dark=False, radius=28, cmds=4, tile_h=72,
                 voice_d=WB_VOICE_D):
        Device.__init__(self, cv, ox, oy, k, dark=dark, radius=radius)
        self.cmds = cmds
        self.tile_h = tile_h
        self.voice_d = voice_d
        self.rows = -(-cmds // 2) if cmds else 0
        self.tiles_h = self.rows * tile_h + (self.rows - 1) * WB_TILE_GAP if self.rows else 0
        self.op_h = WB_OP_PAD + self.tiles_h + WB_HINT_H + voice_d
        self.op_top_du = DU_H - SAFE_BOTTOM - self.op_h
        self.info_h = self.op_top_du - SECTION_GAP - CONTENT_TOP

    # ---- 信息区 ----
    def title_row(self, pill="online", pill_text="在线", seconds=None):
        cv, c = self.cv, self.c
        y = CONTENT_TOP
        cv.text(self.X(20), self.Y(y + 16), "工作台", self.f(22), c["t1"], True, "lm")
        self.pill(242, y + 16, pill, pill_text, seconds, align="right")

    def pill(self, x_du, cy_du, state="online", text="在线", seconds=None, align="left"):
        cv, c = self.cv, self.c
        col = {"online": c["ok"], "thinking": c["accent"], "executing": c["accent"],
               "pending": c["warn"], "error": c["err"]}[state]
        label = text + (" %ds" % seconds if seconds is not None else "")
        tw = cv.text_w(label, self.f(12), True) / self.k
        w = 10 + 6 + 8 + tw + 10
        x = x_du - w if align == "right" else x_du
        cv.rrect(self.X(x), self.Y(cy_du - 12), self.L(w), self.L(24), self.L(12),
                 fill=soft(c["bg"], col, 0.16))
        cv.circle(self.X(x + 10 + 3), self.Y(cy_du), self.L(3), fill=col)
        cv.text(self.X(x + 10 + 6 + 8), self.Y(cy_du), label, self.f(12), col, True, "lm")

    def status_line(self, word="就绪", desc="上次：Q4 产品评审会摘要", lines=2):
        cv, c = self.cv, self.c
        y = CONTENT_TOP + 32 + 12
        cv.text(self.X(20), self.Y(y + 10), word, self.f(14), c["t2"], False, "lm")
        if lines == 2:
            cv.text(self.X(20), self.Y(y + 30), desc, self.f(14), c["t1"], False, "lm")
        return 20 if lines == 1 else 40

    def progress_bar(self, mode="empty", p=0.42):
        cv, c = self.cv, self.c
        y = CONTENT_TOP + 32 + 12 + 20 + 16
        if mode == "empty":
            y = CONTENT_TOP + 32 + 12 + 40 + 16
        cv.rrect(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(4), self.L(2),
                 fill=alpha_on(c["bg"], c["skeleton"]))
        if mode == "determinate":
            cv.rrect(self.X(20), self.Y(y), self.L(CONTENT_W * p), self.L(4), self.L(2),
                     fill=c["accent"])
        elif mode == "indeterminate":
            cv.rrect(self.X(20 + 96), self.Y(y), self.L(24), self.L(4), self.L(2),
                     fill=c["accent"])

    def quota_card(self, used=0.68, level="normal", extra=0, y_du=None):
        cv, c = self.cv, self.c
        y = CONTENT_TOP + 32 + 12 + 40 + 16 + 4 + 16 if y_du is None else y_du
        h = 144 + extra
        if not self.dark:
            cv.shadow(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(h), self.L(20),
                      blur=16 * self.k, dy=4 * self.k, opacity=0.08)
        cv.rrect(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(h), self.L(20),
                 fill=alpha_on(c["bg"], c["card"]) if self.dark else c["card"])
        if self.dark:
            cv.rrect(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(h), self.L(20),
                     outline=alpha_on(c["bg"], c["hair"]), width=1)
        col = {"normal": c["accent"], "warn": c["warn"], "empty": c["err"]}[level]
        tcol = {"normal": c["t1"], "warn": c["t2"], "empty": c["t2"]}[level]
        e = extra / 3.0
        cv.text(self.X(36), self.Y(y + 16 + 8), "本月额度", self.f(12), c["t2"], True, "lm")
        cv.text(self.X(226), self.Y(y + 16 + 8), "剩余 4,280", self.f(12),
                c["t2"] if level != "normal" else c["t3"], False, "rm")
        cv.text(self.X(36), self.Y(y + 16 + 8 + 8 + 20), "%d%%" % round(used * 100),
                self.f(34), tcol, True, "lm")
        by = y + 16 + 8 + 40 + 12 + e
        seg = round(used * 12)
        for i in range(12):
            cv.rrect(self.X(36 + i * 16), self.Y(by), self.L(12), self.L(8), self.L(2),
                     fill=col if i < seg else alpha_on(c["bg"], c["skeleton"]))
        cv.text(self.X(36), self.Y(by + 8 + 12 + 8), "已用 5,720 / 总额 10,000",
                self.f(12), c["t3"], False, "lm")
        return y + h

    def log_card(self, n=5, y_du=None, empty=False):
        cv, c = self.cv, self.c
        if n == 0:
            return y_du
        y = y_du + 16
        h = 52 + 32 * n
        if not self.dark:
            cv.shadow(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(h), self.L(20),
                      blur=16 * self.k, dy=4 * self.k, opacity=0.08)
        cv.rrect(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(h), self.L(20),
                 fill=alpha_on(c["bg"], c["card"]) if self.dark else c["card"])
        if self.dark:
            cv.rrect(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(h), self.L(20),
                     outline=alpha_on(c["bg"], c["hair"]), width=1)
        cv.text(self.X(36), self.Y(y + 16 + 8), "最近活动", self.f(12), c["t2"], True, "lm")
        cv.text(self.X(226), self.Y(y + 16 + 8), "查看全部", self.f(12), c["accent"], False, "rm")
        if empty:
            cy = y + h / 2 + 8
            cv.rrect(self.X(131 - 24), self.Y(cy - 30), self.L(48), self.L(48), self.L(10),
                     outline=c["t3"], width=1)
            cv.text(self.X(131), self.Y(cy - 6), "还没有活动", self.f(14), c["t2"], False, "mm")
            return y + h
        rows = [("check", "已生成 Q4 评审摘要", "09:32"),
                ("mic", "录制 12 分钟会议", "09:20"),
                ("quota", "额度用量刷新", "08:55"),
                ("check", "已发送 3 条语音", "08:41"),
                ("clock", "定时任务触发", "08:00"),
                ("mic", "录制 4 分钟备忘", "昨天"),
                ("check", "已生成周报摘要", "昨天"),
                ("quota", "额度用量刷新", "昨天"),
                ("mic", "录制 18 分钟访谈", "12-06"),
                ("check", "已生成访谈纪要", "12-06")]
        for i in range(n):
            ry = y + 16 + 16 + 12 + i * 32
            icon, txt, ts = rows[i % len(rows)]
            cv.rrect(self.X(36), self.Y(ry + 4), self.L(16), self.L(16), self.L(4),
                     fill=alpha_on(c["bg"], c["skeleton"]))
            cv.text(self.X(60), self.Y(ry + 12), txt, self.f(14), c["t1"], False, "lm")
            cv.text(self.X(226), self.Y(ry + 12), ts, self.f(12), c["t3"], False, "rm")
        return y + h

    # ---- 操作区 ----
    def tiles(self):
        cv, c = self.cv, self.c
        if not self.rows:
            return
        y = self.op_top_du + WB_OP_PAD
        names = ["会议摘要", "待办提取", "周报生成", "日程提醒"]
        for i in range(self.rows * 2):
            r, col = divmod(i, 2)
            x = 20 + col * (WB_TILE_W + WB_TILE_GAP)
            ty = y + r * (self.tile_h + WB_TILE_GAP)
            if i < self.cmds:
                if not self.dark:
                    cv.shadow(self.X(x), self.Y(ty), self.L(WB_TILE_W), self.L(self.tile_h),
                              self.L(12), blur=10 * self.k, dy=2 * self.k, opacity=0.06)
                cv.rrect(self.X(x), self.Y(ty), self.L(WB_TILE_W), self.L(self.tile_h),
                         self.L(12), fill=alpha_on(c["bg"], c["card"]))
                cv.rrect(self.X(x), self.Y(ty), self.L(WB_TILE_W), self.L(self.tile_h),
                         self.L(12), outline=alpha_on(c["bg"], c["hair"]), width=1)
                cv.text(self.X(x + WB_TILE_W / 2), self.Y(ty + self.tile_h / 2),
                        names[i % 4], self.f(14), c["t1"], True, "mm")
            else:
                cv.dashed(self.X(x + 1), self.Y(ty + 1), self.X(x + WB_TILE_W - 1),
                          self.Y(ty + 1), c["strong"], 1, dash=4, gap=3)
                cv.dashed(self.X(x + 1), self.Y(ty + self.tile_h - 1),
                          self.X(x + WB_TILE_W - 1), self.Y(ty + self.tile_h - 1),
                          c["strong"], 1, dash=4, gap=3)
                cv.dashed(self.X(x + 1), self.Y(ty + 1), self.X(x + 1),
                          self.Y(ty + self.tile_h - 1), c["strong"], 1, dash=4, gap=3)
                cv.dashed(self.X(x + WB_TILE_W - 1), self.Y(ty + 1),
                          self.X(x + WB_TILE_W - 1), self.Y(ty + self.tile_h - 1),
                          c["strong"], 1, dash=4, gap=3)
                cv.text(self.X(x + WB_TILE_W / 2), self.Y(ty + self.tile_h / 2),
                        "＋", self.f(20), c["t3"], False, "mm")

    def voice_hint(self, text="点击说话", primary=False):
        cv, c = self.cv, self.c
        y = self.op_top_du + WB_OP_PAD + self.tiles_h
        cv.text(self.X(131), self.Y(y + 12), text, self.f(12),
                c["t1"] if primary else c["t2"], False, "mm")

    def voice_button(self, phase="idle"):
        cv, c = self.cv, self.c
        cy = self.op_top_du + WB_OP_PAD + self.tiles_h + WB_HINT_H + self.voice_d / 2
        r = self.voice_d / 2
        if phase == "listening":
            cv.circle(self.X(131), self.Y(cy), self.L(68), outline=c["accent"], width=max(1, self.L(3)))
        cv.circle(self.X(131), self.Y(cy), self.L(r), fill=c["accent"])
        if phase in ("understanding", "executing"):
            cv.circle(self.X(131), self.Y(cy), self.L(46),
                      outline=blend((255, 255, 255), hexrgb(c["accent"])[0], 0.28),
                      width=max(1, self.L(4)))
            if phase == "understanding":
                cv.arc(self.X(131), self.Y(cy), self.L(46), 270, 340, "#FFFFFF",
                       max(1, self.L(4)))
            else:
                cv.arc(self.X(131), self.Y(cy), self.L(46), 270, 270 + 190, "#FFFFFF",
                       max(1, self.L(4)))
        self._wicon("stop" if phase == "listening" else "mic",
                    131, cy, 40 if phase in ("idle", "listening", "done") else 28, "#FFFFFF")

    def _wicon(self, name, cx, cy, size, color):
        from icon_kit import icon_glyph
        icon_glyph(self.cv, name, self.X(cx), self.Y(cy), self.L(size), color,
                   w=max(1.0, self.L(2.2)))

    # ---- 整页 ----
    def page(self, agent="online", pill_text="在线", seconds=None, word="就绪",
             desc="上次：Q4 评审会摘要", lines=2, prog="empty", prog_p=0.42,
             quota=0.68, quota_level="normal", n=5, extra=0, voice="idle",
             hint="点击说话", hint_primary=False, empty_log=False, skeleton=False,
             error=False, time_text="09:41", page=0, cmds=None):
        if cmds is not None:
            self.cmds = cmds
            self.rows = -(-cmds // 2) if cmds else 0
            self.tiles_h = (self.rows * self.tile_h + (self.rows - 1) * WB_TILE_GAP
                            if self.rows else 0)
            self.op_h = WB_OP_PAD + self.tiles_h + WB_HINT_H + self.voice_d
            self.op_top_du = DU_H - SAFE_BOTTOM - self.op_h
            self.info_h = self.op_top_du - SECTION_GAP - CONTENT_TOP
        self.frame()
        self.chrome(time_text, page=page)
        if skeleton:
            self._wb_skeleton(n)
        elif error:
            self._wb_error()
        else:
            self.title_row(agent, pill_text, seconds)
            self.status_line(word, desc, lines)
            self.progress_bar(prog, prog_p)
            bottom = self.quota_card(quota, quota_level, extra)
            self.log_card(n, bottom, empty=empty_log)
        self.tiles()
        self.voice_hint(hint, hint_primary)
        self.voice_button(voice)

    def _wb_skeleton(self, n=5):
        cv, c = self.cv, self.c
        sk = alpha_on(c["bg"], c["skeleton"])
        cv.rrect(self.X(20), self.Y(CONTENT_TOP + 5), self.L(96), self.L(22), self.L(6), fill=sk)
        cv.rrect(self.X(178), self.Y(CONTENT_TOP + 4), self.L(64), self.L(24), self.L(12), fill=sk)
        cv.rrect(self.X(20), self.Y(CONTENT_TOP + 44 + 2), self.L(222), self.L(16), self.L(6), fill=sk)
        cv.rrect(self.X(20), self.Y(CONTENT_TOP + 44 + 24), self.L(150), self.L(16), self.L(6), fill=sk)
        cv.rrect(self.X(20), self.Y(CONTENT_TOP + 100), self.L(222), self.L(4), self.L(2), fill=sk)
        y = CONTENT_TOP + 120
        cv.rrect(self.X(20), self.Y(y), self.L(CONTENT_W), self.L(144), self.L(20),
                 fill=alpha_on(c["bg"], c["card"]))
        for i, w in enumerate((96, 72, 188, 140)):
            cv.rrect(self.X(36), self.Y(y + 16 + i * 30), self.L(w), self.L(16), self.L(6), fill=sk)
        y2 = y + 144 + 16
        h = 52 + 32 * n
        cv.rrect(self.X(20), self.Y(y2), self.L(CONTENT_W), self.L(h), self.L(20),
                 fill=alpha_on(c["bg"], c["card"]))
        cv.rrect(self.X(36), self.Y(y2 + 16), self.L(96), self.L(16), self.L(6), fill=sk)
        for i in range(n):
            ry = y2 + 44 + i * 32
            cv.rrect(self.X(36), self.Y(ry + 4), self.L(16), self.L(16), self.L(4), fill=sk)
            cv.rrect(self.X(60), self.Y(ry + 6), self.L(120), self.L(12), self.L(6), fill=sk)
            cv.rrect(self.X(186), self.Y(ry + 6), self.L(40), self.L(12), self.L(6), fill=sk)

    def _wb_error(self):
        cv, c = self.cv, self.c
        self.title_row("error", "异常")
        cy = CONTENT_TOP + 32 + (self.info_h - 32) / 2
        cv.circle(self.X(131), self.Y(cy - 30), self.L(24), fill=soft(c["bg"], c["err"]))
        cv.text(self.X(131), self.Y(cy - 30), "!", self.f(20), c["err"], True, "mm")
        cv.text(self.X(131), self.Y(cy + 14), "Agent 服务不可用", self.f(14), c["t1"], True, "mm")
        cv.text(self.X(131), self.Y(cy + 34), "连接超时（err 0x1F）", self.f(12), c["t2"], False, "mm")
        cv.rrect(self.X(131 - 48), self.Y(cy + 56), self.L(96), self.L(44), self.L(12), fill=c["accent"])
        cv.text(self.X(131), self.Y(cy + 78), "重试", self.f(14), "#FFFFFF", True, "mm")


# =====================================================================
# 覆盖层面板件（S2 §7 / S5 §5–§8）
# =====================================================================

def statusbar_strip(cv, x, y, k, time_text="09:41", icons=("signal4", "wifi", "bluetooth", "batteryFull"),
                    time_color="#1D1D1F", icon_colors=None, bg="#F5F5F7", radius=0,
                    outline="#D9D9DE"):
    """画一条 262 x 40du 的状态栏。返回 (x, y, w, h)。"""
    w, h = 262 * k, 40 * k
    if radius:
        cv.rrect(x, y, w, h, radius, fill=bg, outline=outline, width=1)
    else:
        cv.rect(x, y, w, h, fill=bg)
        cv.rect(x, y, w, h, outline=outline, width=1)
    cv.text(x + 20 * k, y + 20 * k, time_text, max(1.0, 12 * k), time_color, True, "lm")
    from icon_kit import icon_glyph
    xx = x + 242 * k
    for i, name in enumerate(reversed(icons)):
        col = (icon_colors or {}).get(name, "#1D1D1F")
        icon_glyph(cv, name, xx - 8 * k, y + 20 * k, 16 * k, col, w=max(1.0, 1.5 * k))
        xx -= (16 + 6) * k
    return x, y, w, h


def toast_panel(cv, x, y, w, kind="success", text="已授权", sub=None, action=None):
    """Toast：单行 40du / 双行 56du，圆角 12du。"""
    h = 56 if sub else 40
    col = {"success": "#34C759", "info": "#007AFF", "warn": "#FF9F0A", "error": "#FF3B30"}[kind]
    cv.shadow(x, y, w, h, 12, blur=14, dy=4, opacity=0.10)
    cv.rrect(x, y, w, h, 12, fill="#FFFFFF", outline="#E5E5EA", width=1)
    from icon_kit import icon_glyph
    icon_glyph(cv, {"success": "check", "info": "info", "warn": "warning", "error": "error"}[kind],
               x + 16 + 8, y + (20 if not sub else 22), 16, col, w=1.5)
    cv.text(x + 16 + 16 + 8, y + (20 if not sub else 20), text, 14, "#1D1D1F", False, "lm")
    if sub:
        cv.text(x + 16 + 16 + 8, y + 38, sub, 12, "#6E6E73", False, "lm")
    if action:
        cv.text(x + w - 16, y + 20, action, 13, "#007AFF", True, "rm")
    return h


def banner_panel(cv, x, y, w, kind="error", text="Agent 连接异常", action="重试"):
    """StatusBanner：44du 固定高，圆角 12du。"""
    col = {"error": "#FF3B30", "pending": "#FF9F0A"}[kind]
    cv.rrect(x, y, w, 44, 12, fill=soft("#F5F5F7", col, 0.14), outline=soft("#F5F5F7", col, 0.30), width=1)
    from icon_kit import icon_glyph
    icon_glyph(cv, "error" if kind == "error" else "warning", x + 16 + 10, y + 22, 20, col, w=1.8)
    cv.text(x + 16 + 20 + 8, y + 22, text, 14, "#1D1D1F", False, "lm")
    if action:
        cv.text(x + w - 16, y + 22, action, 13, "#007AFF", True, "rm")
    return 44


def sheet_panel(cv, x, y, w, h, title="Agent 状态", right=None, rows=(), buttons=None,
                drag=36, dark=False):
    """Sheet 面板：顶部圆角 20du，底部贴边无圆角。"""
    bg = "#1C1C1E" if dark else "#FFFFFF"
    fg = "#F5F5F7" if dark else "#1D1D1F"
    sub = "#EBEBF599" if dark else "#6E6E73"
    line = "#FFFFFF1F" if dark else "#D9D9DE"
    cv.shadow(x, y, w, h, 20, blur=22, dy=-4, opacity=0.12)
    cv.rrect(x, y, w, h, 20, fill=bg)
    cv.rect(x, y + h - 20, w, 20, fill=bg)
    cv.rrect(x + (w - drag) / 2, y + 8, drag, 4, 2, fill=line)
    cv.text(x + 20, y + 32, title, 17, fg, True, "lm")
    if right:
        cv.text(x + w - 20, y + 32, right, 12, sub, False, "rm")
    cv.line(x + 20, y + 48, x + w - 20, y + 48, line, 1)
    cy = y + 60
    for kind, a, b in rows:
        if kind == "head":
            cv.text(x + 20, cy + 8, a, 12, sub, True, "lm")
            cy += 20
        elif kind == "row":
            cv.text(x + 20, cy + 12, a, 14, fg, False, "lm")
            cv.text(x + w - 20, cy + 12, b, 12, sub, False, "rm")
            cy += 32
        elif kind == "text":
            cv.text(x + 20, cy + 10, a, 14, fg, False, "lm")
            if b:
                cv.text(x + 20, cy + 28, b, 12, sub, False, "lm")
            cy += 44
        elif kind == "gap":
            cy += a
    if buttons:
        bw = (w - 40 - 12) / 2
        for i, (label, primary) in enumerate(buttons):
            bx = x + 20 + i * (bw + 12)
            by = y + h - 16 - 48
            cv.rrect(bx, by, bw, 48, 12,
                     fill="#007AFF" if primary else soft("#F5F5F7", "#000000", 0.06))
            cv.text(bx + bw / 2, by + 24, label, 14,
                    "#FFFFFF" if primary else fg, True, "mm")
    return h


# =====================================================================
# 通用版式件
# =====================================================================

def title_block(cv, x, y, no, name, sub):
    cv.text(x, y, "S%s · %s" % (no, name), 30, "#1D1D1F", True)
    cv.text(x, y + 42, sub, 15, "#6E6E73")
    cv.rect(x, y + 70, 64, 4, fill="#007AFF")
    return y + 92


def caption(cv, x, y, s, w=240, color="#1D1D1F", size=13, bold=True):
    lines = cv.wrap(s, size, w, bold)
    cy = y
    for ln in lines:
        cv.text(x, cy, ln, size, color, bold)
        cy += size * 1.5
    return cy


def note(cv, x, y, s, w=380, color="#6E6E73", size=12):
    return cv.para(x, y, s, size, color, w, 1.55)


def chip(cv, x, y, s, fg="#FFFFFF", bg="#007AFF", size=11):
    tw = cv.text_w(s, size, True)
    cv.rrect(x, y, tw + 16, size + 10, (size + 10) / 2, fill=bg)
    cv.text(x + 8, y + (size + 10) / 2, s, size, fg, True, "lm")
    return x + tw + 16
