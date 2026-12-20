"""Pictures for the wiki's Pointing Model page, stdlib only.

One picture per corrected error (index offsets, cone, non-perpendicular axes, polar error in altitude and in azimuth)
and one for a base that is not level. Each shows the mechanism and, over a grid of the sky, the shift of a GoTo as
arrows (both pier sides where the term flips), then the corrected state. The arrows come from `delta` below, a Python
twin of firmware/common/oafe_pointing (written in the sec/tan form of its header, not copied from the C++);
tools/tests/test_pointing_diagrams.py checks the twin against vectors printed from the C++ and the committed SVGs
against fresh output.
With --png each SVG is also rendered with a headless Chrome/Edge (BROWSER=<path>, default google-chrome) into a PNG
beside it (the GitHub wiki does not promise to show SVG, so the page shows the PNG and links the SVG).
Usage: python3 tools/pointing_diagrams/diagrams.py [--png]
"""
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "docs" / "wiki" / "images"

# ---- The twin of firmware/common/oafe_pointing (hour angle H and declination d in degrees, terms in arcseconds) ----
IH, ID, CH, NP, MA, ME = range(6)  # the :XPT index order
MAX_SHIFT, POLE_CLAMP = 2.0, 85.0


def delta(t, h, d, side):
    """(dH, dD) in degrees at a raw position: sky = raw + delta."""
    s = -1.0 if side < 0 else 1.0
    dc = max(-POLE_CLAMP, min(POLE_CLAMP, d))
    hr, dr = math.radians(h), math.radians(dc)
    sec, tan = 1 / math.cos(dr), math.tan(dr)
    dh = t[IH] + s * t[CH] * sec + s * t[NP] * tan - t[MA] * math.cos(hr) * tan + t[ME] * math.sin(hr) * tan
    dd = s * t[ID] + t[MA] * math.sin(hr) + t[ME] * math.cos(hr)
    x, y = dh / 3600 * math.cos(dr), dd / 3600  # the shift on the sky, capped as a whole
    m = math.hypot(x, y)
    if not m < 1e30:
        return 0.0, 0.0
    if m > MAX_SHIFT:
        x, y = x * MAX_SHIFT / m, y * MAX_SHIFT / m
    return x / math.cos(dr), y


def wrap360(a):
    r = math.fmod(a, 360.0)
    r = r + 360.0 if r < 0 else r
    return 0.0 if r >= 360.0 else r


def clamp90(d):
    return max(-90.0, min(90.0, d))


def sky_from_raw(t, lst, ra, dec, side):
    dh, dd = delta(t, lst - ra, dec, side)
    return wrap360(ra - dh), clamp90(dec + dd)


def raw_from_sky(t, lst, ra, dec, side):
    """The raw position that points at a sky target: fixed point raw = target - delta(raw), to 1e-5 deg, at most 20."""
    ha = lst - ra
    h, d, dh = ha, dec, 0.0
    for _ in range(20):
        dh, dd = delta(t, h, d, side)
        nh, nd = ha - dh, dec - dd
        done = abs(nh - h) + abs(nd - d) < 1e-5
        h, d = nh, nd
        if done:
            break
    return wrap360(ra + dh), clamp90(d)


# ---- Drawing ----
W, H = 1240, 560
HOME, FLIP, BOTH, OK = "#1f6fd1", "#e8590c", "#6a3d9a", "#2a9d3f"
INK, GREY = "#111", "#666"
TERM = 1800.0  # 30 arcminutes: the top of what real mounts have; the arrows are drawn longer so that they show


def esc(t):
    return str(t).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


