"""Breadboard-style wiring pictures for the wiki's Hardware page, stdlib only.

Draws boards as coloured PCBs with labelled pins and wires as coloured curves into docs/wiki/images/wiring-*.svg, and
with --png renders each one with a headless Chrome/Edge (BROWSER=<path>, default google-chrome) into a PNG beside it
(the GitHub wiki does not promise to show SVG, so the pages show the PNG and link the SVG).
Every pin below comes from docs/wiring.md; tools/tests/test_wiring_diagrams.py checks these tables against it and the
committed SVGs against fresh output, so a pin change in wiring.md must be made here too and the pictures regenerated.
Pins are drawn by name, not in the physical order on the board (wiring.md gives the order for EXP1 and J8 only).
Usage: python3 tools/wiring_diagrams/diagrams.py [--png]
"""
import math
import re
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "docs" / "wiki" / "images"

# ---- Pin tables (docs/wiring.md) ----
STEPPERS = {  # socket: (axis, STEP, DIR, EN, UART)   "Steppers"
    "X": ("RA", "PC0", "PB2", "PC13", "PC7"),
    "Y": ("DEC", "PC2", "PB9", "PB12", "PD2"),
    "Z": ("AZ", "PC14", "PC15", "PB8", "PC12"),
    "E": ("ALT", "PB4", "PB3", "PB5", "PC11"),
}
LINK_CABLE = {  # USB-C line: (contacts, Robin E3 end, ESP32-S3 CAM end)   "OAFE Link" table
    "VBUS": ("A4, A9, B4, B9", "15 V", "Mini-360 IN+"),
    "GND": ("A1, A12, B1, B12", "GND", "Mini-360 IN-"),
    "D+": ("A6, B6", "PA2", "GPIO41"),
    "D-": ("A7, B7", "PA3", "GPIO42"),
}
CABLE_GND_PIN = "Power in −"  # Drive end of the cable's GND (EXP1 pin 9 works too; pin 10 beside it is 5 V)
SERIES_R = "220 Ω"  # on each data line, at the controller end
FOCUS = ("GPIO1", "GPIO14", "GPIO21", "GPIO47")  # ULN2003 IN1..IN4 in the camera module
MINI360_CAPS = ("100 uF", "10 uF")
J8_SENSE_PIN = "PA1"  # MCU pin on J8 pin 1   "Supply sense (J8, bed thermistor, PA1)"
SUPPLY_SENSE = [("R_top 100 kΩ 1 %", "supply +", "J8 pin 1"), ("R_bot 10 kΩ 1 %", "J8 pin 1", "J8 pin 2")]
TEMP_SENSOR = [("10 kΩ 1 %", "3V3", "GPIO2"), ("NTC 10 kΩ B3950", "GPIO2", "GND"), ("100 nF", "GPIO2", "GND")]
# temperature, NTC resistance, node voltage, error of a 5 % / 1 % divider resistor (beta model, B 3950); the last row is
# the ADC's cut-off (core/CamTemp: a node at 3.05 V or above is no reading)
TEMP_READINGS = [("+40 °C", "5.3 kΩ", "1.14 V", "±1.2 °C", "±0.25 °C"), ("+25 °C", "10.0 kΩ", "1.65 V", "±1.1 °C", "±0.23 °C"),
                 ("+10 °C", "20.2 kΩ", "2.21 V", "±1.0 °C", "±0.20 °C"), ("0 °C", "33.6 kΩ", "2.54 V", "±0.9 °C", "±0.19 °C"),
                 ("−10 °C", "58.2 kΩ", "2.82 V", "±0.9 °C", "±0.18 °C"), ("−20 °C", "105 kΩ", "3.01 V", "±0.8 °C", "±0.16 °C"),
                 ("−23 °C", "127 kΩ", "3.06 V", "no reading", "")]

# ---- Colours: the same signal has the same colour in every picture ----
WIRE = {
    "supply": ("#d62828", "12-24 V supply / 15 V"),
    "v5": ("#f77f00", "5 V / 5.1 V"),
    "v33": ("#e056a0", "3.3 V"),
    "gnd": ("#1b1b1b", "GND"),
    "tx": ("#e9c400", "Drive TX → Link RX (D+)"),
    "rx": ("#2a9d3f", "Link TX → Drive RX (D-)"),
    "analog": ("#00a3a3", "analog sense"),
    "in1": ("#1f6fd1", "ULN IN1"),
    "in2": ("#8e44ad", "ULN IN2"),
    "in3": ("#f5f5f5", "ULN IN3"),
    "in4": ("#8b5a2b", "ULN IN4"),
    "coilA": ("#1d3557", "motor coil A"),
    "coilB": ("#b5179e", "motor coil B"),
    "ribbon": ("#a8a8a8", "ribbon / plug cable"),
    "cable": ("#4a4a4a", "USB-C cable (15 V + serial, not USB)"),
}
PCB = {"robin": "#1d3f73", "esp": "#262626", "mini": "#1f56b0", "uln": "#1e7a3a", "usbc": "#5b2a86",
       "lcd": "#2f6f5e", "stub": "#eceff1", "supply": "#333333", "plug": "#5d4037"}
FONT = "sans-serif"


BAND = ["#111", "#8b4513", "#d00", "#ff8c00", "#f2d500", "#1e9e3a", "#1f6fd1", "#8e44ad", "#888", "#fff"]
GOLD, BROWN = "#c9a227", "#8b4513"


