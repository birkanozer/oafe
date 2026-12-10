#!/usr/bin/env python3
"""Mock of the lab build's API for testing run_night.py without a Link (stdlib + numpy).
  mock_link.py [--port 8099] [--fail SUBSTR] [--hang SUBSTR] [--leak]
Cap state: GET /mock/cap?on=1|0. A shot tagged with --fail fails once (then works); one tagged --hang never ends."""
import argparse, json, math, threading, time, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import numpy as np

S = dict(pokes={}, state="idle", shot=None, files=[], done=0, cap=False, imgs={}, failed=set(), t0=time.time())
LK = threading.Lock()
LINE_S = 819.1e-6
STARS = np.random.default_rng(1).uniform([60, 60], [900, 1220], (30, 2))
ARGS = None


def true_exp(q, pokes):
    if "3500" in pokes and "3501" in pokes and "3502" in pokes:
        lines = ((int(pokes["3500"], 16) << 16) | (int(pokes["3501"], 16) << 8) | int(pokes["3502"], 16)) >> 4
        return lines * LINE_S
    return float(q["exp"])


def make_image(sh, idx):
    rng = np.random.default_rng(abs(hash((sh["tag"], idx))) % 2 ** 32)
    p, g, te = sh["pokes"], float(sh["gain"]), sh["te"]
    img = 67 + rng.normal(0, 1.5, (960, 1280)) + 0.02 * te * g
    if (not sh["cap"]) or ARGS.leak:
        yy, xx = np.mgrid[0:960, 0:1280]
        for k, (y, x) in enumerate(STARS):
            amp = 830 * g / 4 * te * (0.4 + 0.6 * (k % 5) / 4) * 0.1 / 7  # peak
            y0, x0 = int(y), int(x)
            img[y0 - 12:y0 + 13, x0 - 12:x0 + 13] += amp * np.exp(-((yy[y0 - 12:y0 + 13, x0 - 12:x0 + 13] - y) ** 2 + (xx[y0 - 12:y0 + 13, x0 - 12:x0 + 13] - x) ** 2) / (2 * 2.5 ** 2))
    hot = 5 if p.get("501F") == "03" and p.get("5000") == "06" else (150 if p.get("501F") == "03" else 300)
    if p.get("5000") == "02": hot = 150
    if p.get("5000") == "04": hot = 100
    if "4300" in p: hot += 2
    r = np.random.default_rng(7)
    img[r.integers(4, 956, hot), r.integers(4, 1276, hot)] += 80
    return np.clip(np.round(img), 0, 255).astype(np.int32)