class Svg:
    def __init__(self, title, lines):
        self.title, self.lines, self.parts = title, lines, []

    def add(self, s):
        self.parts.append(s)

    def text(self, x, y, t, size=13, fill=INK, anchor="start", weight="normal"):
        self.add(f'<text x="{x:.1f}" y="{y:.1f}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" '
                 f'font-weight="{weight}">{esc(t)}</text>')

    def line(self, x1, y1, x2, y2, color=INK, w=2, dash=""):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" stroke="{color}" '
                 f'stroke-width="{w}" stroke-linecap="round"{d}/>')

    def circle(self, x, y, r, fill="none", stroke=INK, w=2):
        self.add(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{r:.1f}" fill="{fill}" stroke="{stroke}" stroke-width="{w}"/>')

    def arrow(self, x1, y1, x2, y2, color, w=1.6, head=5.0):
        n = math.hypot(x2 - x1, y2 - y1)
        if n < 1.2:
            return
        ux, uy = (x2 - x1) / n, (y2 - y1) / n
        self.line(x1, y1, x2 - ux * head * 0.6, y2 - uy * head * 0.6, color, w)
        px, py = -uy, ux
        self.add(f'<polygon points="{x2:.1f},{y2:.1f} {x2 - ux * head + px * head * 0.5:.1f},'
                 f'{y2 - uy * head + py * head * 0.5:.1f} {x2 - ux * head - px * head * 0.5:.1f},'
                 f'{y2 - uy * head - py * head * 0.5:.1f}" fill="{color}"/>')

    def arc(self, cx, cy, r, a0, a1, color, w=2.5):
        """An arc by angles in degrees, 0 = up, clockwise (the way a compass reads)."""
        x0, y0 = cx + r * math.sin(math.radians(a0)), cy - r * math.cos(math.radians(a0))
        x1, y1 = cx + r * math.sin(math.radians(a1)), cy - r * math.cos(math.radians(a1))
        sweep = 1 if a1 > a0 else 0
        self.add(f'<path d="M{x0:.1f} {y0:.1f} A{r:.1f} {r:.1f} 0 0 {sweep} {x1:.1f} {y1:.1f}" fill="none" '
                 f'stroke="{color}" stroke-width="{w}"/>')

    def render(self):
        w, h = W, H
        head = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}" '
                f'font-family="sans-serif"><title>{esc(self.title)}</title>'
                f'<rect width="{w}" height="{h}" fill="#fff"/>')
        out = [head, f'<text x="20" y="32" font-size="22" font-weight="bold" fill="{INK}">{esc(self.title)}</text>']
        out += self.parts
        for i, ln in enumerate(self.lines):
            out.append(f'<text x="20" y="{488 + i * 24}" font-size="15" fill="{INK}">{esc(ln)}</text>')
        out.append("</svg>\n")
        return "\n".join(out)


GRID_D = (-60, -30, 0, 30, 60)


def panel(s, x, y, w, h, title, terms, mode, scale, hstep):
    """Sky grid in hour angle (x) and declination (y). mode 'before': an arrow from each target to where an
    uncorrected GoTo lands, `scale` times longer than the real shift, one per pier side where the sides differ;
    mode 'after': the GoTo with the model, a dot per target with the leftover measured through the twin."""
    px0, px1, py0, py1 = x + 40, x + w - 10, y + 34, y + h - 34
    X = lambda hh: px0 + (hh + 105) / 210 * (px1 - px0)  # noqa: E731
    Y = lambda dd: py1 - (dd + 75) / 150 * (py1 - py0)  # noqa: E731
    s.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="8" fill="#fafafa" stroke="#ccc"/>')
    s.text(x + w / 2, y + 22, title, 14, anchor="middle", weight="bold")
    s.add(f'<rect x="{px0:.1f}" y="{py0:.1f}" width="{px1 - px0:.1f}" height="{py1 - py0:.1f}" fill="#fff" stroke="#bbb"/>')
    hs = list(range(-90, 91, hstep))
    for hh in hs:
        s.line(X(hh), py0, X(hh), py1, "#e4e4e4", 1)
        if hh % 45 == 0:
            s.text(X(hh), py1 + 16, f"{hh // 15:+d}h" if hh else "0h", 11, GREY, "middle")
    for dd in GRID_D:
        s.line(px0, Y(dd), px1, Y(dd), "#e4e4e4", 1)
        s.text(px0 - 5, Y(dd) + 4, f"{dd}°", 11, GREY, "end")
    s.text((px0 + px1) / 2, py1 + 30, "hour angle (east -, west +)", 11, GREY, "middle")
    pts = [(hh, dd) for hh in hs for dd in GRID_D]
    if mode == "before":
        fields = {}
        for side in (1, -1):
            fields[side] = [delta(terms, hh, dd, side) for hh, dd in pts]
        flips = any(abs(a[0] - b[0]) + abs(a[1] - b[1]) > 1e-9 for a, b in zip(fields[1], fields[-1]))
        for side, color in ((1, HOME if flips else BOTH), (-1, FLIP)):
            if side == -1 and not flips:
                break
            for (hh, dd), (dh, dd2) in zip(pts, fields[side]):
                s.arrow(X(hh), Y(dd), X(hh + dh * scale), Y(dd + dd2 * scale), color)
                s.circle(X(hh), Y(dd), 1.8, color, color, 0.5)
    else:
        worst = 0.0
        for side in (1, -1):
            for hh, dd in pts:
                ra, dec = raw_from_sky(terms, 0.0, -hh, dd, side)  # lst 0: RA = -H
                ra2, dec2 = sky_from_raw(terms, 0.0, ra, dec, side)
                err = math.hypot(((ra2 - (-hh) + 540) % 360 - 180) * math.cos(math.radians(dd)), dec2 - dd) * 3600
                worst = max(worst, err)
        assert worst < 0.05, worst  # the picture says "under 0.1"
        for hh, dd in pts:
            s.circle(X(hh), Y(dd), 3.2, OK, OK, 0.5)
        s.text((px0 + px1) / 2, Y(15) - 2, "every GoTo lands on its target", 12, OK, "middle", "bold")
        s.text((px0 + px1) / 2, Y(15) + 14, "leftover under 0.1″", 12, OK, "middle")


