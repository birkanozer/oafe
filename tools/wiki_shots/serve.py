"""Mock bridge for the wiki screenshots: serves app/ (argv[1]) on PORT, every /api the page reads, a WebSocket /ws
answering LX200 like a Robin E3 (tracking M42, clock and site set; settings rows and step lists from lcd_render --xcl in
argv[3], a file of `lcd_render --xcl` lines), and stars.jpg (a made-up star field) as the live view on PORT+1 (an
MJPEG stream, the same frame twice a second). Stdlib only. Started by tools/wiki_shots/run.sh.

Like the Link, /ws answers LX200 in text frames and pushes the subscribed topics' API bodies in binary frames
(firmware/link/src/core/Push.hpp; MOCK_NOPUSH=1 in the environment: no pushes, the page's HTTP polls). A served tree
with a headers.json ({path: [type, cache, etag]}, e.g. the Link's generated app_dist plus that file) is served with
the Link's headers and 304s. GET /mockstats (not counted) tells the requests and connections the mock has seen per
path and port, for a socket count, the LX200 commands it answered on /ws ("lx") and the last 300 in order ("seq"). The
mount state (topic mnt, GET /api/mount) is built from the LX200 replies (mock_lx overrides included) and pushed every
second, as the Link does. Silent commands (lx.js shapeOf "n") get no reply, as on the Robin. GET /mockold?on=1 answers
like a v0.19 Drive behind a v0.20 Link (no :XCI/:XCM/:XCR/:XHP, a 13-field :XU#); /mockold?on=0 back."""
import base64
import datetime
import hashlib
import json
import math
import os
import re
import struct
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

APP = Path(sys.argv[1]).resolve()
PORT = int(sys.argv[2])
HERE = Path(__file__).resolve().parent
STARS = (HERE / "stars.jpg").read_bytes()
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css",
         ".json": "application/json", ".png": "image/png"}

HEADERS = json.loads((APP / "headers.json").read_text()) if (APP / "headers.json").is_file() else {}
NOPUSH = os.environ.get("MOCK_NOPUSH") == "1"
PUSH = {"info": "/api/info", "nets": "/api/wifi", "cam": "/api/cam", "ses": "/api/cam/session", "guide": "/api/guide",
        "solve": "/api/cam/solve", "focus": "/api/focus", "af": "/api/focus/auto", "sd": "/api/sd", "cat": "/api/catalog",
        "mnt": "/api/mount"}
STATS = {"requests": {}, "open": {}, "opened": {}, "peak": {}, "lx": {}, "seq": []}
STATS_LOCK = threading.Lock()


def count(kind, key, d=1):
    with STATS_LOCK:
        m = STATS[kind]
        m[key] = m.get(key, 0) + d
        if kind == "open":
            STATS["peak"][key] = max(STATS["peak"].get(key, 0), m[key])

XCL, XCA = {}, {}
for line in Path(sys.argv[3]).read_text().splitlines():
    k, body = line.split(" ", 1)
    (XCL if k.startswith("XCL") else XCA)[int(k[3:])] = body
XCA_SPD = {i: float(b.split(",")[2]) for i, b in XCA.items() if b.count(",") >= 3}  # :XCA steps per degree