def bands(value):
    """4-band resistor colours for a value like '220 Ω' or 'R_top 100 kΩ 1 %': two digits, multiplier, tolerance
    (brown for 1 %, else gold for 5 %)."""
    m = re.search(r"(\d+(?:\.\d+)?) ?([kM]?)Ω", value)
    ohms = round(float(m.group(1)) * {"": 1, "k": 1e3, "M": 1e6}[m.group(2)])
    digits = str(ohms)
    exp = len(digits) - 2
    assert exp >= 0 and digits[2:].strip("0") == "", value  # two significant digits only
    return [BAND[int(digits[0])], BAND[int(digits[1])], BAND[exp], BROWN if "1 %" in value else GOLD]


def esc(t):
    return str(t).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def tw(t, size):
    return len(str(t)) * size * 0.56  # rough text width for layout


DIRS = {"l": (-1, 0), "r": (1, 0), "t": (0, -1), "b": (0, 1)}


class Head:
    def __init__(self, text, sub=""):
        self.text, self.sub = text, sub


class Svg:
    def __init__(self, w, h, title, note=""):
        self.w, self.h, self.title, self.note = w, h, title, note
        self.under, self.body, self.over, self.used = [], [], [], []

    def add(self, s, layer="body"):
        getattr(self, layer).append(s)

    def text(self, x, y, t, size=13, fill="#111", anchor="start", weight="normal", layer="over"):
        self.add(f'<text x="{x:.1f}" y="{y:.1f}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" '
                 f'font-weight="{weight}">{esc(t)}</text>', layer)

    def label(self, x, y, t, size=12, anchor="middle"):
        """Text on a white tag, over the wires."""
        w = tw(t, size) + 8
        x0 = x - w / 2 if anchor == "middle" else (x - 4 if anchor == "start" else x - w + 4)
        self.add(f'<rect x="{x0:.1f}" y="{y - size:.1f}" width="{w:.1f}" height="{size + 6}" rx="3" fill="#fff" '
                 f'fill-opacity="0.92" stroke="#bbb" stroke-width="0.8"/>', "over")
        self.text(x, y, t, size, anchor=anchor)

    def board(self, x, y, w, name, left=(), right=(), fill=PCB["robin"], sub="", row=22, top=46, h=None, ink="#fff"):
        rows = max(len(left), len(right), 1)
        h = h or top + rows * row + 12
        dark = "#000" if fill != PCB["stub"] else "#90a4ae"
        self.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="9" fill="{fill}" stroke="{dark}" '
                 f'stroke-opacity="0.5" stroke-width="2"/>', "under")
        if fill != PCB["stub"]:
            for hx, hy in ((x + 9, y + 9), (x + w - 9, y + 9), (x + 9, y + h - 9), (x + w - 9, y + h - 9)):
                self.add(f'<circle cx="{hx}" cy="{hy}" r="4" fill="#d9d9d9" stroke="#888"/>', "under")
        self.text(x + w / 2, y + 22, name, 15, ink, "middle", "bold")
        if sub:
            self.text(x + w / 2, y + 38, sub, 11, ink, "middle")
        pins = {}
        for side, items in (("l", left), ("r", right)):
            for i, it in enumerate(items):
                cy = y + top + i * row + row / 2
                if it is None:
                    continue
                if isinstance(it, Head):
                    tx = x + 22 if side == "l" else x + w - 22
                    anc = "start" if side == "l" else "end"
                    self.text(tx, cy + 4, it.text + ("  " + it.sub if it.sub else ""), 11,
                              "#ffd166" if ink == "#fff" else "#555", anc, "bold")
                    continue
                key, lab = it if isinstance(it, tuple) else (it, it)
                ex = x if side == "l" else x + w
                sx = ex if side == "l" else ex - 14
                self.add(f'<rect x="{sx}" y="{cy - row / 2:.1f}" width="14" height="{row}" fill="#111"/>', "under")
                self.add(f'<rect x="{sx + 3}" y="{cy - 4:.1f}" width="8" height="8" fill="#d4a62a" '
                         f'stroke="#7a5c00" stroke-width="0.8"/>', "under")
                tx = x + 20 if side == "l" else x + w - 20
                self.text(tx, cy + 4, lab, 12, ink, "start" if side == "l" else "end")
                pins[key] = (ex, cy, side)
        return pins

    def stub(self, x, y, w, name, left=(), right=(), sub="", row=22, top=None):
        top = top or (46 if sub else 32)
        return self.board(x, y, w, name, left, right, PCB["stub"], sub, row, top, ink="#263238")

    def wire(self, a, b, kind, label="", t=0.5, k=None):
        col = WIRE[kind][0]
        if kind not in self.used:
            self.used.append(kind)
        (x1, y1, s1), (x2, y2, s2) = a, b
        d = math.hypot(x2 - x1, y2 - y1)
        k = k if k is not None else max(24, min(110, d * 0.4))
        c1 = (x1 + DIRS[s1][0] * k, y1 + DIRS[s1][1] * k)
        c2 = (x2 + DIRS[s2][0] * k, y2 + DIRS[s2][1] * k)
        p = f"M{x1:.1f},{y1:.1f} C{c1[0]:.1f},{c1[1]:.1f} {c2[0]:.1f},{c2[1]:.1f} {x2:.1f},{y2:.1f}"
        wd = 9 if kind == "cable" else (6 if kind == "ribbon" else 3.6)
        self.add(f'<path d="{p}" fill="none" stroke="#000" stroke-opacity="0.35" stroke-width="{wd + 2}" '
                 f'stroke-linecap="round"/>')
        self.add(f'<path d="{p}" fill="none" stroke="{col}" stroke-width="{wd}" stroke-linecap="round"/>')
        if label:
            u = 1 - t
            mx = u ** 3 * x1 + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0] + t ** 3 * x2
            my = u ** 3 * y1 + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1] + t ** 3 * y2
            self.label(mx, my + 4, label, 11)

    def part(self, cx, cy, kind, value, vertical=False, lab_side=None):
        """Two-lead part; returns its (end1, end2) pins (left/right, or top/bottom when vertical)."""
        L = 30
        g = []
        if kind == "res":
            g.append('<rect x="-17" y="-6.5" width="34" height="13" rx="6" fill="#e8d3a6" stroke="#8a6d3b"/>')
            for i, c in enumerate(bands(value)):
                g.append(f'<rect x="{-11 + i * 6 + (3 if i == 3 else 0)}" y="-6.5" width="3" height="13" fill="{c}"/>')
        elif kind == "cap":
            g.append('<rect x="-9" y="-9" width="18" height="18" rx="8" fill="#e0a800" stroke="#8a6d00"/>')
        elif kind == "ecap":
            g.append('<rect x="-16" y="-11" width="32" height="22" rx="4" fill="#1e3a8a" stroke="#0b1d4f"/>'
                     '<rect x="7" y="-11" width="9" height="22" rx="2" fill="#9db4e8"/>')
        elif kind == "ntc":
            g.append('<ellipse cx="0" cy="0" rx="9" ry="7" fill="#2b2b2b" stroke="#000"/>')
        elif kind in ("diode", "tvs"):  # triangle points at the bar (cathode); a tvs has end1 the cathode (vertical: top)
            flip = ' transform="scale(-1,1)"' if kind == "tvs" else ""
            g.append(f'<g{flip}><polygon points="-9,-10 -9,10 7,0" fill="#2b2b2b" stroke="#000"/>'
                     f'<rect x="7" y="-10" width="4" height="20" fill="#cfd8dc" stroke="#607d8b"/></g>')
        elif kind == "fuse":
            g.append('<rect x="-18" y="-7" width="36" height="14" rx="3" fill="#cfd8dc" stroke="#607d8b"/>'
                     '<line x1="-14" y1="0" x2="14" y2="0" stroke="#607d8b" stroke-width="1.5"/>')
        rot = ' rotate(90)' if vertical else ''
        self.add(f'<g transform="translate({cx},{cy}){rot}"><line x1="-{L}" y1="0" x2="{L}" y2="0" stroke="#999" '
                 f'stroke-width="2"/>{"".join(g)}</g>', "over")
        if kind == "ecap":  # end1 is +, end2 (the stripe) is -
            for sign, (dx, dy) in (("+", (-L + 8, -10)), ("−", (L - 8, -10))):
                x, y = (cx - dy, cy + dx) if vertical else (cx + dx, cy + dy)
                self.text(x + (6 if vertical else 0), y + 5, sign, 15, "#b00020", "middle", "bold")
        if vertical and lab_side == "b":
            self.text(cx, cy + L + 18, value, 12, anchor="middle", weight="bold")
            return (cx, cy - L, "t"), (cx, cy + L, "b")
        if vertical:
            side = lab_side or "r"
            self.text(cx + (20 if side == "r" else -20), cy + 4, value, 12, anchor="start" if side == "r" else "end",
                      weight="bold")
            return (cx, cy - L, "t"), (cx, cy + L, "b")
        self.text(cx, cy - 15 if lab_side != "b" else cy + 26, value, 12, anchor="middle", weight="bold")
        return (cx - L, cy, "l"), (cx + L, cy, "r")

    def motor(self, x, y, kind, name, sub=None):
        """NEMA 17 (square) or 28BYJ-48 (round); returns its wire exit point (left side, 4 leads 10 px apart)."""
        if kind == "nema":
            self.add(f'<rect x="{x}" y="{y}" width="64" height="64" rx="6" fill="#3c3c3c" stroke="#111"/>'
                     f'<circle cx="{x + 32}" cy="{y + 32}" r="14" fill="#9e9e9e" stroke="#555"/>'
                     f'<circle cx="{x + 32}" cy="{y + 32}" r="3" fill="#ddd"/>', "under")
        else:
            self.add(f'<circle cx="{x + 32}" cy="{y + 32}" r="30" fill="#c0c7cf" stroke="#6b7680"/>'
                     f'<rect x="{x - 2}" y="{y + 18}" width="20" height="28" rx="3" fill="#2563c9" stroke="#163d80"/>'
                     f'<circle cx="{x + 40}" cy="{y + 26}" r="6" fill="#e6c34a" stroke="#8a6d00"/>', "under")
        self.text(x + 72, y + 28, name, 12, weight="bold")
        for i, line in enumerate(sub or ["NEMA 17" if kind == "nema" else "28BYJ-48"]):
            self.text(x + 72, y + 44 + i * 15, line, 11, "#555")
        return x, y + 32

    def render(self):
        """Title on top, legend of the wire colours used at the bottom."""
        items = [WIRE[k] for k in WIRE if k in self.used]
        lx, ly, rows = 20, self.h + 12, [[]]
        for col, name in items:
            wdt = 34 + tw(name, 12) + 22
            if lx + wdt > self.w - 10:
                rows.append([])
                lx = 20
            rows[-1].append((lx, col, name))
            lx += wdt
        leg = []
        for r, row in enumerate(rows):
            yy = ly + 16 + r * 22
            for x, col, name in row:
                wd = 7 if col == WIRE["cable"][0] else 4
                leg.append(f'<line x1="{x}" y1="{yy - 4}" x2="{x + 26}" y2="{yy - 4}" stroke="#000" '
                           f'stroke-opacity="0.35" stroke-width="{wd + 2}" stroke-linecap="round"/>'
                           f'<line x1="{x}" y1="{yy - 4}" x2="{x + 26}" y2="{yy - 4}" stroke="{col}" '
                           f'stroke-width="{wd}" stroke-linecap="round"/>'
                           f'<text x="{x + 32}" y="{yy}" font-size="12" fill="#222">{esc(name)}</text>')
        notes = [self.note] if isinstance(self.note, str) and self.note else list(self.note or ())
        H = ly + 16 + len(rows) * 22 + 16 * len(notes) + (4 if notes else 0)
        note = "".join(f'<text x="20" y="{H - 10 - 16 * (len(notes) - 1 - i)}" font-size="11" fill="#555">{esc(n)}</text>'
                       for i, n in enumerate(notes))
        return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{H}" viewBox="0 0 {self.w} {H}" '
                f'font-family="{FONT}">\n<rect width="100%" height="100%" fill="#ffffff"/>\n'
                f'<text x="20" y="30" font-size="20" font-weight="bold" fill="#111">{esc(self.title)}</text>\n'
                + "\n".join(self.under + self.body + self.over)
                + f'\n<line x1="20" y1="{ly}" x2="{self.w - 20}" y2="{ly}" stroke="#ddd"/>\n'
                + "\n".join(leg) + note + "\n</svg>\n")


