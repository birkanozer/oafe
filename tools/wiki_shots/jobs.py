"""Screenshot jobs for the wiki (shoot.py). name: the file is docs/wiki/images/web-<name>.png, named NN-<page>-MM-<screen>:
NN the page in the tab bar's order (01 Status, 02 Point, 03 Adjust, 04 Camera, 05 Images, 06 Settings; 90 shots that
belong to no page), MM the screen in the order a user meets it (00 the page's main screen). page: the #hash; sub: a
Settings tab; js: steps run in the page (a step may return a promise: the next waits for it); mock: /api replies for
this job; mock_lx: LX200 replies for this job; clip: CSS selectors joined by | (a close-up: the shot spans all of them,
full width, and the clip resizes the viewport), else the 375 x 812 screen as the phone shows it (fixed layers, the dock and
the tab bar where they sit). A page longer than one screen gets web-<name>-2.png, -3, ... (shoot.py scrolls one usable
screen each time, no gap); not with a layer over the page, nor when the job has "one": True. Every page shot's controls
below its first screen go to the below-the-fold report (FOLD_REPORT=<file>)."""
import math


def sel(s):
    return "document.querySelector(%r)" % s


def click(s):
    return sel(s) + ".click()"


def change(s, v):
    return "(e => { e.value = %r; e.dispatchEvent(new Event('change', {bubbles: true})); })(%s)" % (v, sel(s))


def typ(s, v):
    return "(e => { e.value = %r; e.dispatchEvent(new Event('input', {bubbles: true})); })(%s)" % (v, sel(s))


def opened(s):
    return sel(s) + ".open = true"


def help_btn(key):
    return "[...document.querySelectorAll('.hq')].find(b => b.dataset.k === %r && b.offsetParent).click()" % key


CAM = "section[data-page=camera] "


ALIGN = click("#adSub [data-sub=align]")  # Adjust's Align tab


def check(state):
    """Adjust's Check tab (it shows once the mock answered) with the mock's last run and baseline <state>."""
    return ["fetch('/mockcheck?state=%s')" % state, until("!document.querySelector('#adCheckTab').hidden"),
            click("#adCheckTab"), until("document.querySelector('#mcAxes svg') && document.querySelector('#mcBase').textContent")]


def until(cond, secs=30):
    """A step that waits (in the page) until the JS expression cond is true, at most secs."""
    return ("(async () => { for (let i = 0; i < %d; i++) { if (%s) return true; await new Promise(r => setTimeout(r, 250)); }"
            " return 'TIMEOUT %s'; })()" % (secs * 4, cond, cond.replace("'", '"')))


def key(s, k):
    return "(e => { e.focus(); e.dispatchEvent(new KeyboardEvent('keydown', {key: %r, bubbles: true})); })(%s)" % (k, sel(s))


def run(q):
    """The automatic alignment played by the mock (serve.py /mockrun: speed, fail, error), then its button."""
    return "fetch('/mockrun?%s').then(() => %s)" % (q, click("#alGo"))


NOT_READY = {":XU#": "1,1,1,1,0,0,0,00000,11111,1,20117,-19408,0,0,10101,0,s#"}  # site not set since boot, home missing
LCD_BUSY = {":XU#": "2,1,1,1,0,0,0,00000,11111,1,20117,-19408,0,0,11111,1,0,0,0,-,1#"}  # field 21: an LCD move runs
HIST = [[round(1.1 * math.sin(i / 4.0), 2), round(0.7 * math.cos(i / 5.0), 2)] for i in range(60)]
CALS = {"eyepiece": {"present": True, "date": "2026-12-01T19:02:00Z", "scale": 1.452},
        "finder": {"present": True, "date": "2026-11-30T18:40:00Z", "scale": 7.86}}
SET_G = {"aggrRa": 0.7, "aggrDec": 0.7, "minPx": 0.2, "maxMs": 2000, "decMode": "auto", "polarFix": True, "exp": 2.0, "gain": 8,
         "auto": True, "settle": 5, "centreGoto": True}