def fake_fits(w=320, h=240):
    """A small 16-bit FITS like a session frame (BZERO 32768, ADU << 8): noise and a few stars, for the Files preview."""
    cards = ["SIMPLE  =                    T", "BITPIX  =                   16", "NAXIS   =                    2",
             "NAXIS1  = %20d" % w, "NAXIS2  = %20d" % h, "BZERO   =              32768.0", "END"]
    head = "".join(c.ljust(80) for c in cards).ljust(2880).encode()
    stars = [(37, 51, 120), (210, 90, 180), (150, 170, 90), (280, 30, 60), (90, 200, 140), (250, 210, 100)]
    px = bytearray()
    for y in range(h):
        for x in range(w):
            v = 70 + ((x * 7919 + y * 104729) % 13)
            for sx, sy, a in stars:
                d2 = (x - sx) ** 2 + (y - sy) ** 2
                if d2 < 40:
                    v += int(a * math.exp(-d2 / 4.0))
            px += struct.pack(">h", (min(v, 255) << 8) - 32768)
    return head + bytes(px).ljust((len(px) + 2879) // 2880 * 2880, b"\0")


FITS = fake_fits()
SES_ID = "20261201-204512_M42_10s_x12"
hist = [[round(1.2 * math.sin(i / 4.0) + 0.3 * math.cos(i * 1.7), 2), round(0.8 * math.cos(i / 5.0) - 0.2 * math.sin(i * 1.3), 2)] for i in range(60)]
API = {
    "/api/info": {"version": "0.18.0", "ip": "192.168.4.1", "mode": 2, "ssid": "OAFE-Link", "defaultPass": False, "defaultPassIgnored": False,
                  "sta": "Phone Hotspot", "staIp": "172.20.10.4", "staRssi": -61, "join": "idle", "planes": False},
    "/api/wifi": {"nets": ["Phone Hotspot", "Home WiFi"], "max": 5},
    "/api/sd": {"present": True, "sizeMB": 30436, "freeMB": 28911, "busy": False, "check": {"state": "ok", "unstacked": 0}},
    "/api/catalog": {"card": True, "present": True, "stars": 2012584, "mag": 12.0, "bytes": 16100672, "internet": True,
                     "phase": "idle", "piece": 65536},
    "/api/update": {"current": "0.18.0", "latest": "v0.18.0", "internet": True, "newer": False, "quiet": True, "phase": "idle",
                    "channel": "stable", "official": True, "ahead": False},
    "/api/robin/update": {"phase": "idle", "percent": 0, "robin": {"version": "0.18.0", "board": 3001, "official": True,
                          "loader": True}, "available": "0.18.0", "card": "", "cardOfficial": False, "offer": "same",
                          "backup": "", "diff": [], "quiet": True, "internet": True, "restore": "", "restoreSet": 0,
                          "restoreSkipped": [], "bridgeOfficial": True, "channel": "stable"},
    "/api/robin/backups": {"files": ["robin-settings-20261201-213000.json", "robin-settings-20261115-201512.json"]},
    "/api/cam": {"ok": True, "state": "ready", "sensor": "OV5640", "width": 1280, "height": 960, "fps": 12,
                 "sizes": ["QVGA", "VGA", "SVGA", "XGA", "HD", "SXGA", "UXGA", "QXGA"], "framesize": "SXGA", "quality": 12,
                 "aec": False, "exposure": 1200, "exposureMax": 2000, "agc": False, "gain": 16, "gainMax": 64,
                 "vflip": False, "hmirror": False, "streamPort": PORT + 1, "capture": "idle"},
    "/api/cam/session": {"state": "done", "id": SES_ID, "count": 12, "done": 12, "stacked": 12,
                         "stack": "OAFE/STACK/%s_stack.jpg" % SES_ID, "fits": "OAFE/STACK/%s_stack.fits" % SES_ID,
                         "over": False, "sat": 0.0},
    "/api/cam/darks": {"state": "idle", "pairs": "10x1,10x2,10x4,20x1,20x2,20x4,30x1,30x2,30x4,40x1,40x2,40x4,50x1,50x2,50x4", "frames": 20,
                       "todo": 0, "made": 0, "skipped": 0, "chk": {"seq": 0, "todo": 15, "skip": 0, "secs": 11955}},
    "/api/cam/solve": {"state": "done", "ra": "05:35:21", "dec": "-05°23′10″", "rot": 12.4, "mirror": False, "scale": 1.431,
                       "rms": 2.1, "dRa": 1.2, "dDec": -0.8, "matched": 18, "stars": 41, "sync": "idle",
                       "polar": "done", "polarAlt": 4.2, "polarAz": -2.6, "polarRun": 1, "altDone": False, "azDone": False},
    "/api/guide": {"state": "idle", "calibrated": True, "angle": 12, "rateRa": 3.1, "rateDec": 2.9, "backlash": 120,
                   "scale": 1.43, "calScale": 1.45, "history": hist, "rms": {"ra": 0.86, "dec": 0.61, "total": 1.05},
                   "last": {"dx": 0.4, "dy": -0.3, "raMs": 120, "decMs": 0, "stars": 9},
                   "set": {"aggrRa": 0.7, "aggrDec": 0.7, "minPx": 0.2, "maxMs": 2000, "decMode": "auto", "polarFix": False},
                   "drift": {"state": "off", "samples": 0, "windowS": 0, "rate": 0, "ha": 0, "nudges": 0, "used": 0,
                             "lastAlt": 0, "lastAz": 0}, "source": "loop", "step": 0},
    "/api/sessions": {"sessions": [
        {"id": SES_ID, "date": "20261201-204512", "target": "M42", "exp": 10, "count": 12, "frames": 12, "gain": 4,
         "stack": "OAFE/STACK/%s_stack.jpg" % SES_ID, "fits": "OAFE/STACK/%s_stack.fits" % SES_ID, "running": False},
        {"id": "20261130-221004_M31_20s_x30", "date": "20261130-221004", "target": "M31", "exp": 20, "count": 30,
         "frames": 30, "gain": 8, "stack": "OAFE/STACK/20261130-221004_M31_20s_x30_stack.jpg",
         "fits": "OAFE/STACK/20261130-221004_M31_20s_x30_stack.fits", "running": False},
        {"id": "20261130-214512_DARK_20s_x10", "date": "20261130-214512", "target": "DARK", "exp": 20, "count": 10,
         "frames": 10, "gain": 8, "stack": "OAFE/STACK/20261130-214512_DARK_20s_x10_stack.jpg", "fits": "",
         "running": False}], "more": False},
    "/api/focus": {"pos": 2500, "max": 100000, "moving": False, "target": 2500, "backlash": 20, "turnSteps": 4096,
                   "gear": 4.0, "mmTurn": 20.0, "perMm": 819.2},
    "/api/focus/auto": {"state": "done", "best": 2480, "samples": [[1500, 9.1], [1700, 7.4], [1900, 5.6], [2100, 4.2], [2300, 3.3],
                                                                   [2500, 3.0], [2700, 3.4], [2900, 4.4], [3100, 5.9], [3300, 7.6], [3500, 9.4]]},
    "/api/optics": {"name": "76/700", "tel": 700, "ap": 76, "pitch": 1.4, "lens": 3.6, "mode": "afocal", "camMode": "afocal",
                    "eyes": [[25, 52], [12.5, 52], [8, 52]], "barlows": [2, 3, 0.5],
                    "presets": [{"e": 0, "b": -1, "n": "Wide", "scale": 2.86, "fovW": 2.03, "fovH": 1.53, "mag": 28, "warn": ["pupil"]},
                                {"e": 1, "b": -1, "n": "", "scale": 1.43, "fovW": 1.02, "fovH": 0.76, "mag": 56, "warn": []},
                                {"e": 2, "b": -1, "n": "Moon", "scale": 0.92, "fovW": 0.65, "fovH": 0.49, "mag": 87.5, "warn": []},
                                {"e": 1, "b": 0, "n": "", "scale": 0.72, "fovW": 0.51, "fovH": 0.38, "mag": 112, "warn": ["circle"]}],
                    "active": 1, "busy": False, "opening": 1.4, "w": 2556, "h": 1920, "efl": 201.6, "scale": 1.43,
                    "fovW": 1.02, "fovH": 0.76, "fRatio": 9.21, "exitPupil": 1.36, "mag": 56, "trueField": 0.93,
                    "circlePx": 2400, "wbR": 0, "wbB": 0, "warn": []},
}
STATE = {"overrides": {}}  # /mock?api=/api/x&json=... replaces one reply (a shot of another state)

# The Align page's automatic run, played out in time (a POST starts it; GET and the pushes show where it is):
# autofocus (POST /api/focus/auto), the Link's alignment job (POST /api/cam/solve {"align":true}), a plain solve and a
# Sync. /mockrun?fail=<step>&error=<token> makes the next run fail at that step ("af", or a Link step: first, moving,
# second, correcting, refresh, homing, decturn, homesolve, return); /mockrun?speed=<x> plays it x times faster;
# /mockrun clears both. A STOP (POST {"stop":true}) ends a run "stopped" where it is; an :XU# override with state 0
# (the LCD's STOP: tracking off) ends it "trackoff" at its next move, as the Link's gate does.
SIM = {"solve": None, "af": None, "fail": {}, "speed": 1.0}
SIM_LOCK = threading.Lock()
# (polar step, state, seconds, round, polarAlt, polarAz): the measured error shows from the first correction on.
ALIGN = [("first", "exposing", 2.0, 0, None, None), ("first", "solving", 1.5, 0, None, None),
         ("moving", "moving", 2.0, 0, None, None), ("second", "exposing", 2.0, 0, None, None),
         ("second", "solving", 1.5, 0, None, None), ("correcting", "moving", 2.0, 1, 24.6, -12.3),
         ("refresh", "exposing", 2.0, 1, 24.6, -12.3), ("correcting", "moving", 2.0, 2, 6.2, -3.1),
         ("refresh", "solving", 1.5, 2, 6.2, -3.1), ("homing", "moving", 2.5, 2, 1.4, -0.9),
         ("decturn", "moving", 2.0, 2, 1.4, -0.9), ("homesolve", "exposing", 2.0, 2, 1.4, -0.9),
         ("homesolve", "solving", 1.5, 2, 1.4, -0.9), ("return", "moving", 2.5, 2, 1.4, -0.9)]
SOLVED = {"ra": "18:36:56", "dec": "+38:47:01", "raDeg": 279.234, "decDeg": 38.784, "rot": 12.4, "scale": 1.431,
          "mirror": False, "matched": 18, "rms": 2.1, "seconds": 3.2, "dRa": 1.2, "dDec": -2.3}


def sim_solve():
    """GET /api/cam/solve while a simulated job exists (None: the static reply)."""
    with SIM_LOCK:
        j = SIM["solve"]
        if not j:
            return None
        if j.get("end"):
            return j["end"]
        el = (time.time() - j["t0"]) * SIM["speed"]
        base = {"stars": 31, "exp": 2.0, "gain": 8, "sync": "idle"}
        if j["kind"] == "sync":
            if el < 1.5:
                return dict(j["last"], sync="busy")
            j["end"] = dict(j["last"], sync="ok")
            return j["end"]
        if j["kind"] == "solve":
            if el < 3.5:
                return dict(base, state="exposing" if el < 2 else "solving")
            j["end"] = dict(base, state="done", **SOLVED)
            return j["end"]
        t = 0
        for step, state, secs, rnd, alt, az in ALIGN:
            t += secs
            if el < t or SIM["fail"].get("at") == step:  # a failing step ends the run once reached, however late the GET
                # As the Link's gate before each of its moves: tracking off (an LCD STOP, /mocklx :XU# state 0) ends it.
                if state == "moving" and lx(":XU#").split(",")[0] == "0":
                    j["end"] = dict(base, state="failed", error="trackoff", polar="failed", polarAt=step,
                                    polarRound=rnd, polarRounds=5)
                    return j["end"]
                if SIM["fail"].get("at") == step:
                    j["end"] = dict(base, state="failed", error=SIM["fail"].get("error", "nomatch"), polar="failed",
                                    polarAt=step, polarRound=rnd, polarRounds=5)
                    if alt is not None:
                        j["end"].update(polarAlt=alt, polarAz=az, polarRun=rnd + 1, altDone=True, azDone=True)
                    return j["end"]
                b = dict(base, state=state, polar=step, polarRound=rnd, polarRounds=5)
                if alt is not None:
                    b.update(polarAlt=alt, polarAz=az, polarRun=rnd + 1, altDone=rnd > 0, azDone=rnd > 0)
                j["at"] = step
                return b
        j["end"] = dict(base, state="done", polar="done", polarAlt=1.4, polarAz=-0.9, polarRun=3, altDone=True,
                        azDone=True, polarRound=2, polarRounds=5, homeRa=118, homeDec=-34)
        return j["end"]


def sim_af():
    """GET /api/focus/auto while a simulated run exists (None: the static reply)."""
    with SIM_LOCK:
        a = SIM["af"]
        if not a:
            return None
        if a.get("end"):
            return a["end"]
        el = (time.time() - a["t0"]) * SIM["speed"]
        curve = API["/api/focus/auto"]["samples"]
        n = min(len(curve), int(el / 0.3))
        if SIM["fail"].get("at") == "af" and el > 2:
            a["end"] = {"state": "failed", "samples": curve[:n], "best": None, "error": SIM["fail"].get("error", "nostar")}
            return a["end"]
        if el < 3.6:
            return {"state": "running", "samples": curve[:n], "best": None}
        a["end"] = dict(API["/api/focus/auto"])
        return a["end"]


def sim_post(path, body):
    with SIM_LOCK:
        if path == "/api/focus/auto":
            if body.get("stop"):
                a = SIM["af"]
                if a and not a.get("end"):
                    a["end"] = {"state": "failed", "samples": [], "best": None, "error": "stopped"}
            elif body.get("start"):
                SIM["af"] = {"t0": time.time()}
            return
        if path != "/api/cam/solve":
            return
        j = SIM["solve"]
        if body.get("stop"):
            if j and not j.get("end"):
                j["end"] = {"state": "failed", "error": "stopped", "stars": 31, "sync": "idle"}
                if j["kind"] == "align":
                    j["end"].update(polar="failed", polarAt=j.get("at", "first"), polarRound=0, polarRounds=5)
            return
        if body.get("sync"):
            last = (j and j.get("end")) or dict(API["/api/cam/solve"])
            SIM["solve"] = {"t0": time.time(), "kind": "sync", "last": last}
        else:
            SIM["solve"] = {"t0": time.time(), "kind": "align" if body.get("align") else "solve"}


def api_body(api):
    """A GET /api reply: an override first, then a simulated run, then the static one."""
    if api in STATE["overrides"]:
        return STATE["overrides"][api]
    live = sim_solve() if api == "/api/cam/solve" else sim_af() if api == "/api/focus/auto" else None
    return live if live is not None else API.get(api, {})


# The shots show 2026-12-01 23:00 at the site (UTC+3): M42 well up, dark sky. The page gets the same offset (/fake).
def utcnow():
    return datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)