def legend(s, x, y, flips, scale):
    if flips:
        s.arrow(x, y, x + 26, y, HOME)
        s.text(x + 32, y + 4, "home side", 12)
        s.arrow(x + 110, y, x + 136, y, FLIP)
        s.text(x + 142, y + 4, "flipped side", 12)
        x += 250
    else:
        s.arrow(x, y, x + 26, y, BOTH)
        s.text(x + 32, y + 4, "both pier sides alike", 12)
        x += 200
    s.text(x, y + 4, f"Arrows: target to where an uncorrected GoTo lands, drawn {scale} times longer than the shift.", 12, GREY)


# ---- The mechanism sketches (each in a 330 x 190 box at (x, y)) ----
def tube(s, x, y, ang, length, color=INK, w=7):
    """A telescope tube from (x, y) along `ang` degrees clockwise from up."""
    s.line(x, y, x + length * math.sin(math.radians(ang)), y - length * math.cos(math.radians(ang)), color, w)


def sk_index(s, x, y):
    s.text(x + 5, y + 12, "RA scale (looking down the polar axis)", 12, GREY)
    cx, cy = x + 80, y + 95
    s.circle(cx, cy, 50, "#fff", "#555")
    s.line(cx, cy - 50, cx, cy - 62, "#555", 3)
    s.text(cx - 6, cy - 60, "home mark", 11, GREY, "end")
    ang = 24
    s.line(cx, cy, cx + 62 * math.sin(math.radians(ang)), cy - 62 * math.cos(math.radians(ang)), HOME, 3)
    s.text(cx + 78, cy - 52, "RA 0 of the mount", 11, HOME)
    s.arc(cx, cy, 56, 0, ang, FLIP)
    s.text(cx + 10, cy - 66, "IH", 13, FLIP, weight="bold")
    s.circle(cx, cy, 3, INK, INK, 1)


def sk_index_dec(s, x, y):
    cx, cy = x + 80, y + 95
    s.text(x + 5, y + 12, "DEC scale (looking along the DEC axis)", 12, GREY)
    s.circle(cx, cy, 50, "#fff", "#555")
    s.line(cx - 62, cy, cx + 62, cy, "#888", 1.5, "5 4")
    s.text(cx + 66, cy + 18, "DEC 0: 90° to the polar axis", 11, GREY)
    ang = 66  # the tube, drawn from the centre
    s.line(cx, cy, cx + 60 * math.sin(math.radians(ang)), cy - 60 * math.cos(math.radians(ang)), HOME, 3)
    s.text(cx + 66, cy - 30, "DEC 0 of the mount", 11, HOME)
    s.arc(cx, cy, 28, 66, 90, FLIP)
    s.text(cx + 36, cy - 4, "ID", 13, FLIP, weight="bold")
    s.circle(cx, cy, 3, INK, INK, 1)