# ---- Pictures ----
METER = "NeoPixel header and J24 carry 5 V beside PA2 / PA3: meter the pin first, never wire the 5 V pin."
J8_1 = SUPPLY_SENSE[0][2].split()[-1] + " · " + J8_SENSE_PIN  # "1 · PA1"
J8_2 = SUPPLY_SENSE[1][2].split()[-1] + " · GND"


def dot(s, x, y, kind):
    s.add(f'<circle cx="{x}" cy="{y}" r="5" fill="{WIRE[kind][0]}" stroke="#000"/>', "over")


def pic_overview():
    s = Svg(960, 640, "OAFE: system overview")
    sup = s.board(20, 70, 170, "Power", right=[("p", "+ 15 V"), ("n", "−")], fill=PCB["supply"],
                  sub="PD trigger / 12-24 V")
    fa, fb = s.part(255, 127, "fuse", "3 A fuse")
    s.wire(sup["p"], fa, "supply", k=20)
    rb = s.board(340, 70, 250, "OAFE Drive", sub="MKS Robin E3 v1.1",
                 left=[("pw", "Power in +"), ("pg", "Power in −"), None, ("lcd", "Ender-3 EXP1"), None,
                       ("j8", "J8 (supply sense)"), None, None,
                       ("D+", LINK_CABLE["D+"][1] + " USART2 TX"), ("D-", LINK_CABLE["D-"][1] + " USART2 RX")],
                 right=[("x", "X socket · RA"), ("y", "Y socket · DEC"), ("z", "Z socket · AZ"),
                        ("e", "E socket · ALT")])
    s.wire(fb, rb["pw"], "supply", k=20)
    s.wire(sup["n"], rb["pg"], "gnd")
    lcd = s.stub(20, 200, 170, "Ender-3 LCD", right=[("c", "EXP3 plug")], sub="128x64, knob, buzzer")
    s.wire(lcd["c"], rb["lcd"], "ribbon")
    sp = s.stub(20, 310, 170, "Supply sense plug", right=[("c", "to J8")], sub="optional")
    s.wire(sp["c"], rb["j8"], "analog")
    for i, (sock, kind) in enumerate((("X", "nema"), ("Y", "nema"), ("Z", "byj"), ("E", "byj"))):
        mx, my = s.motor(720, 60 + i * 78, kind, STEPPERS[sock][0])
        s.wire(rb[sock.lower()], (mx, my, "l"), "ribbon", k=40)
    kinds = {"VBUS": "supply", "GND": "gnd", "D+": "tx", "D-": "rx"}
    pads = [(n, n) for n in LINK_CABLE]
    ua = s.board(380, 400, 150, "USB-C breakout", fill=PCB["usbc"], sub="Drive end", left=pads,
                 right=[None] * 4 + [("c", "")])
    tap = (300, fb[1])
    dot(s, tap[0], tap[1], "supply")
    s.wire((tap[0], tap[1], "b"), ua["VBUS"], "supply", "15 V tap", t=0.75, k=150)
    s.wire(rb["pg"], ua["GND"], "gnd", k=90)
    s.wire(rb["D+"], ua["D+"], "tx", k=60)
    s.wire(rb["D-"], ua["D-"], "rx", k=60)
    s.text(455, 586, SERIES_R + " on D+ and D- at this end", 11, "#444", "middle")
    ub = s.board(600, 400, 150, "USB-C breakout", fill=PCB["usbc"], sub="camera end", right=pads,
                 left=[None] * 4 + [("c", "")])
    s.wire(ua["c"], ub["c"], "cable", "USB-C cable", k=20)  # overview
    cam = s.board(800, 400, 150, "Camera module", fill=PCB["esp"], sub="OAFE Link",
                  left=[(n, LINK_CABLE[n][2] + {"D+": " RX", "D-": " TX"}.get(n, "")) for n in LINK_CABLE]
                  + [Head("+ ULN2003, focus"), Head("+ OV5640, microSD")])
    for n in LINK_CABLE:
        s.wire(ub[n], cam[n], kinds[n], k=20)
    s.text(875, 625, "phone ⇢ WiFi ⇢ ESP32", 12, "#444", "middle")
    return s


