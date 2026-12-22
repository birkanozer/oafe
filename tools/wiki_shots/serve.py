"""Mock Iris for the wiki screenshots: serves app/ (argv[1]) on PORT, every /api the page reads, a WebSocket /ws
answering LX200 like Motus on a Robin E3 (tracking M42, clock and site set; settings rows and step lists from lcd_render --xcl in
argv[3], a file of `lcd_render --xcl` lines), and stars.jpg (a made-up star field) as the live view (GET /stream on PORT, an
MJPEG stream, the same frame twice a second). Stdlib only. Started by tools/wiki_shots/run.sh.

Like Iris, /ws answers LX200 in text frames and pushes the subscribed topics' API bodies in binary frames
(firmware/iris/src/core/Push.hpp; MOCK_NOPUSH=1 in the environment: no pushes, the page's HTTP polls). A served tree
with a headers.json ({path: [type, cache, etag]}, e.g. Iris's generated app_dist plus that file) is served with
Iris's headers and 304s. GET /mockstats (not counted) tells the requests and connections the mock has seen per
path and port, for a socket count, the LX200 commands it answered on /ws ("lx") and the last 300 in order ("seq"). The
mount state (topic mnt, GET /api/mount) is built from the LX200 replies (mock_lx overrides included) and pushed every
second, as Iris does. Silent commands (lx.js shapeOf "n") get no reply, as on Motus. GET /mockold?on=1 answers
like a v0.19 Motus behind a v0.20 Iris (no :XCI/:XCM/:XCR/:XHP, a 13-field :XU#); /mockold?on=0 back.
The Camera page's Frame loop (GET/POST /api/cam/frame, ?img=1) is simulated (sim_frame, frame_post), POST /api/optics
models the scalar settings, the lens rescale (Use measured), preset naming, removal and the finder layout
(optics_post); every other Camera state (no camera, a session
metering or running, guiding states) is a /mock override of /api/cam, /api/cam/session, /api/guide or /api/cam/frame.
Point: :MS# slews for 3 s (:XU# state 2), then Iris's automatic Centre runs (source goto; skipped after a solar or
typed mark); /api/objects and /api/stars answer from a small made-up list; /api/objects?raw=1 is a made-up objects.bin v2
(raw_objects, with ETag and 304; /api/catalog's objects "ver" says which), /api/stars?wide=1 a 10 deg field. Settings › Camera: POST /api/cam/darks pairs or
frames answers the new list, a POST /api/guide calibrate plays 8 s. /api/images pages a made-up card (7 nights, the
first with 8 sessions, 4 master darks; group=bench four sky tests, BENCH). The camera button (a single shot) is a POST /api/cam/session of one frame,
answered 202 as any session start; a Moon start (body "moon") shows a running Moon status, a Moon refusal is the /mock override
{"state":"failed","mode":"moon","id":"","count":50,"done":0,"error":"nomoon"} of /api/cam/session. GET /mockrun (shoot.py after every job) also puts the Frame loop and what POSTs changed back.
The Align tab's pointing model card reads the `pm` object GET /api/cam/solve carries: /mockpm?state=<name> picks its state (PM_STATES), a POST {"pm":...} acts on it.
The catalog uploads (POST /api/catalog/upload, in pieces as on Iris) are kept in memory: GET /mockupload answers {file: [bytes, sha256]}
of the finished ones, ?cut=<n> lets the nth piece from now go unanswered."""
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
        "mnt": "/api/mount", "jobs": "/api/jobs", "prm": "/api/prime",
        "mchk": "/api/mount/check"}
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
SES_ID = "M42_10s_x4_n12_20261201204512"  # the nights tree (core/Nights): x = gain, n = count, the UTC start last
SES_DIR = "OAC/NIGHTS/2026-12-01/RAWS/" + SES_ID  # its JPEG: OAC/NIGHTS/2026-12-01/STACKED/<SES_ID>.jpg
M31_DIR = "OAC/NIGHTS/2026-11-30/RAWS/M31_20s_x8_n30_20261130221004"
hist = [[round(1.2 * math.sin(i / 4.0) + 0.3 * math.cos(i * 1.7), 2), round(0.8 * math.cos(i / 5.0) - 0.2 * math.sin(i * 1.3), 2)] for i in range(60)]
API = {
    "/api/info": {"version": "0.18.0", "ip": "192.168.4.1", "mode": 2, "ssid": "OAC-Iris", "defaultPass": False, "defaultPassIgnored": False, "motusOld": False,
                  "sta": "Phone Hotspot", "staIp": "172.20.10.4", "staRssi": -61, "join": "idle"},
    "/api/wifi": {"nets": ["Phone Hotspot", "Home WiFi"], "max": 5},
    "/api/jobs": {"jobs": []},
    # one controlling phone: this page is the prime (POST /api/prime and /api/stop answer 200 ok as any other POST)
    "/api/prime": {"role": "prime", "mine": False, "has": True, "live": True, "take": 0, "stel": None},
    "/api/sd": {"present": True, "sizeMB": 30436, "freeMB": 28911, "busy": False, "check": {"state": "ok", "unstacked": 0}},
    "/api/catalog": {"card": True, "present": True, "stars": 2012584, "mag": 12.0, "bytes": 16100672, "phase": "idle",
                     "piece": 65536, "what": "stars",
                     "objects": {"present": True, "count": 14023, "bytes": 334032, "source": "OpenNGC v20260501", "sha": "",
                                 "time": 1796165112, "ver": 2}, "ids": {"present": False, "stars": 0}},
    "/api/update": {"current": "0.18.0", "latest": "v0.18.0", "internet": True, "newer": False, "quiet": True, "phase": "idle",
                    "channel": "stable", "official": True, "ahead": False},
    "/api/motus/update": {"phase": "idle", "percent": 0, "motus": {"version": "0.18.0", "board": 3001, "official": True,
                          "loader": True}, "available": "0.18.0", "card": "", "cardOfficial": False, "offer": "same",
                          "backup": "", "diff": [], "quiet": True, "internet": True, "restore": "", "restoreSet": 0,
                          "restoreSkipped": [], "irisOfficial": True, "channel": "stable"},
    "/api/motus/backups": {"files": ["motus-settings-20261201-213000.json", "motus-settings-20261115-201512.json"]},
    "/api/cam": {"ok": True, "state": "ready", "sensor": "OV5640", "width": 1280, "height": 960, "fps": 12,
                 "sizes": ["QVGA", "VGA", "SVGA", "XGA", "HD", "SXGA", "UXGA", "QXGA"], "framesize": "SXGA", "quality": 12,
                 "aec": False, "exposure": 1200, "exposureMax": 2000, "agc": False, "gain": 8, "gainMax": 8,
                 "vflip": False, "hmirror": False,
                 "ntc": {"on": True, "b": 3950, "r25": 10000, "rf": 10000, "c": 12.3}},
    "/api/cam/session": {"state": "done", "mode": "preset", "id": SES_ID, "dir": SES_DIR, "exp": 10, "gain": 4, "count": 12,
                         "done": 12, "stacked": 12, "stack": "OAC/NIGHTS/2026-12-01/STACKED/" + SES_ID + ".jpg", "fits": SES_DIR + "/" + SES_ID + ".fits",
                         "over": False, "sat": 0.0},
    # chk.have: one mark per pair, '1' a master dark is there (20x4 has none); a POST check bumps seq (sim_post) and answers it
    "/api/cam/darks": {"state": "idle", "pairs": "10x2,10x4,20x2,20x4,25x2,25x4", "frames": 30,
                       "todo": 0, "made": 0, "skipped": 0,
                       "chk": {"seq": 0, "todo": 1, "skip": 3, "secs": 600, "have": "1110"}},
    # the Sky test (m21): no test running; GET /api/images?group=bench lists BENCH (images())
    "/api/cam/bench": {"state": "idle", "test": "short", "try": 1, "pair": 0, "n": 1, "sessions": [], "end": "run"},
    "/api/cam/solve": {"state": "done", "ra": "05:35:21", "dec": "-05°23′10″", "rot": 12.4, "mirror": False, "scale": 1.431,
                       "rms": 2.1, "dRa": 1.2, "dDec": -0.8, "matched": 18, "stars": 41, "sync": "idle",
                       "polar": "done", "polarAlt": 4.2, "polarAz": -2.6, "polarRun": 1, "altDone": False, "azDone": False},
    "/api/guide": {"mountHint": "", "state": "idle", "calibrated": True, "angle": 12, "rateRa": 3.1, "rateDec": 2.9, "backlash": 120,
                   "scale": 1.43, "calScale": 1.45, "history": hist, "rms": {"ra": 0.86, "dec": 0.61, "total": 1.05},
                   "last": {"dx": 0.4, "dy": -0.3, "raMs": 120, "decMs": 0, "stars": 9},
                   "period": 4.0,  # the samples' mean spacing (s): the graph's time marks
                   "set": {"aggrRa": 0.7, "aggrDec": 0.7, "minPx": 0.2, "maxMs": 2000, "decMode": "auto", "polarFix": False,
                           "exp": 2.0, "gain": 8, "auto": True, "settle": 5, "centreGoto": True},
                   "drift": {"state": "off", "samples": 0, "windowS": 0, "rate": 0, "ha": 0, "nudges": 0, "used": 0,
                             "lastAlt": 0, "lastAz": 0}, "source": "loop", "step": 0,
                   # automatic guiding (L3): the state line's token and reason, the camera position, one calibration each
                   "auto": {"state": "nosession", "reason": ""}, "position": "eyepiece",
                   "cals": {"eyepiece": {"present": True, "date": "2026-12-01T19:02:00Z", "scale": 1.452},
                            "finder": {"present": False, "date": "", "scale": 0.0}}},
    "/api/focus": {"pos": 2500, "max": 100000, "moving": False, "target": 2500, "backlash": 20, "turnSteps": 4096,
                   "gear": 4.0, "mmTurn": 20.0, "perMm": 819.2},
    "/api/focus/auto": {"state": "done", "best": 2480, "samples": [[1500, 9.1], [1700, 7.4], [1900, 5.6], [2100, 4.2], [2300, 3.3],
                                                                   [2500, 3.0], [2700, 3.4], [2900, 4.4], [3100, 5.9], [3300, 7.6], [3500, 9.4]]},
    "/api/optics": {"name": "76/700", "tel": 700, "ap": 76, "type": "mirror", "pitch": 1.4, "lens": 3.6, "mode": "afocal", "camMode": "afocal",
                    "eyes": [[25, 52], [12.5, 52], [8, 52]], "barlows": [2, 3, 0.5],
                    "presets": [{"e": 0, "b": -1, "n": "Wide", "scale": 2.86, "fovW": 2.03, "fovH": 1.53, "mag": 28, "warn": ["pupil"], "pos": "eyepiece", "ffl": 0},
                                {"e": 1, "b": -1, "n": "", "scale": 1.43, "fovW": 1.02, "fovH": 0.76, "mag": 56, "warn": [], "pos": "eyepiece", "ffl": 0},
                                {"e": 2, "b": -1, "n": "Moon", "scale": 0.92, "fovW": 0.65, "fovH": 0.49, "mag": 87.5, "warn": [], "pos": "eyepiece", "ffl": 0},
                                {"e": 1, "b": 0, "n": "", "scale": 0.72, "fovW": 0.51, "fovH": 0.38, "mag": 112, "warn": ["circle"], "pos": "eyepiece", "ffl": 0},
                                {"e": 0, "b": -1, "n": "Finder 8x50", "scale": 7.9, "fovW": 5.6, "fovH": 4.2, "mag": 0, "warn": [], "pos": "finder", "ffl": 200}],
                    "active": 1, "busy": False, "position": "eyepiece", "opening": 1.4, "w": 2556, "h": 1920, "efl": 201.6, "scale": 1.43,
                    "fovW": 1.02, "fovH": 0.76, "fRatio": 9.21, "exitPupil": 1.36, "mag": 56, "trueField": 0.93,
                    "circlePx": 2400, "location": "off", "wbR": 0, "wbB": 0, "warn": []},
}


