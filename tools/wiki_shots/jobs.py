"""Screenshot jobs for the wiki (shoot.py). page: the #hash; sub: a Settings tab; js: steps run in the page; mock: /api
replies for this job; mock_lx: LX200 replies for this job; clip: CSS selectors joined by | (the shot spans all of them,
full width), else the 375 x 812 screen."""
import math


def sel(s):
    return "document.querySelector(%r)" % s


def click(s):
    return sel(s) + ".click()"


def change(s, v):
    return "(e => { e.value = %r; e.dispatchEvent(new Event('change', {bubbles: true})); })(%s)" % (v, sel(s))


def typ(s, v):
    return "(e => { e.value = %r; e.dispatchEvent(new Event('input', {bubbles: true})); })(%s)" % (v, sel(s))


def help_btn(key):
    return "[...document.querySelectorAll('.hq')].find(b => b.dataset.k === %r && b.offsetParent).click()" % key


CAM = "section[data-page=camera] "
SET = "section[data-page=settings] "

JOBS = [
    # whole screens (375 x 812, the dock and tab bar included)
    {"name": "status", "page": "status"},
    {"name": "menu", "page": "menu"},
    {"name": "start-pick", "page": "start"},
    {"name": "start-centre", "page": "start", "js": [click("#esList li")], "step_wait": 5,
     "mock_lx": {":GR#": "05:15:52#", ":GD#": "-08*10:02#"}},
    {"name": "start-level", "page": "start", "mock_lx": {":XLGS#": "1,41.02,-35.0,24,0,0,0,0#", ":XU#": "0,1,1,0,0,0,0,00000,11111,0,0,0#"}},
    {"name": "point", "page": "point"},
    {"name": "point-confirm", "page": "point", "js": [typ("#ptSearch", "M42"), click("#ptList li")], "step_wait": 1.5},
    {"name": "adjust", "page": "adjust"},
    {"name": "adjust-focus", "page": "adjust", "js": ["[...document.querySelectorAll('#adTabs button')].pop().click()"],
     "clip": "#adTabs|#afPlot|#afState"},
    {"name": "adjust-options", "page": "adjust", "clip": "section[data-page=adjust] h2[data-t=adOptions]|#adMsg|#adGoHome"},
    {"name": "camera", "page": "camera"},
    {"name": "files", "page": "files"},
    {"name": "files-session", "page": "files", "js": [click("#fsSesList li")], "step_wait": 1.5},
    {"name": "files-view", "page": "files", "js": [click("#fsSesList li"), "document.querySelectorAll('#fsFrames li')[1].querySelector('button').click()"],
     "step_wait": 1.5},
    {"name": "help-sheet", "page": "status", "js": [help_btn("help_stState")]},
    {"name": "ask-optics", "page": "status", "js": [change("#optChip", "2")]},
    {"name": "banner-password", "page": "status", "mock": {"/api/info": {"version": "0.18.0", "ip": "192.168.4.1", "mode": 2,
     "ssid": "OAFE-Link", "defaultPass": True, "sta": "", "staIp": "0.0.0.0", "join": "idle", "planes": False}},
     "clip": "header|#banners"},
    # camera page sections
    {"name": "camera-controls", "page": "camera", "clip": "#camImg|#camInfo|#camCtl"},
    {"name": "camera-optics", "page": "camera", "clip": CAM + "h2[data-t=optTitle]|#optGo"},
    {"name": "camera-session", "page": "camera", "clip": CAM + "h2[data-t=sesTitle]|#sesFiles"},
    {"name": "camera-session-running", "page": "camera", "clip": CAM + "h2[data-t=sesTitle]|#sesOver|#sesStop",
     "mock": {"/api/cam/session": {"state": "exposing", "id": "20261201-204512_M42_10s_x12", "count": 12, "done": 4,
                                   "over": True, "sat": 1.8}}},
    {"name": "camera-guide", "page": "camera", "js": ["document.querySelector('details:has(summary[data-t=gdSettings])').open = true"],
     "clip": CAM + "h2[data-t=gdTitle]|details:has(summary[data-t=gdSettings])",
     "mock": {"/api/guide": {"state": "guiding", "calibrated": True, "angle": 12, "rateRa": 3.1, "rateDec": 2.9, "backlash": 120,
                             "scale": 1.43, "calScale": 1.45, "history": [[round(1.1 * math.sin(i / 4.0), 2),
                                                                           round(0.7 * math.cos(i / 5.0), 2)] for i in range(60)],
                             "rms": {"ra": 0.78, "dec": 0.49, "total": 0.92},
                             "last": {"dx": 0.4, "dy": -0.3, "raMs": 120, "decMs": 0, "stars": 9},
                             "set": {"aggrRa": 0.7, "aggrDec": 0.7, "minPx": 0.2, "maxMs": 2000, "decMode": "auto"},
                             "source": "session", "step": 0}}},
    {"name": "camera-solve", "page": "camera", "clip": CAM + "h2[data-t=slvTitle]|#slvGrid"},
    {"name": "camera-polar", "page": "camera", "clip": CAM + "h2[data-t=paTitle]|#paMsg|#paAlt"},
    # settings
    {"name": "settings-setup", "page": "settings", "sub": "setup", "clip": "#suGrid|#suMsg|#suSite"},
    {"name": "settings-level", "page": "settings", "sub": "setup", "clip": SET + "h2[data-t=lvTitle]|#lvMsg|#rowsL"},
    {"name": "settings-mount", "page": "settings", "sub": "mount", "clip": "#setTabs|#rowsS|#rowsMsg"},
    {"name": "settings-motors", "page": "settings", "sub": "mount", "clip": SET + "h2[data-t=motTitle]|#motMsg|#rowsM"},
    {"name": "settings-optics-1", "page": "settings", "sub": "opt", "clip": "#setTabs|#optMsg1|#optTelForm"},
    {"name": "settings-optics-2", "page": "settings", "sub": "opt", "clip": "#optStep2"},
    {"name": "settings-optics-3", "page": "settings", "sub": "opt", "clip": "#optStep3"},
    {"name": "settings-optics-camera", "page": "settings", "sub": "opt", "clip": SET + "h2[data-t=optCamera]|#optMsg|#optCamForm"},
    {"name": "settings-network", "page": "settings", "sub": "net", "clip": "#setTabs|#netMsg|#apForm"},
    {"name": "settings-sd", "page": "settings", "sub": "sd", "clip": "#setTabs|" + SET + "div[data-sub=sd] > p:last-child"},
    {"name": "settings-sd-format", "page": "settings", "sub": "sd", "js": [click("#sdFormat")], "clip": "#sdInfo|#sdConfirm|#sdMsg"},
    {"name": "settings-sd-build", "page": "settings", "sub": "sd", "clip": SET + "h2[data-t=catTitle]|#catProg|" + SET + "div[data-sub=sd] > p:last-child",
     "mock": {"/api/catalog": {"card": True, "present": False, "stars": 0, "mag": 0, "bytes": 0, "internet": True, "phase": "build",
                               "step": "download", "file": 6, "files": 21, "got": 47185920, "found": 612304, "eta": 540, "piece": 65536}}},
    {"name": "settings-update", "page": "settings", "sub": "upd", "clip": "#setTabs|" + SET + "div[data-sub=upd] h2:last-of-type|" + SET + "div[data-sub=upd] p.hint:last-child"},
    {"name": "settings-update-newer", "page": "settings", "sub": "upd", "clip": "#setTabs|#updMsg|#updInstall",
     "mock": {"/api/update": {"current": "0.17.0", "latest": "v0.18.0", "internet": True, "newer": True, "quiet": True, "phase": "idle",
                              "channel": "stable", "official": True, "ahead": False}}},
]