def pic_robin():
    s = Svg(960, 630, "Robin E3 connections",
            ("Pins are drawn by name, not in their order on the board. Motor plug: pins 1-2 one coil, 3-4 the other"
             " (plug order unverified on our board).", METER,
             "EXP1 (2x5): pin 1 is the marked one; 9 is GND, 10 beside it is 5 V. The cable's GND goes to Power in −."))
    right = []
    for sock, (axis, *_unused) in STEPPERS.items():
        right += [Head(f"{sock} socket · {axis}")] + [(sock + str(n), str(n)) for n in range(1, 5)]
    rb = s.board(330, 60, 330, "MKS Robin E3 v1.1", sub="STM32F103RC · 4 x TMC2209", row=24, top=54,
                 left=[Head("Power in 12-24 V"), ("pw", "+"), ("pg", "−"), None, None,
                       Head("EXP1 (not used by the cable)"), ("g9", "9 · GND"), ("p10", "10 · 5 V (never GND)"),
                       Head("NeoPixel header"), ("tx", LINK_CABLE["D+"][1] + " (USART2 TX)"),
                       Head("J24 BLTouch servo"), ("rx", LINK_CABLE["D-"][1] + " (USART2 RX)"), None,
                       Head("J8 (TB)"), ("j1", J8_1), ("j2", J8_2), None, None,
                       Head("Ender-3 EXP1"), ("lcd", "10-pin, stock cable")],
                 right=right)
    sup = s.board(20, 60, 150, "Supply", right=[("p", "+"), ("n", "−")], fill=PCB["supply"], sub="15 V PD trigger")
    fa, fb = s.part(225, 117, "fuse", "3 A fuse")
    s.wire(sup["p"], fa, "supply", k=20)
    s.wire(fb, rb["pw"], "supply", k=30)
    s.wire(sup["n"], rb["pg"], "gnd")
    ub = s.stub(20, 200, 170, "USB-C breakout", sub="link cable, Drive end",
                right=[("v", "VBUS"), ("g", "GND"), ("dp", "D+"), ("dm", "D-")])
    s.wire(fb, ub["v"], "supply", k=50)
    s.wire(ub["g"], rb["pg"], "gnd", k=60)
    r1a, r1b = s.part(265, rb["tx"][1], "res", SERIES_R)
    r2a, r2b = s.part(265, rb["rx"][1], "res", SERIES_R, lab_side="b")
    s.wire(ub["dp"], r1a, "tx", k=20)
    s.wire(r1b, rb["tx"], "tx", k=20)
    s.wire(ub["dm"], r2a, "rx", k=20)
    s.wire(r2b, rb["rx"], "rx", k=20)
    sp = s.stub(20, 404, 170, "Supply sense plug", sub="optional", row=24,
                right=[("a", "pin 1: R_top lead, R_bot"), ("b", "pin 2: R_bot")])
    s.wire(sp["a"], rb["j1"], "analog")
    s.wire(sp["b"], rb["j2"], "gnd")
    lcd = s.board(20, 527, 170, "Ender-3 LCD", fill=PCB["lcd"], sub="ENH12864Z-1", right=[("c", "EXP3")], top=44)
    s.wire(lcd["c"], rb["lcd"], "ribbon")
    kinds = {"X": "nema", "Y": "nema", "Z": "byj", "E": "byj"}
    for sock, (axis, st, di, en, ua) in STEPPERS.items():
        y1, y4 = rb[sock + "1"][1], rb[sock + "4"][1]
        mx, my = s.motor(740, (y1 + y4) / 2 - 32, kinds[sock], axis,
                         ["NEMA 17" if kinds[sock] == "nema" else "28BYJ-48, bipolar mod",
                          f"STEP {st} · DIR {di}", f"EN {en} · UART {ua}"])
        for j, coil in enumerate(("coilA", "coilA", "coilB", "coilB")):
            s.wire(rb[sock + str(j + 1)], (mx, my - 15 + j * 10, "l"), coil, k=40)
    return s