# Guiding during a session at the eyepiece, the polar correction from the drift collecting
GUIDE = {"state": "guiding", "calibrated": True, "angle": 12, "rateRa": 3.1, "rateDec": 2.9, "backlash": 120,
         "scale": 1.43, "calScale": 1.45, "history": HIST, "period": 4.0,
         "rms": {"ra": 0.78, "dec": 0.49, "total": 0.92},
         "last": {"dx": 0.4, "dy": -0.3, "raMs": 120, "decMs": 0, "stars": 9}, "set": SET_G,
         "drift": {"state": "collecting", "samples": 14, "windowS": 210, "rate": 0.4, "ha": -12, "nudges": 2, "used": 3.4,
                   "lastAlt": 0.8, "lastAz": -1.1},
         "source": "session", "step": 0, "auto": {"state": "guiding", "reason": ""}, "position": "eyepiece", "cals": CALS}
# The camera on the finder: its preset in use, guiding from its own frames
FINDER_OPT = {"name": "76/700", "tel": 700, "ap": 76, "type": "mirror", "pitch": 1.4, "lens": 3.6, "mode": "afocal", "camMode": "afocal",
              "eyes": [[25, 52], [12.5, 52], [8, 52]], "barlows": [2, 3, 0.5],
              "presets": [{"e": 0, "b": -1, "n": "Wide", "scale": 2.86, "fovW": 2.03, "fovH": 1.53, "mag": 28, "warn": [], "pos": "eyepiece", "ffl": 0},
                          {"e": 1, "b": -1, "n": "", "scale": 1.43, "fovW": 1.02, "fovH": 0.76, "mag": 56, "warn": [], "pos": "eyepiece", "ffl": 0},
                          {"e": 0, "b": -1, "n": "Finder 8x50", "scale": 7.9, "fovW": 5.6, "fovH": 4.2, "mag": 0, "warn": [], "pos": "finder", "ffl": 200}],
              "active": 2, "busy": False, "position": "finder", "opening": 1.4, "w": 2556, "h": 1920, "efl": 57.6, "scale": 7.9,
              "fovW": 5.6, "fovH": 4.2, "fRatio": 4, "exitPupil": 0, "mag": 0, "trueField": 0, "circlePx": 2400, "wbR": 0, "wbB": 0, "warn": []}
FINDER_GUIDE = dict(GUIDE, source="loop", position="finder", scale=7.9, calScale=7.86, rms={"ra": 2.1, "dec": 1.6, "total": 2.6},
                    drift=dict(GUIDE["drift"], state="off"), set=dict(SET_G, polarFix=False))
RUNNING = {"state": "exposing", "mode": "preset", "id": "M42_10s_x4_n12_20261201204512", "count": 12, "done": 4, "exp": 10, "gain": 4,
           "over": True, "sat": 1.8}
METERING = {"state": "metering", "mode": "auto", "id": "", "count": 10, "done": 0, "exp": 0, "gain": 2, "over": False, "sat": 0.0}
NO_CAM = {"ok": False, "state": "failed", "error": "0x105", "sensor": ""}
CATALOGS = {"card": True, "present": True, "stars": 2012584, "mag": 12.0, "bytes": 16100672, "phase": "idle",
            "piece": 65536, "what": "stars", "objects": {"present": True, "count": 14023, "bytes": 334032, "source": "OpenNGC v20260501",
                                                         "sha": "", "time": 1796165112}, "ids": {"present": True, "stars": 1052317}}
SET = "section[data-page=settings] "
# M43 (the mock mount tracks the Orion Nebula's place): reachable, so it has a ready-made plan and the Arrived card's Start
READY_GO = [typ("#ptSearch", "M43"), until("document.querySelector('#ptList li')"), click("#ptList li"), click("#ptGo"),
            until("document.querySelector('#arrImg').getAttribute('src')", 40)]
POINT_M42 = [typ("#ptSearch", "M42"), until("document.querySelector('#ptList li')"), click("#ptList li")]
FRAMES = until("document.querySelector('#imNights details[open] li.frow:has(.acts button)')")
FIRST_RUN = "document.querySelector('#imNights details[open] li.frow:has(.acts button)')"

# The activity banner: a session and an Iris update that can still be stopped, and a catalog upload.
BANNER = {"jobs": [{"kind": "light", "state": "exposing", "done": 7, "count": 12, "cancel": True},
                   {"kind": "iris", "state": "downloading", "percent": 0, "cancel": True},
                   {"kind": "catalog", "state": "upload", "cancel": False}]}

