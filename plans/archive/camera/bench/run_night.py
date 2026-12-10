#!/usr/bin/env python3
"""Bench runner and rig meter for the 2026-12-08 camera night (plans/camera/test-night-2026-12-08.md).
Drives the lab build's /api/lab/* from the PC. Python 3 + numpy. Settings: local.env beside this file (LINK, OUT).

  run_night.py <command> [args] [--isp A|B] [--gains 1,2,4] [--dry] [--poll S] [--tscale X]
  cap on|off          record where the cap is (the commands below that need it stop with exit code 3 and a banner)
  meter [--ref]       rig brightness: one 2 s x4 bin2+ISP frame, star fluxes, ratio to OUT/meter_ref.json  (cap off)
  step1               ISP set comparison A, B, C, D, plain bin2, 25 s x4 (cap ON)
  gate                one 25 s x4 isp2 frame, PASS if the brightest star peak < 230 (cap off)
  warm [--minutes 15] [--window 5]   10 s x4 shots until the die temperature moves < 1 C in the window (cap off)
  lights | darks | bias               the grid (lights cap off; darks, bias cap ON); a shot logged done is skipped
  beyond              exposure beyond 26.8 s poke sets (cap off)
  regs [--field]      register experiments, dark 9 s + bias (cap ON); --field: the star-field gain frames (cap off)
  status              GET /api/lab/shot
Every frame goes to OUT/night.jsonl (true exposure from the pokes: FITS EXPTIME is wrong above 9.3 s) and to stdout.
Shot tags are hyphenated (the lab allows [A-Za-z0-9-] only). Never point LINK at a Link you do not have the OK for."""
import argparse, json, math, os, sys, time, urllib.error, urllib.parse, urllib.request
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ISP = {"A": "501F=03,5000=06,5001=00",
       "B": "4300=F8,501F=03,5000=06,5001=00,4001=02,4004=06"}
LINE_S = 819.1e-6          # HTS 0x1FFF at SCLK 10 MHz
CFG, A = {}, None          # settings, parsed args
EXPS = (10, 20, 25)


def pk(s):
    return [tuple(x.split("=")) for x in s.split(",")] if s else []


# ---------------------------------------------------------------- settings, log, http
def load_cfg():
    p = os.path.join(HERE, "local.env")
    if os.path.exists(p):
        for ln in open(p):
            ln = ln.strip()
            if ln and not ln.startswith("#") and "=" in ln:
                k, v = ln.split("=", 1)
                CFG[k.strip()] = v.strip()
    for k in ("LINK", "OUT"):
        CFG[k] = os.environ.get(k, CFG.get(k, ""))
    CFG["LINK"] = (CFG["LINK"] or "http://oafe.local").rstrip("/")
    CFG["OUT"] = CFG["OUT"] or os.path.expanduser("~/OAFE-night-2026-12-08")
    os.makedirs(CFG["OUT"], exist_ok=True)


def out(*p):
    return os.path.join(CFG["OUT"], *p)