def pic_link_cable():
    s = Svg(960, 380, "Link cable: two USB-C breakouts, 15 V + serial, NOT USB", METER)
    lines = list(LINK_CABLE)
    kinds = {"VBUS": "supply", "GND": "gnd", "D+": "tx", "D-": "rx"}
    rb = s.stub(20, 70, 190, "Robin E3", sub="Drive end", row=34,
                right=[("VBUS", "15 V after the 3 A fuse"), ("GND", "GND · " + CABLE_GND_PIN),
                       ("D+", LINK_CABLE["D+"][1] + " (USART2 TX)"), ("D-", LINK_CABLE["D-"][1] + " (USART2 RX)")])
    pads = [(n, f"{n}  {LINK_CABLE[n][0]}") for n in lines] + [("cc", "CC1 / CC2 unused")]
    ua = s.board(300, 70, 210, "USB-C breakout A", fill=PCB["usbc"], row=34, left=pads,
                 right=[None] * 5 + [("plug", "")])
    ub = s.board(560, 70, 210, "USB-C breakout B", fill=PCB["usbc"], row=34, right=pads,
                 left=[None] * 5 + [("plug", "")])
    for n in lines:
        if n in ("D+", "D-"):
            a, b = s.part(255, rb[n][1], "res", SERIES_R, lab_side="b" if n == "D-" else None)
            s.wire(rb[n], a, kinds[n], k=10)
            s.wire(b, ua[n], kinds[n], k=10)
        else:
            s.wire(rb[n], ua[n], kinds[n])
    s.wire(ua["plug"], ub["plug"], "cable", "data-capable USB-C cable", k=20)
    cam = s.stub(820, 70, 130, "Camera module", row=34, top=46,
                 left=[("VBUS", LINK_CABLE["VBUS"][2]), ("GND", LINK_CABLE["GND"][2]),
                       ("D+", LINK_CABLE["D+"][2] + " RX"), ("D-", LINK_CABLE["D-"][2] + " TX")])
    for n in lines:
        s.wire(ub[n], cam[n], kinds[n], k=20)
    s.text(480, 365, "Label both ends “15 V – NOT USB”. Never plug it into a computer, charger or the ESP32's own"
           " USB-C port.", 12, "#b00020", "middle", "bold")
    return s