def sk_cone(s, x, y):
    s.text(x + 5, y + 12, "Top view: the tube on the DEC axis (CH: not square to it)", 12, GREY)
    cx, cy = x + 165, y + 165
    s.line(cx - 130, cy, cx + 130, cy, INK, 6)
    s.text(cx - 130, cy - 10, "DEC axis", 11, GREY)
    tube(s, cx, cy, 0, 130, "#9bb", 7)
    s.text(cx, cy - 134, "square: should be", 11, GREY, "middle")
    tube(s, cx, cy, 14, 130, HOME, 7)
    tube(s, cx, cy, -14, 130, FLIP, 7)
    s.text(cx + 40, cy - 128, "home side", 11, HOME)
    s.text(cx - 40, cy - 128, "flipped side", 11, FLIP, "end")
    s.arc(cx, cy, 90, 0, 14, HOME)
    s.arc(cx, cy, 90, -14, 0, FLIP)
    s.text(cx + 32, cy - 84, "CH", 13, FLIP, weight="bold")
    s.circle(cx, cy, 5, INK, INK, 1)


def sk_nonperp(s, x, y):
    s.text(x + 5, y + 12, "The polar axis and the DEC axis (NP: not square)", 12, GREY)
    cx, cy = x + 165, y + 105
    s.line(cx, y + 24, cx, y + 186, INK, 6)
    s.text(cx + 10, y + 34, "polar (RA) axis", 11, GREY)
    s.line(cx - 130, cy, cx + 130, cy, "#9bb", 3, "6 4")
    s.text(cx - 130, cy - 8, "square: should be", 11, GREY)
    ang = 14
    dx, dy = 130 * math.cos(math.radians(ang)), 130 * math.sin(math.radians(ang))
    s.line(cx - dx, cy + dy, cx + dx, cy - dy, HOME, 6)
    s.text(cx + 135, cy - 36, "DEC axis", 11, HOME, "end")
    s.arc(cx, cy, 70, 90, 90 - ang, FLIP)
    s.text(cx + 76, cy - 10, "NP", 13, FLIP, weight="bold")
    s.circle(cx, cy, 5, INK, INK, 1)


def sk_polar_alt(s, x, y):
    s.text(x + 5, y + 12, "Side view, north on the left", 12, GREY)
    px, py = x + 235, y + 160
    s.line(x + 10, py, x + 322, py, "#888", 2)
    s.text(x + 14, py + 16, "N", 12, GREY)
    s.text(x + 316, py + 16, "S", 12, GREY, "end")
    ln = 150
    a = 41
    s.line(px, py, px - ln * math.cos(math.radians(a)), py - ln * math.sin(math.radians(a)), "#9bb", 3, "6 4")
    s.text(px - ln * math.cos(math.radians(a)) - 4, py - ln * math.sin(math.radians(a)) - 6, "true pole", 11, GREY, "end")
    b = a + 12
    s.line(px, py, px - ln * math.cos(math.radians(b)), py - ln * math.sin(math.radians(b)), HOME, 6)
    s.text(px - ln * math.cos(math.radians(b)) + 6, py - ln * math.sin(math.radians(b)) - 10, "mount's polar axis", 11, HOME)
    s.arc(px, py, 100, -90 + a, -90 + b, FLIP)
    s.text(px - 112, py - 78, "ME", 13, FLIP, "end", "bold")
    s.line(px, py, px, py + 4, INK, 1)
    s.circle(px, py, 5, INK, INK, 1)


def sk_polar_az(s, x, y):
    s.text(x + 5, y + 12, "Seen from above, north up", 12, GREY)
    px, py = x + 165, y + 165
    ln = 120
    s.line(px, py, px, py - ln, "#9bb", 3, "6 4")
    s.text(px - 6, py - ln - 6, "true pole (N)", 11, GREY, "end")
    b = 14
    s.line(px, py, px + ln * math.sin(math.radians(b)), py - ln * math.cos(math.radians(b)), HOME, 6)
    s.text(px + ln * math.sin(math.radians(b)) + 6, py - ln * math.cos(math.radians(b)) - 4, "mount's polar axis", 11, HOME)
    s.arc(px, py, 80, 0, b, FLIP)
    s.text(px + 34, py - 84, "MA", 13, FLIP, weight="bold")
    s.text(px + 150, py + 4, "E", 12, GREY, "end")
    s.text(px - 150, py + 4, "W", 12, GREY)
    s.circle(px, py, 5, INK, INK, 1)