# The UI audit (shoot.py with SHOT_AUDIT=1): every page and state as a whole page, in every language and phone size.
# full: False shoots the screen (fixed layers: the help sheet, the confirm box, the Point card); size: one size only.
UNSAVED = {":XU#": "1,1,1,1,0,0,0,00000,11111,1,20117,-19408,1#"}
_BY = {j["name"]: j for j in JOBS}
AUDIT_JOBS = [
    {**_BY["status"], "name": "a-status-banners", "mock_lx": UNSAVED, "mock": _BY["banner-password"]["mock"]},
    _BY["menu"], _BY["start-pick"], _BY["start-centre"], _BY["start-level"], _BY["point"],
    {**_BY["point-confirm"], "full": False},
    {**_BY["point-confirm"], "name": "point-confirm-land", "full": False, "size": (812, 375)},
    _BY["adjust"], {**_BY["adjust-focus"], "clip": None},
    _BY["camera"],
    {"name": "camera-running", "page": "camera", "mock": _BY["camera-session-running"]["mock"]},
    {"name": "camera-lowmem", "page": "camera", "mock": {"/api/cam/session": {"state": "failed", "id": "20261201-204512_M42_10s_x12",
     "count": 12, "done": 0, "error": "lowmem", "over": False, "sat": 0.0}}},
    {**_BY["camera-guide"], "clip": None},
    _BY["files"], _BY["files-session"], {**_BY["files-view"], "full": False},
    {"name": "files-delete", "page": "files", "full": False, "js": [click("#fsSesList li"), click("#fsSesDel")], "step_wait": 1.5},
    {"name": "help-sheet", "page": "camera", "full": False, "js": [help_btn("help_gdStart")]},
    {**_BY["ask-optics"], "full": False},
] + [{"name": "settings-" + s, "page": "settings", "sub": s} for s in ("setup", "mount", "opt", "net", "sd", "upd")] + [
    {**_BY["settings-sd-format"], "clip": None}, {**_BY["settings-update-newer"], "clip": None},
]