def pic_camera_power():
    s = Svg(960, 420, "Camera module power: Mini-360 buck set to 5.1 V")
    ub = s.board(20, 70, 180, "USB-C breakout B", fill=PCB["usbc"], sub="link cable, camera end",
                 right=[("v", "VBUS (15 V)"), ("g", "GND")], row=60)
    mn = s.board(290, 70, 170, "Mini-360", fill=PCB["mini"], sub="buck, set 5.1 V first",
                 left=[("i", "IN+"), ("ig", "IN−")], right=[("o", "OUT+"), ("og", "OUT−")], row=60)
    s.wire(ub["v"], mn["i"], "supply")
    s.wire(ub["g"], mn["ig"], "gnd")
    yp, yg = mn["o"][1], mn["og"][1]
    jx = 640
    s.wire(mn["o"], (jx, yp, "l"), "v5")
    s.wire(mn["og"], (jx, yg, "l"), "gnd")
    s.part(520, (yp + yg) / 2, "ecap", MINI360_CAPS[0].replace("u", "µ") + " ≥16 V", vertical=True, lab_side="b")
    s.part(590, (yp + yg) / 2, "cap", MINI360_CAPS[1].replace("u", "µ"), vertical=True, lab_side="b")
    for x in (520, 590, jx):
        dot(s, x, yp, "v5")
        dot(s, x, yg, "gnd")
    esp = s.board(740, 60, 200, "ESP32-S3 CAM", fill=PCB["esp"], left=[("5", "5V"), ("g", "GND")], row=34)
    uln = s.board(740, 210, 200, "ULN2003 board", fill=PCB["uln"], left=[("p", "+ (5-12 V)"), ("g", "−")], row=34)
    s.wire((jx, yp, "r"), esp["5"], "v5")
    s.wire((jx, yg, "r"), esp["g"], "gnd")
    s.wire((jx, yp, "r"), uln["p"], "v5")
    s.wire((jx, yg, "r"), uln["g"], "gnd")
    s.text(20, 360, "Caps at the Mini-360's output pads. IN− and OUT− are one node, the module's only ground: it"
           " reaches the Drive", 12, "#333")
    s.text(20, 378, "only through the cable. Feed it 15 V only (input limit about 23 V).", 12, "#333")
    return s


def pic_focus():
    s = Svg(960, 400, "Focus motor: ULN2003 driven by the ESP32")
    esp = s.board(20, 60, 220, "ESP32-S3 CAM", fill=PCB["esp"], sub="OAFE Link",
                  right=[(f"in{i + 1}", g) for i, g in enumerate(FOCUS)], row=30)
    mn = s.board(20, 260, 220, "Mini-360 output", fill=PCB["mini"], right=[("og", "OUT−"), ("o", "OUT+ 5.1 V")],
                 row=30, top=34)
    uln = s.board(420, 60, 220, "ULN2003 board", fill=PCB["uln"],
                  left=[(f"in{i + 1}", f"IN{i + 1}") for i in range(4)] + [None, ("m", "−"), ("p", "+ (5-12 V)")],
                  right=[None, ("mot", "motor socket")], row=30)
    for i in range(4):
        s.wire(esp[f"in{i + 1}"], uln[f"in{i + 1}"], f"in{i + 1}")
    s.wire(mn["og"], uln["m"], "gnd")
    s.wire(mn["o"], uln["p"], "v5")
    mx, my = s.motor(740, uln["mot"][1] - 32, "byj", "Focus motor",
                     ["stock 28BYJ-48, 5 wires", "JST-XH 5-pin plug in", "the module's end wall"])
    s.wire(uln["mot"], (mx, my, "l"), "ribbon", k=40)
    return s