JOBS = [
    # 01 Status
    {"name": "01-status-00", "page": "status"},
    {"name": "01-status-01-ask-optics", "page": "status", "js": [change("#optChip", "2")]},
    # 02 Point
    {"name": "02-point-00", "page": "point"},
    {"name": "02-point-01-card-search", "page": "point", "js": [typ("#ptSearch", "flame")], "step_wait": 2},
    {"name": "02-point-02-confirm", "page": "point", "js": POINT_M42, "step_wait": 1.5},
    {"name": "02-point-03-chart", "page": "point", "js": POINT_M42 + [click("#ptChart"), until("/stars/.test(document.querySelector('#chInfo').textContent)"),
                                                                       key("#chCv", "ArrowRight")]},
    {"name": "02-point-04-arrived", "page": "point", "js": POINT_M42 + [click("#ptGo"),
                                                                         until("document.querySelector('#arrImg').getAttribute('src')", 40)],
     "step_wait": 1.5},
    {"name": "02-point-05-tonight", "page": "point", "js": [click("#ptTonight"), until("document.querySelector('#ptList li')")],
     "step_wait": 1.5},
    {"name": "02-point-06-sky", "page": "point", "js": [click("#ptTonight"), until("document.querySelector('#ptList li')"), click("#ptSkyBtn")],
     "step_wait": 1.5, "one": True},
    {"name": "02-point-07-chart-wide", "page": "point", "js": POINT_M42 + [click("#ptChart"), until("/stars/.test(document.querySelector('#chInfo').textContent)"),
                                                                            click("#chWide"), until("document.querySelector('#chWide').classList.contains('on')")],
     "step_wait": 1.5},
    {"name": "02-point-08-arrived-ready", "page": "point", "js": READY_GO, "step_wait": 2.5, "one": True},
    # 03 Adjust
    {"name": "03-adjust-00-step", "page": "adjust"},
    {"name": "03-adjust-01-focus", "page": "adjust", "js": ["[...document.querySelectorAll('#adTabs button')].pop().click()"],
     "clip": "#adTabs|#afPlot|#afState"},
    {"name": "03-adjust-02-hold", "page": "adjust", "js": [click("#adSub [data-sub=hold]")]},
    {"name": "03-adjust-03-align", "page": "adjust", "js": [ALIGN]},
    {"name": "03-adjust-04-align-ready", "page": "adjust", "js": [ALIGN], "mock_lx": NOT_READY, "clip": "#alSolve > h2|#alGo",
     "mock": {"/api/catalog": {"card": True, "present": False, "phase": "idle"}}},
    {"name": "03-adjust-05-align-running", "page": "adjust", "js": [ALIGN, run("speed=1")], "step_wait": 13,
     "clip": "#alSolve > h2|#alStages|#alMsg"},
    {"name": "03-adjust-06-align-done", "page": "adjust", "js": [ALIGN, run("speed=6")], "step_wait": 12, "clip": "#alSolve > h2|#alTest"},
    {"name": "03-adjust-07-align-failed", "page": "adjust", "js": [ALIGN, run("speed=6&fail=homesolve&error=homeside")], "step_wait": 10,
     "clip": "#alStages|#alMsg"},
    {"name": "03-adjust-08-align-camera", "page": "adjust", "js": [ALIGN, opened("#alCam")], "clip": "#alCam|#slvAdvMsg"},
    {"name": "03-adjust-09-align-pointing", "page": "adjust", "js": [ALIGN], "clip": "#pmCard"},
    # Check (m20): a normal run, a tight RA belt with a binding spot, a rig with no baseline yet (balance in the pose)
    {"name": "03-adjust-10-check", "page": "adjust", "js": check("normal")},
    {"name": "03-adjust-11-check-tight", "page": "adjust", "js": check("tight"), "clip": "#mcLast|#mcAxes > div:first-child"},
    {"name": "03-adjust-12-check-no-baseline", "page": "adjust", "js": check("nobase"), "clip": "#mcAxes|#mcSave"},
    # 04 Camera (the Frame loop starts with the page: the first frames after ~2 s)
    {"name": "04-camera-00", "page": "camera", "wait": 7},
    {"name": "04-camera-01-frame-settings", "page": "camera", "wait": 7, "js": [click("#camCog")]},
    {"name": "04-camera-02-live-settings", "page": "camera", "js": [click("#camMode [data-m=live]"), click("#camCog")], "step_wait": 2},
    {"name": "04-camera-03-framing", "page": "camera", "wait": 6, "js": [click("#frCentre"),
                                                                       until("/0\\.6/.test(document.querySelector('#frMsg').textContent)", 20)],
     "clip": "#camView|#frKeepMsg"},
    {"name": "04-camera-04-session", "page": "camera", "clip": CAM + "h2[data-t=sesTitle]|#sesMsg"},
    {"name": "04-camera-05-session-advanced", "page": "camera", "js": [click("#sesAdv")]},
    {"name": "04-camera-06-session-metering", "page": "camera", "clip": CAM + "h2[data-t=sesTitle]|#sesStop",
     "mock": {"/api/cam/session": METERING}},
    {"name": "04-camera-07-session-running", "page": "camera", "clip": CAM + "h2[data-t=sesTitle]|#sesStop",
     "mock": {"/api/cam/session": RUNNING}},
    {"name": "04-camera-08-last-stack", "page": "camera", "clip": "#lsCard"},
    {"name": "04-camera-09-guiding", "page": "camera", "clip": CAM + "h2[data-t=gdTitle]|#gdDrift", "mock": {"/api/guide": GUIDE}},
    {"name": "04-camera-09-guiding-mount-hint", "page": "camera", "clip": CAM + "h2[data-t=gdTitle]|#gdMount",
     "mock": {"/api/guide": dict(GUIDE, mountHint="raPeriod")}},
    {"name": "04-camera-10-finder", "page": "camera", "wait": 6, "mock": {"/api/optics": FINDER_OPT, "/api/guide": FINDER_GUIDE}},
    {"name": "04-camera-11-no-camera", "page": "camera", "mock": {"/api/cam": NO_CAM}},
    {"name": "04-camera-12-autofocus", "page": "camera", "clip": "#camAf"},
    # the ready-made option of the session picker: set at a GO from Point, so GO first, then the Camera page
    {"name": "04-camera-13-ready-made", "page": "point", "js": READY_GO + ["location.hash = '#camera'"],
     "step_wait": 2, "clip": CAM + "h2[data-t=sesTitle]|#sesMsg"},
    # the Sky test card opened: what a phone shows (its choice, checks and Start on the first screen)
    {"name": "04-camera-14-sky-test", "page": "camera", "js": [click("#bnCard > summary")], "step_wait": 2},
    {"name": "04-camera-15-sky-test-results", "page": "camera", "js": [click("#bnCard > summary")], "clip": "#bnRes|#bnPast"},
    {"name": "04-camera-16-sky-test-running", "page": "camera", "clip": "#bnCard",
     "mock": {"/api/cam/bench": {"state": "shooting", "test": "short", "try": 1, "pair": 1, "n": 1,
                                 "sessions": ["BENCH-NPS1_10s_x2_n10_20261201213000"], "end": "run"}}},
    # the Moon chosen in the session picker: 50 shots, no dither box, no dark, the Start inside the card's first screen
    {"name": "04-camera-17-session-moon", "page": "camera", "js": [change("#sesPreset", "m:1")], "step_wait": 1,
     "clip": CAM + "h2[data-t=sesTitle]|#sesMsg"},
    # 05 Images (the newest night open; nothing else loads before a tap)
    {"name": "05-images-00", "page": "images"},
    {"name": "05-images-01-night", "page": "images", "js": [FRAMES],
     "clip": "#imNights details[open] > div.row:first-of-type|#imNights details[open] > ul:last-of-type"},  # below 05-images-00
    {"name": "05-images-02-frames", "page": "images", "js": [FRAMES, FIRST_RUN + ".querySelectorAll('.acts button')[1].click()",
                                                              until(FIRST_RUN + ".querySelector('.sub li')")],
     "clip": "#imNights details[open] > h3:first-of-type + ul > li:first-child > .name|#imNights details[open] > h3:first-of-type + ul > li:first-child .sub li:nth-child(3)"},
    {"name": "05-images-03-view", "page": "images", "js": [FRAMES, FIRST_RUN + ".querySelector('.acts button').click()"], "step_wait": 2},
    {"name": "05-images-04-darks", "page": "images", "js": [until("document.querySelector('#imDarks li')")],
     "clip": "section[data-page=images] h2[data-t=imDarks]|#imDarks"},
    {"name": "05-images-05-darkruns", "page": "images", "js": [until("document.querySelector('#imRuns li')")],
     "clip": "section[data-page=images] h2[data-t=imDarkRuns]|#imRuns"},
    # 06 Settings, its tabs in order
    {"name": "06-settings-00-setup", "page": "settings", "sub": "setup", "clip": "#suGrid|#suMsg|#suSite"},
    {"name": "06-settings-01-mount", "page": "settings", "sub": "mount", "clip": "#setTabs|#rowsS|#rowsMsg"},
    {"name": "06-settings-02-motors", "page": "settings", "sub": "mount", "clip": SET + "h2[data-t=motTitle]|#motMsg|#rowsM"},
    {"name": "06-settings-03-drivers", "page": "settings", "sub": "mount", "js": [click("#drvRead")], "step_wait": 1.5,
     "mock_lx": {":XCD0#": "4,0,0,214,0#", ":XCD1#": "4,0,0,214,0#", ":XCD2#": "4,0,0,196,0#", ":XCD4#": "4,0,0,196,0#"},
     "clip": SET + "h2[data-t=drvTitle]|#drvMsg|#drvGrid"},
    {"name": "06-settings-04-optics-telescope", "page": "settings", "sub": "opt", "clip": "#setTabs|#optMsg1|#optTelForm"},
    {"name": "06-settings-05-optics-eyepieces", "page": "settings", "sub": "opt", "clip": "#optStep2"},
    {"name": "06-settings-06-optics-presets", "page": "settings", "sub": "opt", "clip": "#optStep3"},
    {"name": "06-settings-07-optics-finder", "page": "settings", "sub": "opt", "clip": "#optStep3",
     "js": ["[...[...document.querySelectorAll('#optPresets li')].pop().querySelectorAll('button')].pop().click()"]},
    {"name": "06-settings-08-optics-camera", "page": "settings", "sub": "opt", "clip": SET + "h2[data-t=optCamera]|#optMsg|#optCamForm"},
    {"name": "06-settings-09-camera", "page": "settings", "sub": "cam", "clip": "#setTabs|#darkMsg"},
    {"name": "06-settings-10-camera-guiding", "page": "settings", "sub": "cam", "clip": SET + "div[data-sub=cam] h2[data-t=gdTitle]|#gdSettle"},
    {"name": "06-settings-10-camera-temperature", "page": "settings", "sub": "cam", "clip": SET + "div[data-sub=cam] h2[data-t=ntcTitle]|#ntcMsg"},
    {"name": "06-settings-10-camera-temperature-chart", "page": "settings", "sub": "cam", "clip": SET + "div[data-sub=cam] h2[data-t=tmpTitle]|#tmpLog"},
    {"name": "06-settings-11-network", "page": "settings", "sub": "net", "clip": "#setTabs|#netMsg|#apForm"},
    {"name": "06-settings-12-sd", "page": "settings", "sub": "sd", "clip": "#setTabs|#sdCheck"},
    {"name": "06-settings-13-sd-format", "page": "settings", "sub": "sd", "js": [click("#sdFormat")], "clip": "#sdInfo|#sdConfirm|#sdMsg"},
    {"name": "06-settings-14-sd-catalogs", "page": "settings", "sub": "sd", "mock": {"/api/catalog": CATALOGS},
     "clip": SET + "h2[data-t=catTitle]|" + SET + "p[data-t=catCredit]"},
    {"name": "06-settings-15-sd-build", "page": "settings", "sub": "sd", "js": [click("#catBuild")], "one": True,  # the question, never the download
     "mock": {"/api/catalog": {"card": True, "present": False, "stars": 0, "mag": 0, "bytes": 0, "phase": "idle", "what": "stars",
                               "piece": 65536, "objects": {"present": False, "count": 0}, "ids": {"present": False, "stars": 0}}}},
    {"name": "06-settings-16-update", "page": "settings", "sub": "upd", "clip": "#setTabs|" + SET + "div[data-sub=upd] h2:last-of-type|" + SET + "div[data-sub=upd] p.hint:last-child"},
    {"name": "06-settings-17-update-newer", "page": "settings", "sub": "upd", "clip": "#setTabs|#updMsg|#updInstall",
     "mock": {"/api/update": {"current": "0.17.0", "latest": "v0.18.0", "internet": True, "newer": True, "quiet": True, "phase": "idle",
                              "channel": "stable", "official": True, "ahead": False}}},
    # 90 shots that belong to no page
    # "one": the shot is the activity strip at the top; the rest of the page repeats 04-camera-00
    {"name": "90-common-03-activity-banner", "page": "camera", "js": [click("#jobs [data-kind=iris]")], "one": True,
     "mock": {"/api/jobs": BANNER}},
    {"name": "90-common-04-activity-stop", "page": "camera", "js": [click("#jobs [data-kind=iris]"), click("#jobs .jobStop")],
     "mock": {"/api/jobs": BANNER}},
    {"name": "90-common-01-help", "page": "status", "js": [help_btn("help_stState")]},
    {"name": "90-common-02-banner-password", "page": "status", "mock": {"/api/info": {"version": "0.18.0", "ip": "192.168.4.1", "mode": 2,
     "ssid": "OAC-Iris", "defaultPass": True, "defaultPassIgnored": False, "sta": "", "staIp": "0.0.0.0", "join": "idle"}},
     "clip": "header|#banners"},
    {"name": "90-common-05-banner-lcd", "page": "status", "mock_lx": LCD_BUSY, "clip": "header|#banners"},
]