def fits(a):
    cards = ["SIMPLE  =                    T", "BITPIX  =                   16", "NAXIS   =                    2",
             f"NAXIS1  = {a.shape[1]:>20}", f"NAXIS2  = {a.shape[0]:>20}", "BZERO   =              32768", "BSCALE  =                    1"]
    h = "".join(c.ljust(80) for c in cards) + "END".ljust(80)
    h = h.ljust(-(-len(h) // 2880) * 2880).encode()
    return h + ((a << 8) - 32768).astype(">i2").tobytes()


def run(sh):
    with LK:
        S["state"] = "running"
    for i in range(sh["n"]):
        time.sleep(0.05)
        with LK:
            if S["state"] == "stopped" or S["shot"] is not sh:
                break
        if ARGS.hang and ARGS.hang in sh["tag"]:
            while True:
                time.sleep(1)
                with LK:
                    if S["state"] == "stopped": return
        img = make_image(sh, i + 1)
        name = sh["names"][i]
        with LK:
            S["imgs"][name] = fits(img)
            S["files"].append(dict(name="OAFE/LAB/" + name, saved=True, len=1280 * 960, capMs=int(2000 * sh["te"]) + 100,
                                   gapMs=int(2000 * sh["te"]), perMs=int(1000 * min(sh["te"], 26.8)), saveMs=1300,
                                   mean=float(img.mean()), median=int(np.median(img)), min=int(img.min()), max=int(img.max())))
            S["done"] += 1
    with LK:
        if ARGS.fail and ARGS.fail in sh["tag"] and sh["tag"] not in S["failed"]:
            S["failed"].add(sh["tag"]); sh["error"] = "frame"; S["state"] = "failed"
        elif S["state"] != "stopped":
            S["state"] = "done"


class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def send(self, code, obj, raw=False):
        self._reply = (code, obj, raw)

    def flush(self):
        code, obj, raw = self._reply
        b = obj if raw else json.dumps(obj).encode()
        self.send_response(code); self.send_header("Content-Length", str(len(b))); self.end_headers()
        for i in range(0, len(b), 65536):
            self.wfile.write(b[i:i + 65536])
        self.wfile.flush()

    def handle_any(self, post):
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
        if post and self.headers.get("Origin") != f"http://127.0.0.1:{ARGS.port}":
            self.send(403, {"ok": False}); return self.flush()
        with LK:
            self.handle_locked(u, q, post)
        self.flush()

    def handle_locked(self, u, q, post):
        if True:
            if u.path == "/mock/cap":
                S["cap"] = q.get("on") == "1"; return self.send(200, {"ok": True})
            if u.path == "/api/lab/reg" and post:
                if "clear" in q: S["pokes"] = {}
                items = [x.split(":") for x in q["set"].split(",")] if "set" in q else ([[q["a"], q["v"]]] if "a" in q else [])
                for a, v in items: S["pokes"][a.upper()] = v.upper()
                if len(S["pokes"]) > 48: return self.send(400, {"ok": False})
                return self.send(200, {"ok": True, "live": False, "pokes": [[a, v] for a, v in S["pokes"].items()]})
            if u.path == "/api/lab/reg":
                return self.send(200, {"ok": True, "pokes": S["pokes"]})
            if u.path == "/api/lab/shot" and post:
                if "stop" in q:
                    if S["state"] in ("queued", "running"): S["state"] = "stopped"
                    return self.send(200, {"ok": True})
                if S["state"] in ("queued", "running"): return self.send(409, {"ok": False, "error": "busy"})
                tag, n = q["tag"], int(q["n"])
                if not (1 <= len(tag) <= 24 and all(c.isalnum() or c == "-" for c in tag)): return self.send(400, {"ok": False, "error": "tag"})
                if float(q["exp"]) > 53.6: return self.send(400, {"ok": False, "error": "exp"})      # the Link's limit
                if "frame" in q and not 0 < float(q["frame"]) <= 600: return self.send(400, {"ok": False, "error": "frame"})
                pk = dict(S["pokes"]) if q.get("keep") == "1" else {}
                te = true_exp(q, pk)
                names = [f"{tag}_{q['mode']}_{q['exp']}s_g{q['gain']}_{i + 1:03d}.fits" for i in range(n)]
                sh = dict(tag=tag, n=n, pokes=pk, gain=q["gain"], te=te, cap=S["cap"], names=names, error=None, exp=float(q["exp"]), mode=q["mode"])
                S.update(shot=sh, files=[], done=0, state="queued")
                threading.Thread(target=run, args=(sh,), daemon=True).start()
                return self.send(202, {"ok": True, "files": ["OAFE/LAB/" + x for x in names]})
            if u.path == "/api/lab/shot":
                sh = S["shot"]
                d = {"state": "idle" if not sh else S["state"], "chipC": round(40 + 8 * (1 - math.exp(-(time.time() - S["t0"]) / 6)), 1)}
                if sh:
                    d.update(mode=sh["mode"], tag=sh["tag"], exp=sh["exp"], n=sh["n"], done=S["done"], error=sh["error"], detail="", files=list(S["files"]))
                return self.send(200, d)
            if u.path == "/api/cam/file":
                n = q["path"].rsplit("/", 1)[-1]
                return self.send(200, S["imgs"][n], True) if n in S["imgs"] else self.send(404, {})
        self.send(404, {})

    def do_GET(self): self.handle_any(False)
    def do_POST(self): self.handle_any(True)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8099); ap.add_argument("--fail", default=""); ap.add_argument("--hang", default="")
    ap.add_argument("--leak", action="store_true")
    ARGS = ap.parse_args()
    class Srv(ThreadingHTTPServer):
        allow_reuse_address = False       # Windows would let a second mock share the port
        daemon_threads = True
    Srv(("127.0.0.1", ARGS.port), H).serve_forever()