def pic_supply_sense():
    s = Svg(960, 300, "Supply sense plug on J8 (optional)")
    sup = s.board(20, 70, 150, "Supply", right=[("p", "+")], fill=PCB["supply"], sub="same as the board's")
    fa, fb = s.part(230, sup["p"][1], "fuse", "3 A fuse")
    s.wire(sup["p"], fa, "supply", k=10)
    ra, rb_ = s.part(350, sup["p"][1], "res", SUPPLY_SENSE[0][0])
    s.wire(fb, ra, "supply", k=10)
    rob = s.board(740, 70, 200, "Robin E3 J8 (TB)", left=[("1", J8_1), ("2", J8_2)], row=60, top=40)
    y1, y2 = rob["1"][1], rob["2"][1]
    jx = 690
    s.add(f'<rect x="{jx - 75}" y="{y1 - 30}" width="{740 - jx + 79}" height="{y2 - y1 + 64}" rx="8" fill="none" '
          f'stroke="#5d4037" stroke-width="2" stroke-dasharray="6 4"/>', "under")
    s.text(jx - 69, y2 + 50, "J8 plug", 12, "#5d4037", weight="bold")
    s.wire(rb_, (jx, y1, "l"), "analog", "lead: 100 kΩ-limited signal", t=0.45)
    s.wire((jx, y1, "r"), rob["1"], "analog", k=10)
    s.part(jx, (y1 + y2) / 2, "res", SUPPLY_SENSE[1][0], vertical=True, lab_side="b")
    s.wire((jx, y2, "r"), rob["2"], "gnd", k=10)
    dot(s, jx, y1, "analog")
    s.text(20, 270, "R_top sits at the fuse tap, so a loose lead carries only a 100 kΩ-limited signal. R_bot sits in "
           "the plug, J8 pin 1 to pin 2.", 12, "#333")
    return s


def pic_temp():
    s = Svg(960, 620, "Camera temperature sensor (NTC on GPIO2)",
            "Not bench-tested.")
    esp = s.board(20, 70, 220, "ESP32-S3 CAM", fill=PCB["esp"], sub="OAFE Link",
                  right=[("v", "3V3"), None, ("a", TEMP_SENSOR[0][2] + " (ADC1 ch 1)"), None, ("g", "GND")],
                  row=34)
    ra, rb_ = s.part(400, esp["v"][1], "res", TEMP_SENSOR[0][0])
    s.wire(esp["v"], ra, "v33")
    nx, ny = 500, esp["a"][1]
    s.wire(rb_, (nx, ny, "t"), "analog", k=30)
    s.wire(esp["a"], (nx, ny, "l"), "analog", k=30)
    ca, cb = s.part(nx, ny + 60, "cap", TEMP_SENSOR[2][0] + " at the pin", vertical=True, lab_side="l")
    na, nb = s.part(620, ny + 60, "ntc", TEMP_SENSOR[1][0], vertical=True)
    s.wire((nx, ny, "b"), ca, "analog", k=5)
    s.wire((nx, ny, "r"), na, "analog", k=40)
    s.wire(nb, cb, "gnd", k=30)
    s.wire(cb, esp["g"], "gnd", k=40)
    dot(s, nx, ny, "analog")
    dot(s, nx, ny + 90, "gnd")
    for i, line in enumerate(("R and C sit at the ESP32 pin; only the", "NTC and its two wires go to the camera:",
                              "twisted pair, 28-30 AWG silicone wire,", "away from the Mini-360 and the ribbon.")):
        s.text(700, 100 + i * 17, line, 12, "#333")
    # Mounting, side view (x 20-350, y 340-480), not to scale
    s.text(20, 336, "Mounting (side view, not to scale)", 14, weight="bold")
    for x, w in ((20, 126), (223, 127)):
        s.add(f'<rect x="{x}" y="372" width="{w}" height="66" fill="#c9ced6" stroke="#555"/>'
              f'<rect x="{x}" y="438" width="{w}" height="8" fill="#bcd7f0" stroke="#5a8"/>')
    s.add('<rect x="20" y="446" width="330" height="50" fill="#2f8f4e" stroke="#145"/>'
          '<rect x="146" y="372" width="77" height="74" fill="#e9e3d2" stroke="#999" stroke-dasharray="3 3"/>'
          '<circle cx="184" cy="413" r="33" fill="#b5651d" stroke="#222" stroke-width="2"/>'
          '<rect x="120" y="362" width="130" height="8" fill="#f2c94c" stroke="#a88a10"/>'
          '<line x1="174" y1="384" x2="174" y2="368" stroke="#222" stroke-width="2"/>'
          '<line x1="194" y1="384" x2="194" y2="368" stroke="#222" stroke-width="2"/>', "over")
    legend = (("#f2c94c", "Kapton tape over the hole and onto the heatsink"),
              ("#b5651d", "MF52 bead, 3 mm, in non-conductive thermal paste; leads in heat-shrink"),
              ("#c9ced6", "heatsink, 3.5 mm hole through the base (never a fin)"),
              ("#bcd7f0", "adhesive thermal pad, cut round the hole"),
              ("#2f8f4e", "OV5640 module PCB, sensor behind it"))
    for i, (col, text) in enumerate(legend):
        y = 516 + i * 20
        s.add(f'<rect x="20" y="{y}" width="14" height="14" fill="{col}" stroke="#555"/>', "over")
        s.text(42, y + 11, text, 12)
    # Reading table, B 3950, divider 10 k from 3V3
    s.text(520, 336, "Reading, B 3950, 10 kΩ divider", 14, weight="bold")
    cols = (520, 590, 670, 760, 870)
    for x, head in zip(cols, ("Temp.", "NTC", "Node", "Error, R 5 %", "R 1 %")):
        s.text(x, 362, head, 12, "#345", weight="bold")
    for i, row in enumerate(TEMP_READINGS):
        for x, cell in zip(cols, row):
            s.text(x, 384 + i * 20, cell, 12)
    s.text(520, 384 + len(TEMP_READINGS) * 20 + 14, "A resistor's tolerance shifts every reading by the same", 12, "#333")
    s.text(520, 384 + len(TEMP_READINGS) * 20 + 31, "fraction: an offset, not noise.", 12, "#333")
    return s