# Adjust > Check (m20, GET/POST /api/mount/check): /mockcheck?state=<normal|tight|nobase> picks the last run and the
# baseline; a POST {"start":n} runs 3 s per axis and ends with that state's run, {"base":true} and {"auto":x} act on it.
def check_leg(sg, seed, spot=None):
    """One leg's 32 bins as SG/2 in hex: the mean with a small ripple, a low-load reversal, a binding spot at a bin."""
    v = [sg / 2 + 2.5 * math.sin(i * 0.8 + seed) + (12 if i < 2 else 0) - (14 if spot and abs(i - spot) < 2 else 0)
         for i in range(32)]
    return "".join("%02x" % max(0, min(254, round(x))) for x in v)


CHECK_UTC = 1796155200  # 2026-12-01 20:00 UTC, the shots' evening


def check_run(sg, v, tension, spots=((), ()), bal=(0, 0), bins=(None, None), utc=CHECK_UTC, pos=(0, 0)):
    return {"utc": utc, "kind": "manual", "ok": True, "why": "", "sg": sg, "v": v, "bal": list(bal), "pos": list(pos),
            "fpd": [110.1, 125.0], "tension": tension, "spots": [list(x) for x in spots], "slack": [3, 3, 5, 5], "blMs": 420,
            "tempC": 4, # The - leg runs back over the same place: its bin is mirrored.
            "prof": [check_leg(sg[i], i, bins[i // 2] and (31 - bins[i // 2] if i % 2 else bins[i // 2])) for i in range(4)]}


CHECK_BASE = {"utc": CHECK_UTC - 7 * 86400, "sg": [122.0, 118.0, 71.0, 69.0], "blMs": 400,
              "prof": [check_leg(x, i) for i, x in enumerate([122, 118, 71, 69])]}
CHECK_STATES = {
    "normal": {"base": CHECK_BASE, "last": check_run([119.0, 116.5, 70.0, 68.5], [1, 1], ["ok", "ok"])},
    "tight": {"base": CHECK_BASE, "last": check_run([84.0, 81.5, 68.0, 70.0], [2, 1], ["tight", "ok"], ([1.4], []),
                                                    bins=(19, None))},
    # Away from home in the balance pose: Motus gives "profile only" and judges the balance, never "no baseline" there.
    "nobase": {"base": None, "last": check_run([121.0, 117.0, 92.0, 56.0], [6, 6], ["none", "none"], bal=(1, 3), pos=(90, 40))},
}


def check_body(name):
    c = CHECK_STATES[name]
    older = [dict(c["last"], utc=c["last"]["utc"] - k * 86400, kind=kind) for k, kind in ((1, "align"), (2, "lcd"))]
    for r in older:
        del r["prof"]
    return {"motus": True, "state": "idle", "axis": "", "auto": False, "last": c["last"], "base": c["base"],
            "runs": [{k: v for k, v in c["last"].items() if k != "prof"}] + older}


CHECK = {"name": "normal", "body": check_body("normal"), "t0": 0.0}


def check_reset(name="normal"):
    CHECK.update(name=name, body=check_body(name), t0=0.0)


def sim_check():
    b, el = CHECK["body"], time.time() - CHECK["t0"]
    if CHECK["t0"] and el < 6:
        return dict(b, state="run", axis="ra" if el < 3 else "dec")
    if CHECK["t0"]:
        CHECK["t0"] = 0.0
        b["last"] = dict(CHECK_STATES[CHECK["name"]]["last"], utc=int(utcnow().timestamp()))
        b["runs"] = [{k: v for k, v in b["last"].items() if k != "prof"}] + b["runs"][:13]
    return b


def check_post(body):
    b = CHECK["body"]
    if body.get("start"):
        CHECK["t0"] = time.time()
    elif body.get("base"):
        b["base"] = {k: b["last"][k] for k in ("utc", "sg", "blMs", "prof")}
    elif "auto" in body:
        b["auto"] = bool(body["auto"])


STATE = {"overrides": {}}  # /mock?api=/api/x&json=... replaces one reply (a shot of another state)
INITIAL = json.loads(json.dumps(API))  # what a job's POSTs may change (optics, guide, cam, darks): back after each job

# The Align page's automatic run, played out in time (a POST starts it; GET and the pushes show where it is):
# autofocus (POST /api/focus/auto), Iris's alignment job (POST /api/cam/solve {"align":true}), a plain solve and a
# Sync. /mockrun?fail=<step>&error=<token> makes the next run fail at that step ("af", or an Iris step: first, moving,
# second, correcting, refresh, homing, decturn, homesolve, return); /mockrun?speed=<x> plays it x times faster;
# /mockrun clears both. A STOP (POST {"stop":true}) ends a run "stopped" where it is; an :XU# override with state 0
# (the LCD's STOP: tracking off) ends it "trackoff" at its next move, as Iris's gate does.
SIM = {"solve": None, "af": None, "fail": {}, "speed": 1.0}
# The pointing model (m25, pm of GET /api/cam/solve): /mockpm?state=<fit|side1|side2|collect|nofit|cap|offstate|offbusy|stillon|loading> picks
# the body (default fit); a POST {"pm":"off"|"on"|"clear"} acts on it. The last POST's action is PM["last"] (GET /mockpm).
PM_FIT = {"on": True, "state": "fit", "why": None, "pos": "eyepiece", "points": 14, "used": 13, "sides": 3, "group": "C",
          "terms": [212, -318, 640, 95, -410, 220], "rms0": 18.4, "rms1": 0.9, "epoch": 3}
PM_NOFIT = {"on": False, "state": "nofit", "why": "worse", "pos": "eyepiece", "points": 6, "used": 5, "sides": 1, "group": None,
            "terms": None, "rms0": None, "rms1": None, "epoch": 3}
PM_STATES = {"fit": PM_FIT, "side1": dict(PM_FIT, group="B", sides=1), "side2": dict(PM_FIT, group="A", sides=2, pos="finder"),
             "loading": dict(PM_FIT, on=False), "nofit": PM_NOFIT, "cap": dict(PM_NOFIT, why="cap"),
             "collect": dict(PM_NOFIT, state="collect", why="few", points=2, used=2, sides=0),
             "offstate": dict(PM_FIT, on=False, state="off"),
             "offbusy": dict(PM_FIT, on=True, state="off"), "stillon": dict(PM_NOFIT, on=True, why="cap")}
PM = {"body": dict(PM_FIT), "last": None}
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
                # As Iris's gate before each of its moves: tracking off (an LCD STOP, /mocklx :XU# state 0) ends it.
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


# The Camera page's Frame loop (L4, GET/POST /api/cam/frame): a POST start runs it (a new frame every exposure, at
# least 1 s), Centre on target plays two rounds (8 s), a nudge succeeds.
# The page renews it with ?run= (not checked here). /mock?api=/api/cam/frame&json=... replaces the whole status.
HIST = [min(1000, int(1000 * math.exp(-((i - 9) / 3.0) ** 2) + 40 * math.exp(-i / 20.0))) for i in range(64)]
FRAME = {"loop": "off", "run": 0, "t0": 0.0, "exp": 2.0, "gain": 8, "keep": True, "centre": None, "seq": 0,
         "slew": 0.0, "arrived": True, "mark": ""}
CENTRE = [(1.5, "exposing", 1, None), (2.5, "solving", 1, None), (4.0, "moving", 1, 4.9), (5.0, "settling", 1, 4.9),
          (6.5, "exposing", 2, 4.9), (7.5, "solving", 2, 4.9)]


def sim_frame():
    with SIM_LOCK:
        now, fr = time.time(), FRAME
        if now - fr["slew"] >= 3 and not fr["arrived"]:  # a GoTo ended: Iris's automatic Centre (skipped after a solar or typed mark)
            fr["arrived"] = True
            fr["seq"] += 1
            fr["centre"] = {"t": now + 1, "run": 0, "source": "goto", "skip": fr["mark"] if fr["mark"] in ("solar", "typed") else ""}
            fr["mark"] = ""
        on = fr["loop"] == "running"
        n = int((now - fr["t0"]) / max(fr["exp"], 1.0)) + 1 if on else 0
        b = {"loop": fr["loop"], "run": fr["run"], "frame": n, "exp": fr["exp"], "gain": fr["gain"], "w": 639, "h": 480,
             "preview": "ok", "keep": {"on": fr["keep"], "state": "on" if on and fr["keep"] else "off", "reason": ""},
             "nudge": {"error": ""},
             "centre": {"state": "idle", "source": "page", "round": 0, "rounds": 3, "seq": fr["seq"], "off": 0, "pa": 0, "rot": 0}}
        if on:  # the brightest star of stars.jpg on the 639x480 preview (the finder's Guide view boxes it)
            b.update(black=19.5, white=96.0, hist=HIST, star={"x": 209.4, "y": 89.5, "snr": 23.4})
        c = fr["centre"]
        if c:
            el = now - c["t"]
            st = next((x for x in CENTRE if el < x[0]), None)
            b["centre"]["source"] = c.get("source", "page")
            if c.get("skip"):
                b["centre"].update(state="skipped", error=c["skip"])
            elif el < 0:
                b["centre"].update(state="idle")
            elif st:
                b["centre"].update(state=st[1], round=st[2], run=c["run"], **({"off": st[3]} if st[3] else {}))
            else:
                b["centre"].update(state="done", round=2, off=0.6, pa=212, rot=12.4)
                if on:  # the target's distance on every frame, carried from that solve
                    b["dist"] = 0.6
        return b


def frame_post(body):
    """POST /api/cam/frame: (status, reply)."""
    with SIM_LOCK:
        fr = FRAME
        if body.get("start"):
            if fr["loop"] != "running":
                fr.update(loop="running", run=fr["run"] + 1, t0=time.time())
            fr.update({k: body[k] for k in ("exp", "gain", "keep") if k in body})
            return 202, {"ok": True, "run": fr["run"]}
        if body.get("stop"):
            fr["loop"] = "off"
            return 200, {"ok": True}
        if "keep" in body:
            fr["keep"] = bool(body["keep"])
            return 200, {"ok": True}
        if "nudge" in body:
            return 202, {"ok": True}
        if body.get("centre") is True:
            fr["seq"] += 1
            fr["centre"] = {"t": time.time(), "run": fr["seq"]}
            return 202, {"ok": True, "run": fr["seq"]}
        if body.get("centre") is False:
            fr["centre"] = None
            return 200, {"ok": True}
        if body.get("mark") in ("object", "solar", "typed"):
            fr["mark"] = body["mark"]
            return 200, {"ok": True}
        return 400, {"ok": False, "error": "invalid"}


def optics_post(body):
    """POST /api/optics -> (status, reply): {"preset": i} switches the active preset (and the camera position);
    {"posPreset": i, "pos", "ffl"} marks one as the finder or back; name/tel/ap/pitch/wbR/wbB/location/mode are stored (the derived
    numbers stay); "lens" or "measured" rescales every scale and field; namePreset, delPreset (409 inuse for the active
    one) and clear. Adding eyepieces, Barlows and presets is not modelled (the state comes back unchanged)."""
    o = STATE["overrides"].get("/api/optics") or API["/api/optics"]
    k = body.get("posPreset")
    if isinstance(k, int) and 0 <= k < len(o["presets"]) and body.get("pos") in ("eyepiece", "finder"):
        o["presets"][k].update(pos=body["pos"], ffl=body.get("ffl", 0) if body["pos"] == "finder" else 0)
        if k == o["active"]:
            o["position"] = API["/api/guide"]["position"] = body["pos"]
    for key in ("name", "tel", "ap", "type", "pitch", "wbR", "wbB", "location"):  # stored as sent; the derived numbers are not recomputed
        if key in body:
            o[key] = body[key]
    if body.get("mode") in ("afocal", "prime"):
        o["mode"] = o["camMode"] = body["mode"]
    # A lens change rescales every scale and field by old/new (what a plate solve's Use measured sends as "measured").
    new = body.get("lens") or (o["lens"] * o["scale"] / body["measured"] if body.get("measured") else None)
    if new and new > 0 and new != o["lens"]:
        f = o["lens"] / new
        o["lens"] = round(new, 3)
        for x in [o] + o["presets"]:
            x.update(scale=round(x["scale"] * f, 3), fovW=round(x["fovW"] * f, 3), fovH=round(x["fovH"] * f, 3))
    k = body.get("namePreset")
    if isinstance(k, int) and 0 <= k < len(o["presets"]):
        o["presets"][k]["n"] = body.get("pname", "")
    k = body.get("delPreset")
    if isinstance(k, int) and 0 <= k < len(o["presets"]):
        if k == o["active"]:
            return 409, {"ok": False, "error": "inuse"}
        del o["presets"][k]
        o["active"] -= k < o["active"]
    if body.get("clear"):
        o.update(eyes=[], barlows=[], presets=[], active=-1)
    i = body.get("preset")
    if isinstance(i, int) and 0 <= i < len(o["presets"]):
        p = o["presets"][i]
        o.update(active=i, position=p["pos"], scale=p["scale"], fovW=p["fovW"], fovH=p["fovH"])
        API["/api/guide"]["position"] = p["pos"]
    return 200, o


def sim_post(path, body):
    with SIM_LOCK:
        if path == "/api/cam/solve" and "pm" in body:
            b, PM["last"] = PM["body"], body["pm"]
            if body["pm"] == "off":
                b.update(on=False, state="off")
            elif body["pm"] == "on":
                b.update(PM_FIT, on=True)
            elif body["pm"] == "clear":
                PM["body"] = dict(PM_STATES["collect"], points=0, used=0)
            return
        if path == "/api/cam/darks" and body.get("check"):
            API["/api/cam/darks"]["chk"]["seq"] += 1  # the card was read: the page's darkCheck sees a new seq
            d = API["/api/cam/darks"]
            d["chk"]["have"] = "".join("0" if p == "20x4" else "1" for p in d["pairs"].split(","))
            return
        if path == "/api/guide" and body.get("calibrate"):
            CAL["t"] = time.time()
            return
        if path == "/api/cam/session" and body.get("moon"):  # a Moon start: running at 37 of its frames, one skipped, 4.55 ms
            n = body.get("count", 50)
            STATE["overrides"][path] = {"state": "exposing" if n > 1 else "saving", "mode": "moon", "id": "MOON_0.00455s_x1_n%d_20261201213000" % n,
                                        "exp": 0.00455, "gain": 1, "count": n, "done": min(37, n - 1), "skipped": 1, "over": False, "sat": 0.0}
            return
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


CAL = {"t": 0.0}  # a POST /api/guide calibrate: 8 s of steps, then the position's calibration is dated now


def reset_sim():
    """/mockrun (shoot.py after every job): the Frame loop, a calibration and what POSTs changed back as at the start,
    so one job's state does not show in the next one's shot."""
    FRAME.update(loop="off", t0=0.0, exp=2.0, gain=8, keep=True, centre=None, slew=0.0, arrived=True, mark="")
    CAL["t"] = 0.0
    PM.update(body=dict(PM_FIT), last=None)
    check_reset()
    STATE["overrides"].pop("/api/cam/session", None)  # a Moon start's status (sim_post)
    for k in ("/api/optics", "/api/guide", "/api/cam", "/api/cam/darks"):
        API[k] = json.loads(json.dumps(INITIAL[k]))


def sim_guide():
    g = API["/api/guide"]
    el = time.time() - CAL["t"]
    if CAL["t"] and el < 8:
        return dict(g, state="calibrating", step=int(el / 1.3) + 1)
    if CAL["t"]:
        CAL["t"] = 0.0
        g["cals"][g["position"]] = {"present": True, "date": utcnow().strftime("%Y-%m-%dT%H:%M:%SZ"), "scale": 1.43}
    return g


def api_body(api):
    """A GET /api reply: an override first, then a simulated run, then the static one."""
    if api in STATE["overrides"]:
        return STATE["overrides"][api]
    if api == "/api/guide":
        return sim_guide()
    if api == "/api/mount/check":
        return sim_check()
    live = sim_solve() if api == "/api/cam/solve" else sim_af() if api == "/api/focus/auto" else \
        sim_frame() if api == "/api/cam/frame" else None
    body = live if live is not None else API.get(api, {})
    return dict(body, pm=PM["body"]) if api == "/api/cam/solve" else body


# The shots show 2026-12-01 23:00 at the site (UTC+3): M42 well up, dark sky. The page gets the same offset (/fake).
def utcnow():
    return datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)


OFFSET = datetime.datetime(2026, 12, 1, 20, 0, 0) - utcnow()


def temps():
    """GET /api/temps (m31): 360 one-minute slots of the 6 h ending at the current minute, the chip 40-55 C, the camera 5-15 C
    with a short gap, and a power-off hour (null in both)."""
    n = 360
    chip = [None if 100 <= i < 160 else round(47 + 6 * math.sin(i / 43) + 1.5 * math.sin(i / 6), 1) for i in range(n)]
    cam = [None if 100 <= i < 160 or 183 <= i < 223 else round(10 + 5 * math.sin(i / 117) - 3 * i / n, 1) for i in range(n)]
    now = int((utcnow() + OFFSET).replace(tzinfo=datetime.timezone.utc).timestamp()) // 60 * 60 + 60
    return {"step": 60, "now": now, "chip": chip, "cam": cam}


LXO = {}  # /mocklx?cmd=...&reply=... replaces one LX200 reply
OLD = {"on": False}  # /mockold: a v0.19 Motus
SILENT = re.compile(r"^:(Q|M[ewns]#|MA[LZ]|R[SMCG]#|h[FP]#|F[1-4+\-QFS]#|XS)")  # app/lx.js shapeOf "n"
XCI = {0: "1,2|5,30,120,600,3600,36000", 1: "1,2|5,30,120,600,3600,36000", 2: "1,2|1,10,60,600,3600,7200",
       3: "1,2|100,500,1000,2000,5000", 4: "1,2|1,10,60,600,3600,7200"}


def bench_item(night, hhmm, test="short", exp=10, gain=2, campos="eyepiece", end="ok", optics="25 mm", **res):
    """One sky test run as GET /api/images?group=bench lists it (core/Files benchJson)."""
    r = None
    if res:
        r = {"stars": 61, "fwhm": 6.8, "fwhmpx": 4.7, "bg": 14.2, "noise": 2.1, "snr": 24.5, "lim": 0.42, "limmag": 12.1,
             "sqm": 19.6, "limz": 12.24, "sqmz": 19.74, "am": 1.54}
        r.update({k: v for k, v in res.items() if k != "result"})
    pair = {(10, 2): 1, (10, 4): 2, (20, 2): 3, (20, 4): 4, (25, 2): 5, (25, 4): 6}[(exp, gain)] if test == "long" else 1
    return {"night": night, "id": "BENCH-NPS1_%ds_x%d_n10_%s%s00" % (exp, gain, night.replace("-", ""), hhmm),
            "bench": {"test": test, "try": 1, "pair": pair, "n": 6 if test == "long" else 1, "loc": "lat", "campos": campos,
                      "end": end}, "stack": True, "result": r, "unmeasured": r is None and end in ("ok", "tracking"),
            "optics": optics}


# Newest first: a short test, an earlier one with the same optics, a long test's run at the finder with no magnitude,
# a short one whose tracking stopped
BENCH = [bench_item("2026-12-01", "2130", result=1), bench_item("2026-11-29", "2205", result=1, limz=11.92, fwhm=7.4, stars=48),
         bench_item("2026-11-28", "2240", "long", 20, 4, "finder", optics="Finder", result=1, limmag=None, limz=None, fwhm=21.5),
         bench_item("2026-11-26", "2310", end="tracking", result=1, limz=11.4, stars=30)]


def images(q):
    """GET /api/images (L1's shapes): nights pages, one group's page, master darks, the dark runs (OAC/DARKS/RUNS)."""
    n_ses = lambda k: 8 if k == 0 else 1 + k % 2
    nights = ["2026-12-01"] + ["2026-11-%02d" % (31 - k) for k in range(1, 7)]
    tg = [("M42", 10, 4, 12), ("M31", 20, 8, 30), ("M45", 30, 2, 20), ("NGC2024", 20, 4, 20), ("M1", 15, 2, 20)]

    def run(k, i, dark=False):
        t, e, g, c = tg[(k + i) % len(tg)]
        hh = "%02d%02d00" % (23 - i % 4, 50 - 5 * i)
        auto = not dark and (k, i) == (0, 3)  # one Auto session on the newest night
        stamp = nights[k].replace("-", "") + hh
        name = "%s_%s%ss_x%d_n%d_%s" % ("DARK" if dark else t, "auto" if auto else "", e, g, c, stamp)
        r = {"name": name, "date": nights[k].replace("-", "") + "-" + hh, "target": "" if dark else t, "exp": e, "gain": g,
             "count": c, "stack": not dark, "fits": not dark, "raws": True, "txt": True, "running": False}
        if auto:
            r["auto"] = True
        if dark:  # its JPEG in its folder, its master in OAC/DARKS (not for the 20 s x8 run: Stack again makes it)
            r.update(stack=True, master=g != 8)
        return r

    def group(k, g):
        if g == "sessions":
            return [run(k, i) for i in range(n_ses(k))]
        return []  # a night's DARKRUNS: an older Iris's only
    off, lim = int(q.get("offset", 0)), int(q.get("limit", 0) or 0)
    if q.get("group") == "darkruns" and "night" not in q:
        rs = [run(0, i, True) for i in range(2)] + [run(2, 0, True)]
        return {"group": "darkruns", "total": len(rs), "offset": off, "items": rs[off:off + (lim or 5)]}
    if q.get("group") == "bench":
        return {"group": "bench", "total": len(BENCH), "offset": off, "items": BENCH[off:off + (lim or 5)]}
    if q.get("group") == "darks":
        ds = [{"name": "%ds_x%d_b2ispB_notemp.fits" % (e, g), "size": 4853760, "time": 1796165112} for e, g in ((10, 2), (10, 4), (20, 2))]
        ds += [{"name": "30s_x4_b2ispB_t%s.fits" % k, "size": 4853760, "time": 1796165112} for k in ("5", "-5")]  # temperature-step masters
        ds.append({"name": "10s_x1.fits", "size": 19622400, "time": 1790000000})  # an old full-resolution master: labelled "old"
        return {"group": "darks", "total": len(ds), "offset": off, "items": ds[off:off + (lim or 6)]}
    if "night" in q:
        items = group(nights.index(q["night"]), q["group"])
        return {"night": q["night"], "group": q["group"], "total": len(items), "offset": off, "items": items[off:off + (lim or 5)]}
    per = int(q.get("per", 5))
    out = []
    for k in range(off, min(len(nights), off + (lim or 3))):
        e = {"night": nights[k]}
        for g in ("sessions", "darkruns"):
            items = group(k, g)
            e[g] = {"total": len(items), "items": items[:per]}
        out.append(e)
    return {"total": len(nights), "offset": off, "nights": out}


OBJECTS = [{"id": "NGC 2024", "type": "HII", "ra": 85.42083, "dec": -1.85, "mag": 2.0, "size": 30.0, "names": ["Flame Nebula"]},
           {"id": "B 33", "type": "DrkN", "ra": 85.24583, "dec": -2.45833, "size": 6.0, "names": ["Horsehead Nebula"]},
           {"id": "NGC 1976", "m": 42, "type": "Cl+N", "ra": 83.81867, "dec": -5.38967, "mag": 4.0, "size": 90.0,
            "names": ["Great Orion Nebula", "Orion Nebula"]},
           {"id": "NGC 869", "type": "OCl", "ra": 34.74167, "dec": 57.13333, "mag": 3.7, "size": 18.0, "names": ["Double Cluster"]},
           {"id": "NGC 7000", "type": "HII", "ra": 314.75, "dec": 44.53333, "mag": 4.0, "size": 120.0, "names": ["North America Nebula"]}]


# objects.bin v2 (firmware/iris/src/core/Objects.hpp) for ?raw=1: the search list above plus made-up records around the
# evening sky (approximate positions and sizes), one too faint for any rig and one without a surface brightness.
RAW_TYPES = ["Other", "*", "**", "*Ass", "OCl", "GCl", "Cl+N", "G", "GPair", "GTrpl", "GGroup", "PN", "HII", "DrkN", "EmN",
             "Neb", "RfN", "SNR", "Nova", "NonEx", "Dup"]
RAW_EXTRA = [  # id, m, type, ra, dec (deg), mag, major, minor (arcmin), SB (None: none), names
    ("NGC 224", 31, "G", 10.6847, 41.2690, 3.4, 190.0, 60.0, 22.3, ["Andromeda Galaxy"]),
    ("NGC 598", 33, "G", 23.4621, 30.6599, 5.7, 70.0, 42.0, 23.0, ["Triangulum Galaxy"]),
    ("NGC 1952", 1, "SNR", 83.6331, 22.0145, 8.4, 6.0, 4.0, 21.0, ["Crab Nebula"]),
    ("NGC 6720", 57, "PN", 283.3962, 33.0291, 8.8, 1.4, 1.0, 17.8, ["Ring Nebula"]),
    ("NGC 6853", 27, "PN", 299.9016, 22.7212, 7.4, 8.0, 5.7, 20.4, ["Dumbbell Nebula"]),
    ("NGC 6205", 13, "GCl", 250.4235, 36.4613, 5.8, 20.0, 20.0, None, ["Hercules Cluster"]),
    ("NGC 3031", 81, "G", 148.8882, 69.0653, 6.9, 26.9, 14.1, 22.0, ["Bode's Galaxy"]),
    ("NGC 1982", 43, "HII", 83.8900, -5.2700, 9.0, 20.0, 15.0, 19.8, ["De Mairan's Nebula"]),
    ("NGC 1981", 0, "OCl", 83.7875, -4.4317, 4.2, 25.0, 25.0, None, []),
    ("NGC 1977", 0, "RfN", 83.8500, -4.8333, 7.0, 20.0, 10.0, 22.5, ["Running Man Nebula"]),
    ("NGC 9999", 0, "G", 84.5000, -5.5000, 17.5, 0.6, 0.3, 25.5, []),
]


def raw_objects(ver):
    """GET /api/objects?raw=1: objects.bin (v1 or v2) of the search list and RAW_EXTRA."""
    nomag = 32767
    rows = [(o["id"], o.get("m", 0), o["type"], o["ra"], o["dec"], o.get("mag"), o.get("size"), None, None, o["names"])
            for o in OBJECTS] + RAW_EXTRA
    recs = []
    for ident, m, typ, ra, dec, mag, maj, mn, sb, names in rows:
        head = struct.pack("<IihH", round(ra * 24000), round(dec * 36000), nomag if mag is None else round(mag * 100),
                           round((maj or 0) * 10))
        if ver == 2:
            head += struct.pack("<Hh", round((mn or 0) * 10), nomag if sb is None else round(sb * 100))
        body = head + bytes([RAW_TYPES.index(typ), m]) + ident.encode() + b"\0" + ",".join(names).encode()
        recs.append(bytes([len(body) + 1]) + body)
    body = b"".join(recs)
    return struct.pack("<8sIII20s", b"OACNOBJ1", ver, len(recs), 40 + len(body), b"OpenNGC mock") + body


def objects(q):
    """GET /api/objects?q= (TL's shape) from a small made-up list."""
    from urllib.parse import unquote_plus
    s = unquote_plus(q.get("q", "")).lower().replace(" ", "")
    hits = [o for o in OBJECTS if s in o["id"].lower().replace(" ", "") or any(s in n.lower().replace(" ", "") for n in o["names"])
            or ("m" in o and s == "m%d" % o["m"])]
    return {"ok": True, "total": len(hits), "results": hits}


def stars(q):
    """GET /api/stars (TL's shape): a made-up field around ra/dec, a few named, some with Tycho IDs, at most 300."""
    ra, dec, r = float(q.get("ra", 0)), float(q.get("dec", 0)), min(float(q.get("r", 1)), 10 if q.get("wide") == "1" else 1.3)
    seed = int(ra * 1000 + dec * 7919) & 0x7fffffff or 5
    out = []
    for i in range(160):
        seed = seed * 16807 % 2147483647
        a = seed / 2147483647
        seed = seed * 16807 % 2147483647
        b = seed / 2147483647
        seed = seed * 16807 % 2147483647
        m = 4 + 7 * (seed / 2147483647) ** 0.4
        s = {"ra": round(ra + (a * 2 - 1) * r / max(0.2, math.cos(math.radians(dec))), 4), "dec": round(dec + (b * 2 - 1) * r, 4),
             "mag": round(m, 2)}
        if i % 3:
            s["tyc"] = "%d-%d-1" % (4766 + i, 100 + i * 7)
        if i == 0:
            s.update(mag=1.7, name="Alnilam")
        out.append(s)
    return {"ok": True, "ra": ra, "dec": dec, "r": r, "ids": True, "count": len(out), "stars": out}


def mount():
    """GET /api/mount, push mnt: Iris's own :XU#, :GR#, :GD# replies without their '#' and the age of the :XU#."""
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
    if cmd == ":MS#":
        with SIM_LOCK:
            FRAME.update(slew=time.time(), arrived=False)  # 3 s of Slewing, then the automatic Centre (sim_frame)
        return "0"
    if cmd == ":XU#":
        st = "2" if time.time() - FRAME["slew"] < 3 else "1"
        return st + ",1,1,1,0,0,0,00000,11111,1,20117,-19408,0,0,11111,1,0#"  # v0.20: unsaved, refusals, home, site, lock (ready)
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


ZENITH = {"at": 0.0}  # the mock Measure sky run's start (POST /api/sky/zenith)


def zenith_state():
    """goto, expose, measure, return, then done with a value: 3 s each (steps only for the shots)."""
    k = int((time.time() - ZENITH["at"]) // 3) if ZENITH["at"] else 99
    if k < 4:
        return {"state": ("goto", "expose", "measure", "return")[k], "sky": None}
    return {"state": "done" if ZENITH["at"] else "idle", "sky": {"sqm": 20.41, "zp": 18.3, "n": 14, "alt": 86, "flags": "floor"} if ZENITH["at"] else None}


UP = {"file": "", "buf": bytearray(), "done": {}, "cut": 0}


def upload(q, raw):
    """One piece: (status, reply), or None to drop the connection. The offset rule is Iris's (core/Catalog pieceVerdict)."""
    with SIM_LOCK:
        name, off, total = q.get("file", "stars"), int(q["offset"]), int(q["total"])
        if off == 0:
            UP.update(file=name, buf=bytearray())
        if UP["file"] != name or off != len(UP["buf"]):
            return 409, {"ok": False, "error": "offset"}
        UP["cut"] -= 1
        if UP["cut"] == 0:
            UP["file"] = ""  # Iris drops the whole upload too
            return None
        UP["buf"] += raw
        if len(UP["buf"]) < total:
            return 200, {"ok": True, "got": len(UP["buf"])}
        UP["done"][name] = [total, hashlib.sha256(UP["buf"]).hexdigest()]
        UP["file"] = ""
        return 200, {"ok": True, "done": True}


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
        if path == "/stream":
            return self.mjpeg()
        if path == "/ws":
            try:
                return self.ws()
            except OSError:  # the page navigated away
                return
        if path == "/api/cam/file" and ".txt" in query.lower():  # a session text: only its sky line matters to the page
            sky = ("sky: sqm=20.41 zp=18.32 n=14 rms=0.12 alt=43 altb=40 flags= meth=oac-sky 1\n",
                   "sky: sqm=19.12 zp=18.30 n=11 rms=0.15 altb=30 flags=moon meth=oac-sky 1\n",
                   "sky: zp=18.31 n=12 flags= err=nodark meth=oac-sky 1\n")[sum(query.encode()) % 3]
            return self.send(200, ("mode=session\n" + sky).encode(), "text/plain")
        if path == "/api/cam/file" and ".fits" in query.lower():
            return self.send(200, FITS, "application/fits")
        if path == "/api/cam/file":
            return self.send(200, STARS, "image/jpeg")
        if path == "/api/cam/frame" and "img=" in query:  # the Frame loop's preview: 204 before the first frame
            if FRAME["loop"] != "running" and path not in STATE["overrides"]:
                self.send_response(204)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            return self.send(200, STARS, "image/jpeg")
        if path == "/fake":
            return self.send(200, str(int(OFFSET.total_seconds() * 1000)).encode(), "text/plain")
        if path == "/mockpm":  # ?state=<name> sets the body; without it, the last POST's action
            q = dict(p.split("=", 1) for p in query.split("&") if "=" in p)
            if "state" in q:
                PM.update(body=dict(PM_STATES[q["state"]]), last=None)
            return self.send(200, json.dumps({"last": PM["last"], "pm": PM["body"]}).encode(), "application/json")
        if path == "/mockcheck":  # ?state=<CHECK_STATES name>
            check_reset(dict(p.split("=", 1) for p in query.split("&") if "=" in p).get("state", "normal"))
            return self.send(200, b"ok", "text/plain")
        if path == "/mockupload":
            if "cut=" in query:
                UP["cut"] = int(query.split("cut=")[1])
            return self.send(200, json.dumps(UP["done"]).encode(), "application/json")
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
                reset_sim()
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
            if d == "OAC/NIGHTS":
                es = [{"name": n, "dir": True, "size": 0, "time": 0} for n in ("2026-12-01", "2026-11-30")]
            elif d.count("/") == 2 and d.startswith("OAC/NIGHTS/"):
                es = [{"name": g, "dir": True, "size": 0, "time": 0} for g in ("STACKED", "RAWS")]
            elif d.endswith("/RAWS"):
                es = [{"name": r.rsplit("/", 1)[1], "dir": True, "size": 0, "time": 0} for r in (SES_DIR, M31_DIR)
                      if r.startswith(d + "/")]
            elif "/RAWS/" in d:
                base = d.rsplit("/", 1)[1]
                es = [{"name": base + ".txt", "dir": False, "size": 6120, "time": 1796165112}] + [
                    {"name": "%s_%03d.fits" % (base, k), "dir": False, "size": 9826560, "time": 1796165112 + 25 * k}
                    for k in range(12, 0, -1)]
            else:
                es = [{"name": "2045%02d_SHOT.jpg" % k, "dir": False, "size": 912384 + 1000 * k, "time": 1796164000 + 60 * k}
                      for k in range(8, 0, -1)]
            return self.send(200, json.dumps({"dir": d, "entries": es, "more": False}).encode(), "application/json")
        if path == "/api/objects" and "raw=1" in query.split("&"):  # the whole catalog, cached by its ETag as Iris does
            cat = STATE["overrides"].get("/api/catalog") or API["/api/catalog"]
            body = raw_objects(1 if cat["objects"].get("ver") == 1 else 2)
            tag = '"%s"' % hashlib.sha256(body).hexdigest()
            if self.headers.get("If-None-Match") == tag:
                self.send_response(304)
                self.send_header("ETag", tag)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Cache-Control", "no-cache")
            self.send_header("ETag", tag)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if path in ("/api/images", "/api/objects", "/api/stars") and path not in STATE["overrides"]:
            q = dict(p.split("=", 1) for p in query.split("&") if "=" in p)
            body = images(q) if path == "/api/images" else objects(q) if path == "/api/objects" else stars(q)
            return self.send(200, json.dumps(body).encode(), "application/json")
        if path == "/api/mount" and path not in STATE["overrides"]:
            return self.send(200, json.dumps(mount()).encode(), "application/json")
        if path == "/api/temps" and path not in STATE["overrides"]:
            return self.send(200, json.dumps(temps()).encode(), "application/json")
        if path == "/api/sky/zenith":  # Measure sky (m27): a run POSTed earlier walks its steps by the clock, then ends
            return self.send(200, json.dumps(zenith_state()).encode(), "application/json")
        if path.startswith("/api/"):
            return self.send(200, json.dumps(api_body(path)).encode(), "application/json")
        f = APP / ("index.html" if path == "/" else path.lstrip("/"))
        if not f.is_file() or APP not in f.resolve().parents:
            return self.send(404, b"not found", "text/plain")
        h = HEADERS.get("/index.html" if path == "/" else path)
        if h:  # Iris's headers: its type, Cache-Control, ETag and 304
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
        self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=oacframe")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            while True:
                self.wfile.write(b"--oacframe\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n" % len(STARS))
                self.wfile.write(STARS + b"\r\n")
                self.wfile.flush()
                time.sleep(0.5)
        except OSError:  # the page closed the stream
            self.close_connection = True

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n)
        path, _, query = self.path.partition("?")
        if path == "/api/catalog/upload":
            r = upload(dict(p.split("=", 1) for p in query.split("&")), raw)
            if r is None:
                self.close_connection = True
                return
            return self.send(r[0], json.dumps(r[1]).encode(), "application/json")
        if path == "/api/sky/zenith":
            ZENITH["at"] = time.time()
            return self.send(202, b'{"ok":true,"run":1}', "application/json")
        if path in ("/api/cam/frame", "/api/optics"):
            try:
                body = json.loads(raw or b"{}")
            except ValueError:
                body = {}
            code, reply = frame_post(body) if path == "/api/cam/frame" else optics_post(body)
            return self.send(code, json.dumps(reply).encode(), "application/json")
        try:
            body = json.loads(raw or b"{}")
        except ValueError:  # not JSON (an upload)
            body = {}
        sim_post(path, body)
        if path == "/api/mount/check":
            check_post(body)
            return self.send(200, b'{"ok":true}', "application/json")
        d = API["/api/cam/darks"]
        if path == "/api/cam/darks" and ("pairs" in body or "frames" in body):  # a list change: 200 with the new state
            d["pairs"] = re.sub(r"\s+", "", body.get("pairs", d["pairs"])) or "10x2,10x4,20x2,20x4,25x2,25x4"
            d["frames"] = int(body.get("frames", d["frames"]))
            d["chk"]["have"] = ""
            return self.send(200, json.dumps(d).encode(), "application/json")
        if path == "/api/guide" and body.get("calibrate"):
            return self.send(202, b'{"ok":true}', "application/json")
        # the job routes answer 202 Accepted, as on Iris (solve.js, cam.js check it); settings and stops 200
        accepted = self.path.split("?")[0] in ("/api/cam/solve", "/api/cam/session", "/api/cam/darks", "/api/focus/auto", "/api/files",
                                                "/api/cam/bench")
        if b'"stop"' in raw:  # a stop answers 200 on Iris
            accepted = False
        if path == "/api/cam/darks" and body.get("check"):  # its own seq: the page reads its answer back by it (?chk=)
            return self.send(202, json.dumps({"ok": True, "seq": d["chk"]["seq"]}).encode(), "application/json")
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

        def pusher():  # as Iris: every second, each subscribed topic that changed or went 10 s unsent, one frame each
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
                    frame(1, reply.encode("latin-1"))  # text, as Iris


class Server(ThreadingHTTPServer):
    request_queue_size = 128
    daemon_threads = True

    def handle_error(self, request, client_address):
        if not isinstance(sys.exc_info()[1], ConnectionError):  # the browser closed a socket: normal here
            super().handle_error(request, client_address)


Server(("127.0.0.1", PORT), H).serve_forever()