def log(rec):
    rec = dict(rec, t=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
    with open(out("night.jsonl"), "a") as f:
        f.write(json.dumps(rec) + "\n")


def req(method, path, timeout=30, raw=False):
    """Returns (status, body bytes). Waits while the Link answers 409/busy (at most ~20 min)."""
    if A.dry and method != "GET":
        print("DRY", method, CFG["LINK"] + path)
        return 200, b'{"ok":true,"state":"done","files":[]}'
    for _ in range(240):
        r = urllib.request.Request(CFG["LINK"] + path, method=method, headers={"Origin": CFG["LINK"]},
                                   data=b"" if method == "POST" else None)
        try:
            with urllib.request.urlopen(r, timeout=timeout) as f:
                return f.status, f.read()
        except urllib.error.HTTPError as e:
            code, body = e.code, e.read()
        except OSError as e:
            code, body = 0, str(e).encode()
        if code == 409 or b"busy" in body:
            print("  busy, waiting 5 s"); time.sleep(5); continue
        return code, body
    return 409, b"busy too long"


def getj(path):
    if A.dry:
        print("DRY GET", CFG["LINK"] + path); return {"state": "idle"}
    c, b = req("GET", path)
    if c != 200:
        raise RuntimeError(f"GET {path}: {c} {b[:100]}")
    return json.loads(b)


# ---------------------------------------------------------------- pokes
def hx(v):
    return f"{v:02X}"


def exp_lines(E):
    """Lines for an exposure of E s at HTS 0x1FFF: round(E / 819.1 us) = 12209 / 24417 / 30521 (the plan says 30 522 for 25 s)."""
    n = round(E / LINE_S)
    if n + 8 > 0x7FFF:
        raise ValueError(f"{E} s needs VTS {n + 8} > 0x7FFF")
    return n


def exp_pokes(E=None, lines=None):
    n = lines if lines is not None else exp_lines(E)
    vts, e = n + 8, n << 4
    return [("380C", "1F"), ("380D", "FF"), ("380E", hx(vts >> 8)), ("380F", hx(vts & 255)),
            ("3500", hx((e >> 16) & 15)), ("3501", hx((e >> 8) & 255)), ("3502", hx(e & 0xF0))]


def frame_s(pokes):
    """Real frame length (s, rounded up) the pokes give: VTS (380E:380F) + extra lines (350C:350D), or the exposure lines
    (3500-3502 >> 4) if larger, x the line time at the poked HTS. None when VTS is not poked."""
    r = {a.upper(): int(v, 16) for a, v in pokes}
    if "380E" not in r or "380F" not in r:
        return None
    vts = (r["380E"] << 8) | r["380F"]
    extra = (r.get("350C", 0) << 8) | r.get("350D", 0)
    e = (((r.get("3500", 0) & 15) << 16) | (r.get("3501", 0) << 8) | r.get("3502", 0)) >> 4
    hts = (r.get("380C", 0x1F) << 8) | r.get("380D", 0xFF)
    return math.ceil(max(vts + extra, e) * LINE_S * hts / 0x1FFF)


def set_pokes(pokes):
    """clear=1, then the list in requests of 8 (the lab reads a short query); later duplicates win."""
    c, b = req("POST", "/api/lab/reg?clear=1")
    if c != 200:
        raise RuntimeError(f"reg clear: {c} {b[:100]}")
    for i in range(0, len(pokes), 8):
        s = ",".join(f"{a}:{v}" for a, v in pokes[i:i + 8])
        c, b = req("POST", "/api/lab/reg?set=" + s)
        if c != 200:
            raise RuntimeError(f"reg set {s}: {c} {b[:100]}")


# ---------------------------------------------------------------- shots
def done_tags():
    s = set()
    if os.path.exists(out("night.jsonl")):
        for ln in open(out("night.jsonl")):
            try:
                r = json.loads(ln)
            except ValueError:
                continue
            if r.get("kind") == "shot" and r.get("ok"):
                s.add(r["tag"])
            elif r.get("kind") == "leak":
                s.discard(r["tag"])          # a leaky dark is redone
    return s


def wait_shot(tag, tmo):
    t0 = time.time()
    while time.time() - t0 < tmo:
        time.sleep(A.poll)
        try:
            st = getj("/api/lab/shot")
        except Exception as e:
            print("  poll error:", e); continue
        if st.get("tag") == tag and st.get("state") in ("done", "failed"):
            return st
    return None


def stop_shot():
    req("POST", "/api/lab/shot?stop=1")
    for _ in range(30):
        time.sleep(A.poll)
        try:
            if getj("/api/lab/shot").get("state") not in ("queued", "running"):
                return
        except Exception:
            pass


def shot(tag, exp, gain, n, pokes, mode="bin2", true_exp=None, settle=0, note=None, frame=None):
    """One lab shot with the poke list `pokes` (cleared first). true_exp: the exposure the pokes set (s).
    Returns the final state dict (ok flag in st['_ok']); retried once after a stop. Always logged.
    frame: the real frame length (s) when it is longer than exp can say (the Link takes exp <= 53 s); sizes the Link's frame timeout."""
    te = true_exp if true_exp is not None else exp
    q = f"mode={mode}&exp={exp}&gain={gain}&n={n}&tag={tag}&settle={settle}" + ("&keep=1" if pokes else "") + (f"&frame={frame:g}" if frame else "")
    tmo = (n * (2 * max(te, exp, frame or 0) + 10) + 60) * A.tscale
    st = None
    for attempt in (1, 2):
        set_pokes(pokes)
        c, b = req("POST", "/api/lab/shot?" + q)
        if A.dry:
            return {"_ok": True, "files": [], "chipC": 0}
        if c == 202:
            st = wait_shot(tag, tmo)
            if st and st.get("state") == "done" and not st.get("error") and st.get("done", 0) >= n:
                break
            why = "timeout" if st is None else f"{st.get('state')} {st.get('error')} {st.get('detail', '')}"
        else:
            why = f"POST {c} {b[:120]}"
        print(f"  SHOT {tag} attempt {attempt} failed: {why}")
        log({"kind": "fail", "tag": tag, "attempt": attempt, "why": why})
        stop_shot()
    ok = bool(st) and st.get("state") == "done" and not st.get("error") and st.get("done", 0) >= n
    st = st or {"files": []}
    st["_ok"] = ok
    for i, f in enumerate(st.get("files", [])):
        r = dict(kind="frame", tag=tag, idx=i + 1, mode=mode, exp_req=exp, exp_true=te, gain=gain, pokes=pokes,
                 chipC=st.get("chipC"), note=note, **f)
        log(r)
        print(f"  {tag} #{i + 1} {te:g}s x{gain} perMs {f.get('perMs')} cap {f.get('capMs')} gap {f.get('gapMs')} "
              f"save {f.get('saveMs')} mean {f.get('mean')} med {f.get('median')} min {f.get('min')} max {f.get('max')} "
              f"len {f.get('len')} T {st.get('chipC')}C")
    log({"kind": "shot", "tag": tag, "ok": ok, "n": n, "exp_true": te, "gain": gain, "note": note})
    if not ok:
        print(f"  *** {tag} FAILED, recorded, going on")
        FAILS.append(tag)
    return st


FAILS = []


def download(name, keep_as=None):
    if A.dry:
        return None
    p = name if name.startswith("OAFE/") else "OAFE/LAB/" + name
    for _ in range(3):
        c, b = req("GET", "/api/cam/file?path=" + urllib.parse.quote(p, safe=""), timeout=120)
        if c == 200:
            break
        time.sleep(2)
    if c != 200:
        raise RuntimeError(f"download {p}: {c} {b[:120]}")
    os.makedirs(out("frames"), exist_ok=True)
    with open(out("frames", keep_as or os.path.basename(p)), "wb") as f:
        f.write(b)
    return parse_fits(b)


# ---------------------------------------------------------------- FITS and image statistics
def parse_fits(b):
    hdr, off, end = {}, 0, False
    while not end:
        blk = b[off:off + 2880]
        if len(blk) < 2880:
            raise ValueError("FITS header not terminated")
        off += 2880
        for i in range(0, 2880, 80):
            c = blk[i:i + 80].decode("ascii", "replace")
            if c[:8].strip() == "END":
                end = True; break
            if c[8:10] == "= ":
                hdr[c[:8].strip()] = c[10:].split("/")[0].strip().strip("'").strip()
    if int(hdr["BITPIX"]) != 16:
        raise ValueError("BITPIX " + hdr["BITPIX"])
    w, h = int(hdr["NAXIS1"]), int(hdr["NAXIS2"])
    rows = min(h, (len(b) - off) // (2 * w))          # short frames are kept by the lab
    raw = np.frombuffer(b, dtype=">i2", count=w * rows, offset=off).reshape(rows, w).astype(np.int32)
    return (raw + int(float(hdr.get("BZERO", 0)))) >> 8      # ADU


def mad(a):
    return 1.4826 * float(np.median(np.abs(a - np.median(a))))


def med3(a):
    p = np.pad(a, 1, mode="edge")
    return np.median(np.stack([p[dy:dy + a.shape[0], dx:dx + a.shape[1]] for dy in range(3) for dx in range(3)]), axis=0)


def maxf(a, r):
    p = np.pad(a, r, mode="edge")
    o = a.copy()
    for dy in range(2 * r + 1):
        for dx in range(2 * r + 1):
            o = np.maximum(o, p[dy:dy + a.shape[0], dx:dx + a.shape[1]])
    return o


def find_stars(a, nmax=15, rad=6, sig=10):
    """Local maxima of the 3x3 median (a lone hot pixel does not pass) above background + sig sigma. Flux in a rad-px aperture minus the
    annulus median (rad+3 .. rad+7). Returns [(y, x, flux_ADU, peak_ADU)] brightest first, and the count."""
    a = a.astype(np.float64)
    sm = med3(a)
    thr = np.median(sm) + sig * max(mad(sm), 0.3)
    ys, xs = np.nonzero((sm == maxf(sm, 3)) & (sm > thr))
    order = np.argsort(-sm[ys, xs])
    picked, res = [], []
    m = rad + 8
    for i in order:
        y, x = int(ys[i]), int(xs[i])
        if any((y - py) ** 2 + (x - px) ** 2 < (2 * rad) ** 2 for py, px in picked):
            continue
        picked.append((y, x))
        if len(picked) > 4000:
            break
        if m <= y < a.shape[0] - m and m <= x < a.shape[1] - m and len(res) < nmax:
            win = a[y - m:y + m + 1, x - m:x + m + 1]
            yy, xx = np.mgrid[-m:m + 1, -m:m + 1]
            r = np.hypot(yy, xx)
            bg = np.median(win[(r >= rad + 3) & (r <= rad + 7)])
            ap = r <= rad
            res.append((y, x, float((win[ap] - bg).sum()), float(win[ap].max())))
    return sorted(res, key=lambda s: -s[2]), len(picked)


def hot_count(a):
    a = a.astype(np.float64)
    sg = max(mad(a), 0.5)
    h, w = a.shape
    c = a[2:h - 2, 2:w - 2]
    m = np.ones(c.shape, bool)
    for dy in (-2, 0, 2):
        for dx in (-2, 0, 2):
            if dy or dx:
                m &= (c - a[2 + dy:h - 2 + dy, 2 + dx:w - 2 + dx]) > 5 * sg
    return int(m.sum())


def frame_stats(a):
    return dict(black=float(np.median(a)), sigma=round(mad(a), 3), hot=hot_count(a), blobs=find_stars(a, 0)[1])


def first_frame(st, keep_as=None):
    fs = st.get("files", [])
    return download(fs[-1]["name"], keep_as) if fs and not A.dry else None


# ---------------------------------------------------------------- cap
def need_cap(want, why=""):
    if A.dry:
        return
    p = out("cap.txt")
    have = open(p).read().strip() if os.path.exists(p) else "?"
    if have != want:
        bar = "#" * 70
        print(f"\n{bar}\n# ACTION NEEDED: {'PUT THE CAP ON' if want == 'on' else 'TAKE THE CAP OFF'} {why}\n"
              f"# (recorded cap state: {have}). Then run:  run_night.py cap {want}   and rerun this command.\n{bar}")
        sys.exit(3)


def cmd_cap(a):
    open(out("cap.txt"), "w").write(a.state)
    log({"kind": "cap", "state": a.state})
    print("cap recorded:", a.state)


# ---------------------------------------------------------------- commands
def isp_pokes():
    return pk(ISP[A.isp])


def cmd_status(a):
    print(json.dumps(getj("/api/lab/shot"), indent=1))


def measure(tag, exp=2, gain=4, extra=()):
    st = shot(tag, exp, gain, 1, isp_pokes() + list(extra))
    if A.dry or not st["_ok"]:
        return None, st
    return download(st["files"][0]["name"], tag + ".fits"), st


def cmd_meter(a):
    need_cap("off", "(the meter reads the rig's stars)")
    img, st = measure("M-" + time.strftime("%H%M%S"))
    if img is None:
        return
    stars, _ = find_stars(img)
    fl = [s[2] / 2.0 for s in stars]
    if not fl:
        print("no stars found"); return
    med, peak = float(np.median(fl)), max(s[3] for s in stars)
    clip = any(s[3] >= 250 for s in stars)
    print("star flux ADU/s:", " ".join(f"{f:.0f}" for f in fl))
    rp = out("meter_ref.json")
    if a.ref:
        json.dump({"median": med, "fluxes": fl, "isp": A.isp}, open(rp, "w"))
        print(f"reference written: median {med:.1f} ADU/s")
        ratio = 1.0
    elif os.path.exists(rp):
        ratio = med / json.load(open(rp))["median"]
    else:
        print("no reference yet: run `meter --ref` at today's brightness"); ratio = None
    print(f"{len(fl)} stars, median {med:.1f} ADU/s, peak {peak:.0f}, clip {'YES' if clip else 'no'}; "
          + (f"ratio {ratio:.2f} (target 0.10)" if ratio is not None else "ratio n/a (target 0.10)"))
    log({"kind": "meter", "median": med, "peak": peak, "ratio": ratio, "n": len(fl)})


def gate_dark():
    """The first frame of the 25 s x4 dark (cmd_darks) from OUT/frames, else downloaded from the card (the frame cmd_darks
    kept, found in night.jsonl). None when there is none."""
    name = "D-e25-g4-s1-first.fits"
    p = out("frames", name)
    try:
        if os.path.exists(p):
            return parse_fits(open(p, "rb").read())
        fr = []
        if os.path.exists(out("night.jsonl")):
            for ln in open(out("night.jsonl")):
                try:
                    r = json.loads(ln)
                except ValueError:
                    continue
                if r.get("kind") == "frame" and r.get("tag") == "D-e25-g4-s1" and r.get("name"):
                    fr.append(r)
        if fr:
            return download(fr[-1]["name"], name)
    except Exception as e:
        print("  gate: dark not usable:", e)
    return None


def cmd_gate(a):
    need_cap("off", "(gate frame on the rig)")
    st = shot("GATE", 25, 4, 1, isp_pokes() + exp_pokes(25), true_exp=exp_lines(25) * LINE_S)
    if A.dry or not st["_ok"]:
        return
    img = download(st["files"][0]["name"], "GATE.fits")
    dark = gate_dark()
    if dark is not None and dark.shape == img.shape:
        hot = maxf((dark >= 200).astype(np.int32), 2) > 0           # hot pixels of the dark, dilated by 2 px
        clean = img.astype(np.float64)
        clean[hot] = np.median(img)
        stars, _ = find_stars(clean, 15)
        pk_ = max((s[3] for s in stars), default=0)
        top = max(stars, key=lambda s: s[3]) if stars else None
        print(f"dark masks {int(hot.sum())} px (>= 200 in the 25 s x4 dark, dilated 2 px); {len(stars)} star(s), "
              + (f"brightest at y {top[0]} x {top[1]}" if top else "none"))
        print(f"brightest star peak {pk_:.0f} ADU (raw light value): {'PASS' if pk_ < 230 else 'FAIL (dim further)'}")
        log({"kind": "gate", "peak": pk_, "pass": pk_ < 230, "dark": True, "masked": int(hot.sum())})
        return
    print("  WARNING: no 25 s x4 dark (D-e25-g4-s1-first.fits; run `darks` with the cap on first): hot pixel clusters "
          "count as stars, the old check follows")
    stars, _ = find_stars(img, 5)
    pk_ = max((s[3] for s in stars), default=0)
    print(f"brightest star peak {pk_:.0f} ADU: {'PASS' if pk_ < 230 else 'FAIL (dim further)'}")
    log({"kind": "gate", "peak": pk_, "pass": pk_ < 230, "dark": False})


def cmd_step1(a):
    need_cap("on", "for step 1 (ISP register set, dark frames)")
    E = exp_lines(25) * LINE_S
    ep = exp_pokes(25)
    A_ = pk(ISP["A"])
    sets = {"A": A_, "B": pk(ISP["B"]),
            "C": [p for p in A_ if p[0] != "5000"] + [("5000", "02")],
            "D": [p for p in A_ if p[0] != "5000"] + [("5000", "04")], "plain": []}
    res = {}
    for name, p in sets.items():
        print(f"== step1 {name}: {p}")
        st = shot("S1-" + name, 25, 4, 2, ep + p, true_exp=E, note="step1")
        if A.dry or not st["_ok"]:
            continue
        s = frame_stats(first_frame(st, f"S1-{name}.fits"))
        res[name] = s
        print(f"  {name}: black {s['black']:.1f} sigma {s['sigma']} hot {s['hot']} blobs {s['blobs']}")
        log({"kind": "step1", "set": name, **s})
    ok = {k: v for k, v in res.items() if abs(v["black"] - 67) <= 1}
    if ok:
        w = min(ok, key=lambda k: ok[k]["hot"])
        print(f"winner (fewest hot at black 67+-1): {w}  (hot {ok[w]['hot']})")


def cmd_warm(a):
    need_cap("off", "(any cap state works for warm-up, but keep the rig state of the lights)")
    t0, hist, i = time.time(), [], 0
    while time.time() - t0 < a.minutes * 60:
        i += 1
        st = shot(f"W-{i:03d}", 10, 4, 3, isp_pokes() + exp_pokes(10), true_exp=exp_lines(10) * LINE_S, note="warm")
        if A.dry:
            return
        now = time.time()
        hist.append((now, st.get("chipC")))
        win = [c for t, c in hist if now - t <= a.window * 60 and c is not None]
        span = now - hist[0][0]
        print(f"  warm: T {st.get('chipC')} C, window range {max(win) - min(win):.2f} C over {span / 60:.1f} min" if win else "")
        if win and span >= a.window * 60 * 0.9 and max(win) - min(win) < 1:
            print("warm: die temperature settled (< 1 C in the window)"); return
    print("warm: time is up")


def gains():
    return [int(g) for g in A.gains.split(",")]


def grid_pairs():
    """Every exposure x gain pair, interleaved (x1 10 s, x2 20 s, x4 25 s, x2 10 s, ...): a Latin-square walk."""
    G = gains()
    return [(EXPS[j], G[(j + k) % len(G)]) for k in range(len(G)) for j in range(len(EXPS))]


def cmd_lights(a):
    need_cap("off", "for the lights")
    done = done_tags()
    for E, g in grid_pairs():
        for s, n in enumerate((20, 20, 10), 1):
            tag = f"L-e{E}-g{g}-s{s}"
            if tag in done:
                print("skip (done)", tag); continue
            shot(tag, E, g, n, isp_pokes() + exp_pokes(E), true_exp=exp_lines(E) * LINE_S, note="light")


def cmd_darks(a):
    need_cap("on", "for the darks (check for light leaks)")
    done = done_tags()
    for E, g in grid_pairs():
        tag = f"D-e{E}-g{g}-s1"
        if tag in done:
            print("skip (done)", tag); continue
        st = shot(tag, E, g, 10, isp_pokes() + exp_pokes(E), true_exp=exp_lines(E) * LINE_S, note="dark")
        if A.dry or not st["_ok"]:
            continue
        img = first_frame(st, tag + "-first.fits")
        n = find_stars(img, 0)[1]
        if n:
            bar = "!" * 70
            print(f"{bar}\n!! {tag}: {n} star-like blob(s) in a capped dark: THE CAP LEAKS. Fix it, delete the frames, rerun.\n{bar}")
            log({"kind": "leak", "tag": tag, "blobs": n})


def cmd_bias(a):
    need_cap("on", "for the bias frames")
    done = done_tags()
    for g in gains():
        tag = f"B-g{g}"
        if tag not in done:
            shot(tag, 0.01, g, 20, isp_pokes(), note="bias")


def cmd_beyond(a):
    need_cap("off", "(star field for the long exposures)")
    base = [("380C", "1F"), ("380D", "FF"), ("380E", "7F"), ("380F", "FF")]
    e1 = [("3500", "0F"), ("3501", "FF"), ("3502", "F0")]
    e2 = [("3500", "0C"), ("3501", "00"), ("3502", "00")]
    one = [("3500", "00"), ("3501", "00"), ("3502", "10")]       # bias: a single line
    sets = [("hts-vts-max", base + e1), ("night-mode", base + e1 + [("3A00", "7C")]),
            ("extra-7FFF", base + e2 + [("350C", "7F"), ("350D", "FF")]),
            ("extra-FFFF", base + e2 + [("350C", "FF"), ("350D", "FF")])]
    ref = None
    for k, (name, p) in enumerate(sets, 1):
        print(f"== beyond {name}")
        # exp <= 53 (the Link's limit), frame = the real frame length (sizes the Link's frame timeout), true_exp = the 26.8 s the plan names
        fl = frame_s(p)
        st = shot(f"BY{k}-{name}"[:24], min(fl, 53), 4, 1, isp_pokes() + p, true_exp=26.8, note="beyond", frame=fl)
        # the bias keeps the timing pokes (black level under the same readout, subtracted from the long frame) with one exposure line
        bias_p = [q for q in p if q[0] not in ("3500", "3501", "3502")] + one
        fb = frame_s(bias_p)
        bs = shot(f"BY{k}-bias"[:24], min(fb, 53), 4, 1, isp_pokes() + bias_p, true_exp=0.01, note="beyond-bias", frame=fb)
        if A.dry or not (st["_ok"] and bs["_ok"]):
            continue
        f, b = st["files"][0], bs["files"][0]
        sig = f["median"] - b["median"]
        ref = ref or (f["perMs"], sig)
        print(f"  {name}: perMs {f['perMs']}, median {f['median']} - black {b['median']} = {sig}; "
              f"perMs ratio {f['perMs'] / ref[0]:.2f}, signal ratio {sig / ref[1] if ref[1] else float('nan'):.2f} (set 1 = 1), "
              f"bias {'OK' if abs(b['median'] - 67) <= 2 else 'OFF 67'}")
        log({"kind": "beyond", "set": name, "perMs": f["perMs"], "sig": sig, "black": b["median"]})


def reg_sets():
    s = [("base", [])]
    s += [(f"350B={v}", [("350A", "01"), ("350B", v)]) for v in ("00", "40", "80", "C0", "FF")]
    s += [(f"4004={v}", [("4004", v)]) for v in ("02", "06", "08", "0F")]
    s += [(f"4005={v}", [("4005", v)]) for v in ("1A", "00")]
    for r, vs in (("3708", ("21", "64", "66")), ("3709", ("12", "52")), ("3612", ("29", "4B")), ("3618", ("00", "04")),
                  ("3633", ("12", "23")), ("3630", ("2E", "36")), ("3634", ("40", "44"))):
        s += [(f"{r}={v}", [(r, v)]) for v in vs]
    s += [(f"3824={v}", [("3824", v)]) for v in ("01", "02", "04")]
    s += [("FREX", [("3B07", "09"), ("3016", "02"), ("3017", "FF"), ("3709", "10"), ("3B04", "FF"), ("3B05", "FF"),
                    ("3B08", "01")])]
    return s


def cmd_regs(a):
    if a.field:
        need_cap("off", "(star-field frames for the gain-beyond-x8 signal ratio)")
        ref = None
        for i, (name, p) in enumerate([("base", [])] + [(f"350B={v}", [("350A", "01"), ("350B", v)]) for v in ("00", "80", "FF")]):
            img, st = measure(f"RF{i}", 2, 4, p)
            if img is None:
                continue
            fl = [s[2] / 2.0 for s in find_stars(img)[0]]
            m = float(np.median(fl)) if fl else 0.0
            ref = ref or m
            print(f"  field {name}: median flux {m:.0f} ADU/s, ratio to base {m / ref if ref else float('nan'):.2f}")
            log({"kind": "regs-field", "set": name, "flux": m})
        return
    need_cap("on", "for the register experiments")
    for name, p in reg_sets():
        tag = "R-" + name.replace("=", "")
        row = {}
        for kind, exp in (("dark", 9), ("bias", 0.01)):
            st = shot((tag + "-" + kind)[:24], exp, 4, 1, isp_pokes() + p, true_exp=exp, note="regs " + name)
            if A.dry or not st["_ok"]:
                row[kind] = None; continue
            row[kind] = frame_stats(first_frame(st, f"{tag}-{kind}.fits"))
        if not A.dry:
            fm = lambda s: "FAILED" if s is None else f"black {s['black']:.1f} sigma {s['sigma']} hot {s['hot']}"
            print(f"  {name}: dark9s {fm(row['dark'])} | bias {fm(row['bias'])}")
            log({"kind": "regs", "set": name, "pokes": p, **row})


def main():
    global A
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--isp", choices="AB", default="A")
    common.add_argument("--dry", action="store_true")
    common.add_argument("--gains", default="1,2,4", help="grid gains for lights, darks, bias (x8 is off for now: 1,2,4,8)")
    common.add_argument("--poll", type=float, default=2.0)
    common.add_argument("--tscale", type=float, default=1.0, help="scales the shot timeout (tests)")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    for name, fn, extra in (("cap", cmd_cap, [("state", {"choices": ["on", "off"]})]),
                            ("meter", cmd_meter, [("--ref", {"action": "store_true"})]),
                            ("step1", cmd_step1, []), ("gate", cmd_gate, []),
                            ("warm", cmd_warm, [("--minutes", {"type": float, "default": 15}),
                                                ("--window", {"type": float, "default": 5})]),
                            ("lights", cmd_lights, []), ("darks", cmd_darks, []), ("bias", cmd_bias, []),
                            ("beyond", cmd_beyond, []), ("regs", cmd_regs, [("--field", {"action": "store_true"})]),
                            ("status", cmd_status, [])):
        p = sp.add_parser(name, parents=[common])
        for n, kw in extra:
            p.add_argument(n, **kw)
        p.set_defaults(fn=fn)
    A = ap.parse_args()
    load_cfg()
    print(f"LINK {CFG['LINK']}  OUT {CFG['OUT']}  isp {A.isp}: {ISP[A.isp]}" + ("  DRY" if A.dry else ""))
    A.fn(A)
    if FAILS:
        print("FAILED shots:", ", ".join(FAILS)); sys.exit(1)


if __name__ == "__main__":
    main()
