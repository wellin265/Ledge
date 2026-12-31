# -*- coding: utf-8 -*-
"""
S1 §5 图标库的矢量绘制。

全部图标按 24du 网格绘制：四周 2du 安全区，线宽 1.5du，端点 round。
线性为主；填充仅用于「已激活」态；信号与电量为实心（表达量级）。

用法：
    icon_glyph(cv, "wifi", cx, cy, s, "#1D1D1F")
s = 图标边长（逻辑像素），内部按 24du 归一化。
"""
import math


def hexrgb(s):
    s = s.lstrip("#")
    if len(s) == 8:
        a = int(s[6:8], 16) / 255.0
        rgb = tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))
        return rgb, a
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4)), 1.0


def blend(fg, bg, alpha):
    return tuple(int(round(fg[i] * alpha + bg[i] * (1 - alpha))) for i in range(3))


def icon_glyph(cv, name, cx, cy, s, color, w=None, off=None, level=None):
    """画一个图标。off = 未激活部分的颜色（默认同 color）。"""
    u = s / 24.0
    if w is None:
        w = max(1.0, 1.5 * u)
    if off is None:
        off = color

    def ln(x1, y1, x2, y2, c=None, ww=None):
        cv.line(cx + x1 * u, cy + y1 * u, cx + x2 * u, cy + y2 * u, c or color, ww or w)

    def pl(pts, c=None):
        cv.poly([(cx + px * u, cy + py * u) for px, py in pts], fill=c or color)

    def rc(x, y, rw, rh, r, fill=None, outline=None, ww=None):
        cv.rrect(cx + x * u, cy + y * u, rw * u, rh * u, r * u,
                 fill=fill, outline=outline, width=ww or w)

    def ar(x, y, r, a0, a1, c=None, ww=None):
        cv.arc(cx + x * u, cy + y * u, r * u, a0, a1, c or color, ww or w)

    def ci(x, y, r, fill=None, outline=None, ww=None):
        cv.circle(cx + x * u, cy + y * u, r * u, fill=fill, outline=outline, width=ww or w)

    # ---------------- 状态栏 ----------------
    if name.startswith("signal"):
        n = int(name[6:]) if level is None else level
        bw, gap = 3.0, 1.5
        x0 = -(4 * bw + 3 * gap) / 2
        for i in range(4):
            h = 6 + i * 3
            rc(x0 + i * (bw + gap), 9 - h, bw, h, 0.8, fill=color if i < n else off)
        return

    if name.startswith("battery"):
        rc(-10, -6, 20, 12, 3, outline=color)
        rc(10.5, -2, 2, 4, 1, fill=color)
        if name == "batteryCharging":
            pl([(-1, -4), (3, -0.5), (0.5, -0.5), (1.5, 4), (-3, 0.5), (-0.5, 0.5)])
            return
        lv = {"batteryFull": 4, "battery3": 3, "battery2": 2,
              "battery1": 1, "batteryLow": 1}.get(name, 4)
        rc(-8, -4, 16 * lv / 4.0, 8, 1.5, fill=color)
        return

    if name == "wifi":
        for r in (4, 8, 12):
            ar(0, 6, r, 225, 315)
        ci(0, 6, 1.6, fill=color)
        return

    if name == "wifiOff":
        for r in (4, 8, 12):
            ar(0, 6, r, 225, 315)
        ci(0, 6, 1.6, fill=color)
        ln(-8, -8, 8, 8)
        return

    if name in ("bluetooth", "bluetoothOff"):
        pts = [(-5, -5), (4, 5), (0, 9), (0, -9), (4, -5), (-5, 5)]
        for i in range(len(pts) - 1):
            ln(pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1])
        if name == "bluetoothOff":
            ln(-8, -8, 8, 8)
        return

    # ---------------- 语音 ----------------
    if name in ("mic", "micOff"):
        rc(-3, -9, 6, 12, 3, outline=color)
        ar(0, -1, 7, 20, 160)
        ln(0, 6, 0, 9)
        if name == "micOff":
            ln(-8, -8, 8, 8)
        return

    if name == "stop":
        rc(-6, -6, 12, 12, 2.5, fill=color)
        return

    if name == "command":
        rc(-8, -8, 16, 16, 4, outline=color)
        ln(-4, -2, 4, -2)
        ln(-4, 2, 4, 2)
        return

    # ---------------- 播放 ----------------
    if name == "play":
        pl([(-5.5, -7.5), (-5.5, 7.5), (7.5, 0)])
        return

    if name == "pause":
        rc(-6.5, -7.5, 4.5, 15, 1.2, fill=color)
        rc(2, -7.5, 4.5, 15, 1.2, fill=color)
        return

    if name == "prev":
        pl([(2.5, -7.5), (2.5, 7.5), (-7.5, 0)])
        rc(-9.5, -7.5, 2.8, 15, 0.8, fill=color)
        return

    if name == "next":
        pl([(-2.5, -7.5), (-2.5, 7.5), (7.5, 0)])
        rc(6.7, -7.5, 2.8, 15, 0.8, fill=color)
        return

    if name == "speaker":
        pl([(-7.5, -3), (-4, -3), (0.5, -7.5), (0.5, 7.5), (-4, 3), (-7.5, 3)])
        ar(1, 0, 3.5, -45, 45)
        ar(1, 0, 6.5, -45, 45)
        return

    if name == "lyric":
        rc(-7.5, -7.5, 15, 15, 3.5, outline=color)
        for i in range(3):
            ln(-4.5, -3.5 + i * 3.5, 4.5 - i * 2.5, -3.5 + i * 3.5)
        return

    # ---------------- 状态 ----------------
    if name == "check":
        ln(-6, 0.5, -1.5, 5)
        ln(-1.5, 5, 7, -5)
        return

    if name == "warning":
        p = [(0, -9), (9, 7), (-9, 7)]
        for i in range(3):
            a, b = p[i], p[(i + 1) % 3]
            ln(a[0], a[1], b[0], b[1])
        ln(0, -3, 0, 2)
        ci(0, 4.5, 0.9, fill=color)
        return

    if name == "error":
        ci(0, 0, 9, outline=color)
        ln(0, -4.5, 0, 1)
        ci(0, 4, 0.9, fill=color)
        return

    if name == "info":
        ci(0, 0, 9, outline=color)
        ln(0, -1, 0, 4.5)
        ci(0, -4, 0.9, fill=color)
        return

    if name == "quota":
        for i in range(4):
            rc(-9 + i * 4.8, -5, 3.4, 10, 1, fill=color if i < 3 else off)
        return

    if name == "clock":
        ci(0, 0, 9, outline=color)
        ln(0, 0, 0, -5)
        ln(0, 0, 4, 2)
        return

    # ---------------- 天气 ----------------
    def cloud(dx=0, dy=0, sc=1.0, c=None):
        ar(dx - 4 * sc, dy + 1 * sc, 4 * sc, 90, 270, c)
        ar(dx + 1 * sc, dy - 2 * sc, 5.5 * sc, 180, 360, c)
        ar(dx + 5 * sc, dy + 1 * sc, 4 * sc, 270, 90, c)
        ln(dx - 4 * sc, dy + 5 * sc, dx + 5 * sc, dy + 5 * sc, c)

    if name == "sunny":
        ci(0, 0, 4, outline=color)
        for i in range(8):
            a = math.radians(i * 45)
            ln(6.5 * math.cos(a), 6.5 * math.sin(a), 9 * math.cos(a), 9 * math.sin(a))
        return

    if name == "clearNight":
        ar(-1, 0, 8, 50, 310)
        ar(2.5, -1, 6.5, 310, 50)
        return

    if name == "cloudy":
        cloud(0, 0)
        return

    if name == "partlyCloudy":
        ci(-5, -5, 3, outline=color)
        for i in range(6):
            a = math.radians(180 + i * 30)
            ln(-5 + 4.6 * math.cos(a), -5 + 4.6 * math.sin(a),
               -5 + 6.4 * math.cos(a), -5 + 6.4 * math.sin(a))
        cloud(2, 3, 0.85)
        return

    if name == "overcast":
        cloud(-2, -3, 0.9, off)
        cloud(1, 3, 1.0)
        return

    if name == "rain":
        cloud(0, -3, 0.95)
        for dx in (-4, 3):
            ln(dx, 5, dx - 2, 9)
        return

    if name == "heavyRain":
        cloud(0, -3, 0.95)
        for dx in (-6, -1, 4):
            ln(dx, 5, dx - 3, 10)
        return

    if name == "snow":
        cloud(0, -3, 0.95)
        for dx in (-5, 0, 5):
            ci(dx, 7.5, 1.1, fill=color)
        return

    if name == "sleet":
        cloud(0, -3, 0.95)
        ln(-4, 5, -6, 9)
        ci(1, 7.5, 1.1, fill=color)
        ci(6, 7.5, 1.1, fill=color)
        return

    if name == "thunder":
        cloud(0, -3, 0.95)
        pl([(1, 4), (-3, 8), (0, 8), (-2, 12), (4, 6.5), (1, 6.5)])
        return

    if name == "fog":
        for i, ww in enumerate((16, 12, 14)):
            ln(-ww / 2, -4 + i * 4, ww / 2, -4 + i * 4)
        return

    if name == "wind":
        ar(-2, -3, 6, 200, 340)
        ln(-8, -3, -2, -3)
        ar(-1, 2, 5, 180, 350)
        ln(-8, 2, -1, 2)
        ar(0, 7, 4, 180, 350)
        ln(-8, 7, 0, 7)
        return

    if name == "humidity":
        pl([(0, -9), (5.5, 0), (-5.5, 0)])
        ar(0, 1.5, 5.5, 0, 180)
        return

    if name == "temperature":
        rc(-2.5, -9, 5, 13, 2.5, outline=color)
        ci(0, 6, 4.5, outline=color)
        ln(0, -5, 0, 4)
        return

    if name in ("sunrise", "sunset"):
        ar(0, 3, 5, 180, 360)
        ln(-9, 3, 9, 3)
        ln(-5, 6.5, -3, 6.5)
        ln(3, 6.5, 5, 6.5)
        if name == "sunrise":
            ln(0, -3, 0, -9)
            ln(-3, -6, 0, -9)
            ln(3, -6, 0, -9)
        else:
            ln(0, -9, 0, -3)
            ln(-3, -6, 0, -3)
            ln(3, -6, 0, -3)
        return

    # ---------------- 通用与空态 ----------------
    if name == "chevronRight":
        ln(-3, -6, 3, 0)
        ln(3, 0, -3, 6)
        return

    if name == "chevronDown":
        ln(-6, -3, 0, 3)
        ln(0, 3, 6, -3)
        return

    if name == "close":
        ln(-6, -6, 6, 6)
        ln(6, -6, -6, 6)
        return

    if name == "retry":
        ar(0, 0, 7.5, 300, 180)
        pl([(5.5, -8.5), (9.5, -4.5), (4.5, -3.5)])
        return

    if name == "more":
        for dx in (-6, 0, 6):
            ci(dx, 0, 1.6, fill=color)
        return

    if name == "emptyBox":
        rc(-8, -5, 16, 12, 2.5, outline=color)
        ln(-8, -1, 8, -1)
        ln(-3, -5, 3, -5)
        return

    if name == "noLyrics":
        rc(-8, -7, 16, 14, 3, outline=color)
        for i in range(3):
            ln(-4.5, -3 + i * 3, 4.5 - i * 2, -3 + i * 3)
        ln(-8, 8, 8, -8)
        return

    raise KeyError("unknown icon: %s" % name)


# 分组清单（S1 §5.2）
ICON_GROUPS = [
    ("状态栏", ["signal4", "signal3", "signal2", "signal1", "signal0",
                "batteryFull", "battery3", "battery2", "battery1", "batteryLow",
                "batteryCharging", "wifi", "wifiOff", "bluetooth", "bluetoothOff"]),
    ("语音", ["mic", "micOff", "stop", "command"]),
    ("播放", ["prev", "play", "pause", "next", "speaker", "lyric"]),
    ("状态", ["check", "warning", "error", "info", "quota", "clock"]),
    ("天气", ["sunny", "clearNight", "cloudy", "partlyCloudy", "overcast", "rain",
              "heavyRain", "snow", "sleet", "thunder", "fog", "wind", "humidity",
              "temperature", "sunrise", "sunset"]),
    ("通用与空态", ["chevronRight", "chevronDown", "close", "retry", "more",
                    "emptyBox", "noLyrics"]),
]

ALL_ICONS = [n for _, ns in ICON_GROUPS for n in ns]


def dim_color(color, base="#FFFFFF", a=0.28):
    """把 color 按固定透明度压到 base 上，得到「未激活」色。"""
    return blend(hexrgb(color)[0], hexrgb(base)[0], a)