# The UI audit (shoot.py with SHOT_AUDIT=1): every page and state as a whole page, in every language and phone size.
# full: False shoots the screen (fixed layers: the help sheet, the confirm box, the Point card, the sheets), audit only (the
# wiki shots are always the screen); size: one size only.
UNSAVED = {":XU#": "1,1,1,1,0,0,0,00000,11111,1,20117,-19408,1#"}
_BY = {j["name"]: j for j in JOBS}
_WHOLE = lambda n, **k: {**_BY[n], "clip": None, **k}
AUDIT_JOBS = [
    {**_BY["01-status-00"], "name": "a-status-banners", "mock_lx": UNSAVED, "mock": _BY["90-common-02-banner-password"]["mock"]},
    {**_BY["01-status-01-ask-optics"], "full": False},
    _BY["02-point-00"], _BY["02-point-01-card-search"], {**_BY["02-point-02-confirm"], "full": False},
    {**_BY["02-point-02-confirm"], "name": "02-point-02-confirm-land", "full": False, "size": (812, 375)},
    {**_BY["02-point-03-chart"], "full": False}, _BY["02-point-04-arrived"],
    _BY["03-adjust-00-step"], _WHOLE("03-adjust-01-focus"),
    _WHOLE("03-adjust-01-focus", name="03-adjust-01-focus-adv", js=_BY["03-adjust-01-focus"]["js"] + [opened("#adAdv")]),
    _BY["03-adjust-02-hold"], _BY["03-adjust-03-align"], _WHOLE("03-adjust-04-align-ready"), _WHOLE("03-adjust-05-align-running"),
    _WHOLE("03-adjust-06-align-done"), _WHOLE("03-adjust-07-align-failed"), _WHOLE("03-adjust-08-align-camera"),
    _BY["04-camera-00"], {**_BY["04-camera-01-frame-settings"], "full": False}, {**_BY["04-camera-02-live-settings"], "full": False},
    _WHOLE("04-camera-03-framing"), {**_BY["04-camera-05-session-advanced"], "full": False},
    _WHOLE("04-camera-06-session-metering"), _WHOLE("04-camera-07-session-running"),
    {"name": "04-camera-lowmem", "page": "camera", "mock": {"/api/cam/session": {"state": "failed", "id": "M42_10s_x4_n12_20261201204512",
     "count": 12, "done": 0, "error": "lowmem", "over": False, "sat": 0.0}}},
    _WHOLE("04-camera-09-guiding"), _BY["04-camera-10-finder"], _BY["04-camera-11-no-camera"],
    _BY["05-images-00"], _WHOLE("05-images-02-frames"), {**_BY["05-images-03-view"], "full": False},
    {"name": "05-images-delete", "page": "images", "full": False,
     "js": [FRAMES, "[...%s.querySelectorAll('.acts button')].pop().click()" % FIRST_RUN], "step_wait": 1.5},
    {"name": "90-common-01-help-camera", "page": "camera", "full": False, "js": [help_btn("help_gdTitle")]},
] + [{"name": "06-settings-" + s, "page": "settings", "sub": s} for s in ("setup", "mount", "opt", "cam", "net", "sd", "upd")] + [
    _WHOLE("06-settings-13-sd-format"), _WHOLE("06-settings-17-update-newer"),
]