def sk_base(s, x, y, aligned):
    s.text(x + 5, y + 12, "Aligned to the pole again: the base stays tilted" if aligned
           else "Base tilted, the polar axis tilts with it", 12, GREY)
    px, py = x + 175, y + 140
    tilt = 9
    c, sn = math.cos(math.radians(tilt)), math.sin(math.radians(tilt))
    s.line(x + 10, y + 168, x + 322, y + 168, "#888", 1.5, "6 4")
    s.text(x + 322, y + 184, "level", 11, GREY, "end")
    pts = [(-70, 0), (70, 0), (70, 12), (-70, 12)]
    s.add('<polygon points="%s" fill="#8d6e63" stroke="#4e342e"/>' % " ".join(
        f"{px + a * c - b * sn:.1f},{py + a * sn + b * c:.1f}" for a, b in pts))
    ln, a = 120, 41
    s.line(px, py, px - ln * math.cos(math.radians(a)), py - ln * math.sin(math.radians(a)), "#9bb", 3, "6 4")
    s.text(px - ln * math.cos(math.radians(a)) - 4, py - ln * math.sin(math.radians(a)) - 6, "true pole", 11, GREY, "end")
    b = a if aligned else a + tilt
    s.line(px, py, px - ln * math.cos(math.radians(b)), py - ln * math.sin(math.radians(b)), HOME, 6)
    if not aligned:
        s.arc(px, py, 80, -90 + a, -90 + b, FLIP)
        s.text(px - 90, py - 64, "polar error", 12, FLIP, "end", "bold")
    else:
        s.text(x + 322, y + 28, "axis on the pole: no error from the tilt", 12, OK, "end")
    s.circle(px, py, 5, INK, INK, 1)


# ---- The six pictures ----
def t(**kw):
    v = [0.0] * 6
    for k, x in kw.items():
        v[{"IH": IH, "ID": ID, "CH": CH, "NP": NP, "MA": MA, "ME": ME}[k]] = x
    return v


def pic_index():
    s = Svg("Index offsets (IH, ID): the scales do not start at the right place",
            ["What it is: the mount's RA scale (IH) or DEC scale (ID) zero is a little off the real direction, so every position is that much off.",
             "Shift: IH moves every GoTo along hour angle by the same amount, on both pier sides; ID moves it in declination, the opposite way after a flip.",
             "The model finds IH and ID from your solved points and sends the mount to the target minus the shift, so the GoTo lands on it."])
    sk_index(s, 16, 56)
    sk_index_dec(s, 16, 250)
    x, sc = 360, 24
    both = t(IH=TERM, ID=TERM)
    panel(s, x, 50, 280, 380, "RA index (IH): no model", t(IH=TERM), "before", sc, 45)
    panel(s, x + 292, 50, 280, 380, "DEC index (ID): no model", t(ID=TERM), "before", sc, 45)
    panel(s, x + 584, 50, 280, 380, "Both, with the model", both, "after", sc, 45)
    legend(s, x + 6, 454, False, sc)
    return s


def pic_cone():
    s = Svg("Cone (CH): the tube is not square to the DEC axis",
            ["What it is: the optical axis leans off the plane square to the DEC axis, so the tube sweeps a cone instead of a great circle.",
             "Shift: the GoTo misses along hour angle, more toward the poles (it grows as 1/cos of declination), and the opposite way after a flip.",
             "The model fits CH from points on both pier sides (or a wide spread in declination) and moves the GoTo to cancel it."])
    sk_cone(s, 16, 56)
    panel(s, 360, 50, 426, 380, "Cone, 30′: no model", t(CH=TERM), "before", 14, 45)
    panel(s, 798, 50, 426, 380, "With the model", t(CH=TERM), "after", 14, 45)
    legend(s, 366, 454, True, 14)
    return s