def pic_holdup():
    s = Svg(960, 530, "Power hold-up and input filtering (optional, not bench-tested)",
            ("D1 anode at the PD trigger, C1 after D1 and before the 3 A fuse: a short downstream still blows the fuse. "
             "TVS only on a fixed 15 V rail.",
             "Capacitors do not cover a USB-PD renegotiation (0.3-1 s), and they do not make a 20 V source safe for the "
             "Mini-360."))
    sup = s.board(20, 70, 170, "PD trigger", right=[("p", "+ 15 V"), ("n", "−")], fill=PCB["supply"],
                  sub="from the power bank", row=60)
    yp, yg = sup["p"][1], sup["n"][1]
    na, nb = s.part(245, yp, "ntc", "NTC 5 Ω (opt.)")
    da, db = s.part(360, yp, "diode", "D1 SS54 / SB540")
    fa, fb = s.part(660, yp, "fuse", "3 A fuse")
    rb = s.board(790, 70, 150, "Robin E3", right=[], left=[("p", "Power in +"), ("n", "Power in −")], row=60,
                 sub="and the link cable tap")
    s.wire(sup["p"], na, "supply", k=10)
    s.wire(nb, da, "supply", k=10)
    s.wire(db, fa, "supply")
    s.wire(fb, rb["p"], "supply", k=10)
    s.wire(sup["n"], rb["n"], "gnd")
    for x, kind, val in ((430, "ecap", "C1 2200–4700 µF"), (610, "tvs", "TVS SMBJ16A (opt.)")):
        s.part(x, (yp + yg) / 2, kind, val, vertical=True, lab_side="l")
        dot(s, x, yp, "supply")
        dot(s, x, yg, "gnd")
    ub = s.stub(790, 280, 150, "USB-C breakout A", sub="link cable, Drive end", left=[("v", "VBUS"), ("g", "GND")],
                row=34)
    dot(s, 750, yp, "supply")
    s.wire((750, yp, "b"), ub["v"], "supply", k=50)
    dot(s, 720, yg, "gnd")
    s.wire((720, yg, "b"), ub["g"], "gnd", k=50)
    s.text(20, 270, "Hold time 15 V → 7 V: t ≈ 88 × C(F) ÷ P(W). At 4.5 W (Link + camera): 2200 µF ≈ 40 ms, 4700 µF "
           "≈ 90 ms,", 12, "#333")
    s.text(20, 288, "2 × 4700 µF ≈ 180 ms. About half with the Drive tracking (estimates).", 12, "#333")
    s.text(20, 340, "Camera module: Mini-360 input, C2 (optional)", 14, "#111", weight="bold")
    ucb = s.board(20, 360, 180, "USB-C breakout B", fill=PCB["usbc"], sub="link cable, camera end",
                  right=[("v", "VBUS (15 V)"), ("g", "GND")], row=60)
    mn = s.board(500, 360, 170, "Mini-360", fill=PCB["mini"], sub="buck, set 5.1 V first",
                 left=[("i", "IN+"), ("ig", "IN−")], right=[], row=60)
    s.wire(ucb["v"], mn["i"], "supply")
    s.wire(ucb["g"], mn["ig"], "gnd")
    y1, y2 = mn["i"][1], mn["ig"][1]
    s.add(f'<rect x="258" y="{y1 - 16}" width="192" height="{y2 - y1 + 56}" rx="8" fill="none" stroke="#5d4037" '
          f'stroke-width="2" stroke-dasharray="6 4"/>', "under")
    s.text(264, y1 - 22, "optional", 12, "#5d4037", weight="bold")
    for x, kind, val in ((310, "ecap", "C2 47 µF 35 V"), (400, "cap", "100 nF 50 V")):
        s.part(x, (y1 + y2) / 2, kind, val, vertical=True, lab_side="b")
        dot(s, x, y1, "supply")
        dot(s, x, y2, "gnd")
    return s


PICTURES = {
    "overview": pic_overview,
    "robin-e3": pic_robin,
    "link-cable": pic_link_cable,
    "camera-power": pic_camera_power,
    "focus": pic_focus,
    "supply-sense": pic_supply_sense,
    "temp-sensor": pic_temp,
    "power-holdup": pic_holdup,
}


def generate():
    return {f"wiring-{name}.svg": fn().render() for name, fn in PICTURES.items()}


def to_png(svg_path, png_path):
    w, h = (int(float(v)) for v in svg_path.read_text(encoding="utf-8").split('viewBox="0 0 ', 1)[1].split('"')[0]
            .split())
    browser = os.environ.get("BROWSER", "google-chrome")
    with tempfile.TemporaryDirectory() as prof:
        subprocess.run([browser, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
                        "--user-data-dir=" + prof, "--force-device-scale-factor=2", f"--window-size={w},{h}",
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
