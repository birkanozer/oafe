"""Synthetic files and a local server for the Compare page's wiki screenshots (docs/wiki/Compare-Images.md): writes a
few made-up star-field FITS files (Link-style headers, a fake site in SITELAT/SITELONG to show it is hidden) and a JPEG
(stars.jpg) into <outdir>, then serves pages/ on http://127.0.0.1:<port>/compare.html until Ctrl-C. Open the files in
a browser, take the pictures, save them as docs/wiki/images/cmp-*.png (the desktop ones by hand).
Usage: compare_shots.py <outdir> [port]. Stdlib only; nothing here is a real image.
Phone shots: compare_shots.py --phone <imagesdir> (BROWSER=<Chrome or Edge>; docs/wiki/images) opens the four files in a
headless browser at 390x844, switches Blink on and writes cmp-04-phone-blink.png, the screen as the phone shows it, then
-2, -3, ... for the rest of the page: each scrolled one screen less OVERLAP px, so nothing is missed and a line cut at
the edge shows whole in the next shot."""
import base64
import functools
import http.server
import json
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
PAGES = os.path.join(HERE, "..", "..", "pages")
W, H = 320, 240
VW, VH, OVERLAP = 390, 844, 40  # the phone screen of a Pages shot (px)


def card(k, v, s=False):
    v = "'%-8s'" % v if s else str(v)
    return ("%-8s= %20s" % (k, v) if not s else "%-8s= %s" % (k, v)).ljust(80).encode()


def fits(path, bitpix, data, cards):
    head = b"".join([card("SIMPLE", "T"), card("BITPIX", bitpix), card("NAXIS", 2), card("NAXIS1", W), card("NAXIS2", H)]
                    + cards + [b"END".ljust(80)])
    head += b" " * (-len(head) % 2880)
    body = b"".join(struct.pack(">f" if bitpix == -32 else ">h", v) for v in data)
    with open(path, "wb") as f:
        f.write(head + body + b"\0" * (-len(body) % 2880))


def field(seed, noise, exp):
    # the same stars every time (seed 7), different noise per frame
    st = random.Random(7)
    stars = [(st.uniform(0, W), st.uniform(0, H), st.uniform(0.2, 1.0) ** 3) for _ in range(60)]
    rnd = random.Random(seed)
    out = []
    for y in range(H):
        for x in range(W):
            v = 0.04 + 0.03 * math.exp(-((x - 160) ** 2 + (y - 110) ** 2) / 6000)
            for sx, sy, a in stars:
                d = (x - sx) ** 2 + (y - sy) ** 2
                if d < 30:
                    v += a * exp * math.exp(-d / 2.5)
            out.append(min(1.0, max(0.0, v + rnd.gauss(0, noise))))
    return out


def make_files(out):
    os.makedirs(out, exist_ok=True)
    common = [card("SWCREATE", "OAFE Link 0.22.0", True), card("BAYERPAT", "RGGB", True), card("OBJECT", "M42", True),
              card("GAIN", 2), card("SITELAT", 12.5), card("SITELONG", 34.5)]  # a made-up place
    # made-up optics and sky cards (as the Link writes them) so the Measures and Benchmark views have rows and matches
    common += [card("APTDIA", 80), card("TELFOCAL", 400), card("FOCALLEN", 400), card("PIXSCALE", 2.0),
               card("INSTRUME", "OAFE camera", True), card("CAMPOS", "prime", True), card("SKYMAG", 20.8),
               card("SKYZP", 24.1), card("SKYMETH", "oafe-sky 1", True), card("SKYALTB", 40)]
    f10 = field(1, 0.025, 1.0)
    fits(os.path.join(out, "M42_10s_x2_001.fits"), 16, [int(v * 127) * 256 for v in f10],
         common + [card("EXPTIME", 10), card("IMAGETYP", "Light Frame", True)])
    f30 = field(2, 0.035, 1.0)
    fits(os.path.join(out, "M42_26s_x2_001.fits"), 16, [int(min(1, v * 1.6) * 127) * 256 for v in f30],
         common + [card("EXPTIME", 26), card("IMAGETYP", "Light Frame", True)])
    stack = [(a + b) / 2 for a, b in zip(field(3, 0.01, 1.0), field(4, 0.01, 1.0))]
    fits(os.path.join(out, "M42_10s_x2_n5_stack.fits"), -32, stack,
         common + [card("EXPTIME", 10), card("STACKCNT", 5)])
    shutil.copy(os.path.join(HERE, "stars.jpg"), os.path.join(out, "M42_stack.jpg"))


def server(port):
    h = functools.partial(http.server.SimpleHTTPRequestHandler, directory=os.path.abspath(PAGES))
    return http.server.ThreadingHTTPServer(("127.0.0.1", port), h)


def phone(images):
    sys.path.insert(0, HERE)
    from cdp import WS
    port, cdp = 8791, 9335
    files = tempfile.mkdtemp(prefix="oafe-cmp-files-")
    prof = tempfile.mkdtemp(prefix="oafe-cmp-prof-")
    srv = server(port)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    proc = subprocess.Popen([os.environ.get("BROWSER", "google-chrome"), "--headless=new", "--disable-gpu", "--no-first-run",
                             "--hide-scrollbars", "--lang=en-US", "--remote-debugging-port=%d" % cdp, "--user-data-dir=" + prof,
                             "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for f in os.listdir(images):  # screens an earlier, longer page left behind
            if f.startswith("cmp-04-phone-blink") and f.endswith(".png"):
                os.remove(os.path.join(images, f))
        make_files(files)
        for _ in range(50):
            try:
                tabs = json.load(urllib.request.urlopen("http://127.0.0.1:%d/json" % cdp))
                break
            except Exception:
                time.sleep(0.2)
        ws = WS(next(t for t in tabs if t["type"] == "page")["webSocketDebuggerUrl"])
        for m in ("Page.enable", "DOM.enable", "Runtime.enable"):
            ws.send(m)
        ws.send("Emulation.setDeviceMetricsOverride", width=VW, height=VH, deviceScaleFactor=1, mobile=True)
        ws.send("Page.navigate", url="http://127.0.0.1:%d/compare.html" % port)
        time.sleep(2)
        root = ws.send("DOM.getDocument")["root"]["nodeId"]
        node = ws.send("DOM.querySelector", nodeId=root, selector="#files")["nodeId"]
        ws.send("DOM.setFileInputFiles", nodeId=node, files=sorted(os.path.join(files, f) for f in os.listdir(files)))
        time.sleep(6)
        ws.js("document.getElementById('bkToggle').click()")
        time.sleep(1)
        h = ws.js("document.documentElement.scrollHeight")
        y = n = 0
        while True:
            ws.js("scrollTo(0, %d)" % y)
            time.sleep(0.4)
            n += 1
            name = "cmp-04-phone-blink%s.png" % ("" if n == 1 else "-%d" % n)
            open(os.path.join(images, name), "wb").write(base64.b64decode(ws.send("Page.captureScreenshot", format="png")["data"]))
            print(name, "page", h, "scrollY", ws.js("scrollY"))
            if y + VH >= h - 1:
                break
            y = min(y + VH - OVERLAP, h - VH)
    finally:
        proc.terminate()
        srv.shutdown()
        shutil.rmtree(prof, ignore_errors=True)
        shutil.rmtree(files, ignore_errors=True)


def main():
    if sys.argv[1] == "--phone":
        return phone(sys.argv[2])
    out = sys.argv[1]
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 8791
    make_files(out)
    print("files in %s; http://127.0.0.1:%d/compare.html" % (out, port))
    server(port).serve_forever()


main()