def pic_nonperp():
    s = Svg("Non-perpendicularity (NP): the DEC axis is not square to the polar axis",
            ["What it is: the DEC axis meets the polar axis at a little more or less than 90°, so the tube leans out of its plane as the mount turns.",
             "Shift: the GoTo misses along hour angle in proportion to tan of declination, so not at all at the equator, and the opposite way after a flip.",
             "The model fits NP from points at several declinations and moves the GoTo to cancel it, on either pier side."])
    sk_nonperp(s, 16, 56)
    panel(s, 360, 50, 426, 380, "Non-perpendicular, 30′: no model", t(NP=TERM), "before", 14, 45)
    panel(s, 798, 50, 426, 380, "With the model", t(NP=TERM), "after", 14, 45)
    legend(s, 366, 454, True, 14)
    return s


def pic_polar_alt():
    s = Svg("Polar error in altitude (ME): the polar axis is too high or too low",
            ["What it is: the polar axis points a little above or below the celestial pole. Only the polar axis moves (the altitude knobs), nothing else.",
             "Shift: the GoTo misses in declination near the meridian and along hour angle at the sides, in the same direction on both pier sides.",
             "The model fits ME (and MA) from points spread in hour angle and declination, and cancels it for every GoTo, whatever the pier side."])
    sk_polar_alt(s, 16, 56)
    panel(s, 360, 50, 426, 380, "Polar altitude, 30′: no model", t(ME=TERM), "before", 14, 45)
    panel(s, 798, 50, 426, 380, "With the model", t(ME=TERM), "after", 14, 45)
    legend(s, 366, 454, False, 14)
    return s


def pic_polar_az():
    s = Svg("Polar error in azimuth (MA): the polar axis is too far east or west",
            ["What it is: the polar axis points a little east or west of the celestial pole. Only the azimuth knobs move it.",
             "Shift: the GoTo misses in declination at the sides of the sky and along hour angle near the meridian, the same on both pier sides.",
             "The model fits MA (and ME) from points spread in hour angle and declination, and cancels it for every GoTo, whatever the pier side."])
    sk_polar_az(s, 16, 56)
    panel(s, 360, 50, 426, 380, "Polar azimuth, 30′: no model", t(MA=TERM), "before", 14, 45)
    panel(s, 798, 50, 426, 380, "With the model", t(MA=TERM), "after", 14, 45)
    legend(s, 366, 454, False, 14)
    return s


def pic_base():
    tilt, left, sc = t(MA=TERM / 2, ME=TERM / 2), t(MA=TERM / 6, ME=TERM / 6), 30
    s = Svg("A base that is not level has no error of its own",
            ["What it is: a tilted base tilts the polar axis with it. Once you turn the knobs to put the axis back on the pole, the tilt has no effect left.",
             "Shift: whatever the alignment leaves shows as polar error (MA and ME), so the base needs no term of its own and the model has none.",
             "The model fits that leftover like any other polar error, and every GoTo lands on its target again."])
    sk_base(s, 16, 56, False)
    sk_base(s, 16, 250, True)
    x = 360
    panel(s, x, 50, 280, 380, "Tilted base, not aligned", tilt, "before", sc, 45)
    panel(s, x + 292, 50, 280, 380, "Polar aligned, a leftover", left, "before", sc, 45)
    panel(s, x + 584, 50, 280, 380, "Leftover, with the model", left, "after", sc, 45)
    legend(s, x + 6, 454, False, sc)
    return s


PICTURES = {
    "index-offsets": pic_index,
    "cone": pic_cone,
    "non-perpendicular": pic_nonperp,
    "polar-altitude": pic_polar_alt,
    "polar-azimuth": pic_polar_az,
    "base-tilt": pic_base,
}


def generate():
    return {f"pointing-{name}.svg": fn().render() for name, fn in PICTURES.items()}


def to_png(svg_path, png_path):
    browser = os.environ.get("BROWSER", "google-chrome")
    with tempfile.TemporaryDirectory() as prof:
        subprocess.run([browser, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
                        "--user-data-dir=" + prof, "--force-device-scale-factor=2", f"--window-size={W},{H}",
                        "--screenshot=" + str(png_path), svg_path.as_uri()],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for name, svg in generate().items():
        p = OUT / name
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write(svg)
        if "--png" in sys.argv:
            to_png(p, p.with_suffix(".png"))
        print(p.relative_to(ROOT).as_posix())


if __name__ == "__main__":
    main()