OFFSET = datetime.datetime(2026, 12, 1, 20, 0, 0) - utcnow()


LXO = {}  # /mocklx?cmd=...&reply=... replaces one LX200 reply
OLD = {"on": False}  # /mockold: a v0.19 Drive
SILENT = re.compile(r"^:(Q|M[ewns]#|MA[LZ]|R[SMCG]#|h[FP]#|F[1-4+\-QFS]#|XS)")  # app/lx.js shapeOf "n"
XCI = {0: "1,2|5,30,120,600,3600,36000", 1: "1,2|5,30,120,600,3600,36000", 2: "1,2|1,10,60,600,3600,7200",
       3: "1,2|100,500,1000,2000,5000", 4: "1,2|1,10,60,600,3600,7200"}


def mount():
    """GET /api/mount, push mnt: the Link's own :XU#, :GR#, :GD# replies without their '#' and the age of the :XU#."""
    return {"xu": lx(":XU#")[:-1], "ra": lx(":GR#")[:-1], "dec": lx(":GD#")[:-1], "age": 150}


def lx(cmd):
    if cmd in LXO:
        return LXO[cmd]
    if SILENT.match(cmd):
        return ""
    if OLD["on"]:
        if cmd == ":XU#":
            return "1,1,1,1,0,0,0,00000,11111,1,20117,-19408,0#"  # v0.19: 13 fields, no home/site/lock
        if re.match(r"^:(XCI|XCM|XCR|XHP)", cmd):
            return "#"
    now = utcnow() + OFFSET + datetime.timedelta(hours=3)
    if cmd == ":XU#":
        return "1,1,1,1,0,0,0,00000,11111,1,20117,-19408,0,0,11111,1,0#"  # v0.20: unsaved, refusals, home, site, lock (ready)
    if cmd == ":GR#":
        return "05:35:17#"
    if cmd == ":GD#":
        return "-05*23:28#"
    if cmd == ":Gr#":
        return "05:35:17#"
    if cmd == ":Gd#":
        return "-05*23:28#"
    if cmd == ":Gt#":
        return "+41*01#"
    if cmd == ":Gg#":
        return "-028*58#"
    if cmd == ":GG#":
        return "-03#"
    if cmd == ":GC#":
        return now.strftime("%m/%d/%y#")
    if cmd == ":GL#":
        return now.strftime("%H:%M:%S#")
    if cmd == ":XCN#":
        return "%d#" % len(XCL)
    if cmd.startswith(":XCL"):
        return XCL.get(int(cmd[4:-1]), "") + "#"
    if cmd.startswith(":XCG"):
        return XCL[int(cmd[4:-1])].split(",")[5] + "#"
    if cmd.startswith(":XCA"):
        return XCA.get(int(cmd[4:-1]), "") + "#"
    if cmd == ":Fp#":
        return "2500#"
    if cmd.startswith(":XCI"):
        return XCI.get(int(cmd[4:-1]), "") + "#"
    if cmd.startswith((":XCM", ":XCR", ":XHP")):
        return "1#"
    if cmd == ":GX#":  # RA/DEC slew steps from home (RA ~ +1.25 deg east: the counter goes down north; DEC ~ -0.5 deg)
        return "Tracking,--T---,%d,%d,927,053517,-052328,2500,#" % (int(-1.25 * XCA_SPD.get(0, 0)), int(-0.5 * XCA_SPD.get(1, 0)))
    if cmd == ":XGAA#":
        return "%d|%d#" % (int(0.2 * XCA_SPD.get(2, 0)), int(-0.05 * XCA_SPD.get(4, 0)))
    if cmd.startswith(":S") or cmd.startswith(":XCS"):
        return "1"
    return "0#"


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def setup(self):
        super().setup()
        self.port = self.server.server_address[1]
        count("open", self.port)
        count("opened", self.port)

    def finish(self):
        try:
            super().finish()
        finally:
            count("open", self.port, -1)

    def send(self, code, body, ctype):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path, _, query = self.path.partition("?")
        if path == "/mockstats":
            with STATS_LOCK:
                body = json.dumps(STATS).encode()
            return self.send(200, body, "application/json")
        count("requests", "%d %s" % (self.port, path))
        if path == "/stream" and self.port == PORT + 1:
            return self.mjpeg()
        if path == "/ws":
            try:
                return self.ws()
            except OSError:  # the page navigated away
                return
        if path == "/api/cam/file" and ".fits" in query.lower():
            return self.send(200, FITS, "application/fits")
        if path in ("/stream", "/api/cam/file"):
            return self.send(200, STARS, "image/jpeg")
        if path == "/fake":
            return self.send(200, str(int(OFFSET.total_seconds() * 1000)).encode(), "text/plain")
        if path == "/mockold":
            OLD["on"] = "on=1" in query
            return self.send(200, b"ok", "text/plain")
        if path == "/mocklx":
            from urllib.parse import unquote
            q = dict(p.split("=", 1) for p in query.split("&") if "=" in p)
            if "reply" in q:
                LXO[unquote(q["cmd"])] = unquote(q["reply"])
            else:
                LXO.clear()
            return self.send(200, b"ok", "text/plain")
        if path == "/mockrun":
            q = dict(p.split("=", 1) for p in query.split("&") if "=" in p)
            with SIM_LOCK:
                SIM["fail"] = {"at": q["fail"], "error": q.get("error", "nomatch")} if "fail" in q else {}
                SIM["speed"] = float(q.get("speed", "1"))
                SIM["solve"] = SIM["af"] = None
            return self.send(200, b"ok", "text/plain")
        if path == "/mock":
            q = dict(p.split("=", 1) for p in query.split("&") if "=" in p)
            from urllib.parse import unquote
            api = unquote(q["api"])
            if "json" in q:
                STATE["overrides"][api] = json.loads(unquote(q["json"]))
            else:
                STATE["overrides"].pop(api, None)
            return self.send(200, b"ok", "text/plain")
        if path == "/api/files" and path not in STATE["overrides"]:  # GET /api/files?dir=...: a folder by its name
            from urllib.parse import unquote
            d = unquote(dict(p.split("=", 1) for p in query.split("&") if "=" in p).get("dir", ""))
            if d == "OAFE/RAW":
                es = [{"name": s["id"], "dir": True, "size": 0, "time": 0} for s in API["/api/sessions"]["sessions"]]
            elif d.startswith("OAFE/RAW/"):
                sid = d[9:]
                es = [{"name": "session.txt", "dir": False, "size": 6120, "time": 1796165112}] + [
                    {"name": "%s_%04d.fits" % (sid, k), "dir": False, "size": 9826560, "time": 1796165112 + 25 * k}
                    for k in range(12, 0, -1)]
            else:
                es = [{"name": "OAE_%04d.jpg" % k, "dir": False, "size": 912384 + 1000 * k, "time": 1796164000 + 60 * k}
                      for k in range(8, 0, -1)]
            return self.send(200, json.dumps({"dir": d, "entries": es, "more": False}).encode(), "application/json")
        if path == "/api/mount" and path not in STATE["overrides"]:
            return self.send(200, json.dumps(mount()).encode(), "application/json")
        if path.startswith("/api/"):
            return self.send(200, json.dumps(api_body(path)).encode(), "application/json")
        f = APP / ("index.html" if path == "/" else path.lstrip("/"))
        if not f.is_file() or APP not in f.resolve().parents:
            return self.send(404, b"not found", "text/plain")
        h = HEADERS.get("/index.html" if path == "/" else path)
        if h:  # the Link's headers: its type, Cache-Control, ETag and 304
            if self.headers.get("If-None-Match") == h[2]:
                self.send_response(304)
                self.send_header("ETag", h[2])
                self.send_header("Cache-Control", h[1])
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            body = f.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", h[0])
            self.send_header("Cache-Control", h[1])
            self.send_header("ETag", h[2])
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        self.send(200, f.read_bytes(), TYPES.get(f.suffix, "application/octet-stream"))

    def mjpeg(self):
        self.send_response(200)
        self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=oaeframe")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            while True:
                self.wfile.write(b"--oaeframe\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n" % len(STARS))
                self.wfile.write(STARS + b"\r\n")
                self.wfile.flush()
                time.sleep(0.5)
        except OSError:  # the page closed the stream
            self.close_connection = True

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n)
        try:
            sim_post(self.path.split("?")[0], json.loads(raw or b"{}"))
        except ValueError:  # not JSON (an upload)
            pass
        # the job routes answer 202 Accepted, as on the Link (solve.js, cam.js check it); settings and stops 200
        accepted = self.path.split("?")[0] in ("/api/cam/solve", "/api/cam/session", "/api/cam/darks", "/api/focus/auto")
        if b'"stop"' in raw:  # a stop answers 200 on the Link
            accepted = False
        self.send(202 if accepted else 200, b'{"ok":true}', "application/json")

    def ws(self):
        key = self.headers["Sec-WebSocket-Key"]
        acc = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", acc)
        self.end_headers()
        self.wfile.flush()
        r, w = self.rfile, self.wfile
        wlock = threading.Lock()
        sub = {"topics": set(), "sent": {}, "alive": True}

        def frame(op, data):
            with wlock:
                n = len(data)
                w.write(bytes([0x80 | op, n]) if n < 126 else bytes([0x80 | op, 126]) + struct.pack(">H", n))
                w.write(data)
                w.flush()

        def pusher():  # as the Link: every second, each subscribed topic that changed or went 10 s unsent, one frame each
            while sub["alive"]:
                for t in sorted(sub["topics"]):
                    api = PUSH.get(t)
                    if not api:
                        continue
                    body = json.dumps(STATE["overrides"].get(api) or (mount() if t == "mnt" else api_body(api)))
                    last = sub["sent"].get(t)
                    if not last or last[0] != body or time.time() - last[1] >= 10 or t == "mnt":  # mnt: a heartbeat
                        try:
                            frame(2, (t + " " + body).encode())
                        except (OSError, ValueError):
                            return
                        sub["sent"][t] = (body, time.time())
                time.sleep(1)

        if not NOPUSH:
            threading.Thread(target=pusher, daemon=True).start()
        try:
            self.ws_loop(r, frame, sub)
        finally:
            sub["alive"] = False

    def ws_loop(self, r, frame, sub):
        buf = ""
        while True:
            h = r.read(2)
            if len(h) < 2:
                return
            op, ln = h[0] & 15, h[1] & 127
            if ln == 126:
                ln = struct.unpack(">H", r.read(2))[0]
            elif ln == 127:
                ln = struct.unpack(">Q", r.read(8))[0]
            mask = r.read(4) if h[1] & 128 else b"\0\0\0\0"
            data = bytes(b ^ mask[k % 4] for k, b in enumerate(r.read(ln)))
            if op == 8:
                return
            if op == 9:
                continue
            if op == 1 and data[:1] == b"{":  # a push subscription: "{push info,cam}"
                text = data.decode("latin-1")
                sub["topics"] = set(n for n in text[5:-1].replace(",", " ").split()) if text.startswith("{push") else set()
                sub["sent"] = {}
                continue
            buf += data.decode("latin-1")
            while "#" in buf:
                j = buf.index("#")
                cmd, buf = buf[: j + 1], buf[j + 1:]
                cmd = cmd[cmd.index(":"):] if ":" in cmd else cmd
                count("lx", cmd)
                with STATS_LOCK:
                    STATS["seq"] = (STATS["seq"] + [cmd])[-300:]
                reply = lx(cmd)
                if reply:
                    frame(1, reply.encode("latin-1"))  # text, as the Link


class Server(ThreadingHTTPServer):
    request_queue_size = 128
    daemon_threads = True

    def handle_error(self, request, client_address):
        if not isinstance(sys.exc_info()[1], ConnectionError):  # the browser closed a socket: normal here
            super().handle_error(request, client_address)


threading.Thread(target=Server(("127.0.0.1", PORT + 1), H).serve_forever, daemon=True).start()
Server(("127.0.0.1", PORT), H).serve_forever()
