"""Headless Edge or Chrome over CDP: 375 px phone viewport at 2x, English, the clock at 2026-12-01 23:00 UTC+3. Jobs
from jobs.py: navigate, run JS, then capture the viewport or a clip around elements -> <outdir>/web-<name>.png. Prints the
page language, overflowing elements and console errors per job. Stdlib only.
Usage: shoot.py <outdir> <base url> [name-filter]   (BROWSER=<path> picks the browser)"""
import base64
import io
import json
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request

sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from jobs import JOBS  # noqa: E402

EDGE = os.environ.get("BROWSER", r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe")
PORT = 9334
out, base = sys.argv[1], sys.argv[2]
filt = sys.argv[3] if len(sys.argv) > 3 else ""
prof = tempfile.mkdtemp(prefix="oafe-shots-")
proc = subprocess.Popen([EDGE, "--headless=new", "--disable-gpu", "--no-first-run", "--hide-scrollbars", "--lang=en-US",
                         "--remote-debugging-port=%d" % PORT, "--user-data-dir=" + prof, "about:blank"],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


class WS:
    def __init__(self, url):
        host, path = url[len("ws://"):].split("/", 1)
        h, p = host.split(":")
        self.s = socket.create_connection((h, int(p)))
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(("GET /%s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (path, host, key)).encode())
        buf = b""
        while b"\r\n\r\n" not in buf:
            buf += self.s.recv(1)
        self.n = 0
        self.events = []

    def recvn(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise EOFError
            b += c
        return b

    def send(self, method, **params):
        self.n += 1
        data = json.dumps({"id": self.n, "method": method, "params": params}).encode()
        mask = os.urandom(4)
        ln = len(data)
        hdr = bytes([0x81]) + (bytes([0x80 | ln]) if ln < 126 else bytes([0x80 | 126]) + struct.pack(">H", ln) if ln < 65536
                               else bytes([0x80 | 127]) + struct.pack(">Q", ln))
        self.s.sendall(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))
        while True:
            m = self.recv()
            if m.get("id") == self.n:
                if "error" in m:
                    raise RuntimeError(m["error"])
                return m.get("result", {})
            self.events.append(m)

    def recv(self):
        data = b""
        while True:
            h = self.recvn(2)
            ln = h[1] & 127
            if ln == 126:
                ln = struct.unpack(">H", self.recvn(2))[0]
            elif ln == 127:
                ln = struct.unpack(">Q", self.recvn(8))[0]
            data += self.recvn(ln)
            if h[0] & 0x80:
                return json.loads(data)

    def js(self, expr):
        r = self.send("Runtime.evaluate", expression=expr, returnByValue=True, awaitPromise=True)
        if "exceptionDetails" in r:
            return "JSERR " + json.dumps(r["exceptionDetails"])[:300]
        return r["result"].get("value")


RECT = """(sel => {
  const els = sel.split('|').flatMap(s => [...document.querySelectorAll(s)]).filter(e => e.getClientRects().length);
  if (!els.length) return null;
  let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
  for (const e of els) { const r = e.getBoundingClientRect(); x0 = Math.min(x0, r.left); y0 = Math.min(y0, r.top + scrollY);
    x1 = Math.max(x1, r.right); y1 = Math.max(y1, r.bottom + scrollY); }
  return {x: 0, y: Math.max(0, y0 - 8), w: document.documentElement.clientWidth, h: y1 - y0 + 16};
})(%s)"""

try:
    for _ in range(50):
        try:
            tabs = json.load(urllib.request.urlopen("http://127.0.0.1:%d/json" % PORT))
            break
        except Exception:
            time.sleep(0.2)
    page = next(t for t in tabs if t["type"] == "page")
    ws = WS(page["webSocketDebuggerUrl"])
    for m in ("Page.enable", "Runtime.enable", "Log.enable"):
        ws.send(m)
    ws.send("Emulation.setDeviceMetricsOverride", width=375, height=812, deviceScaleFactor=2, mobile=True)
    ws.send("Emulation.setTimezoneOverride", timezoneId="Europe/Istanbul")
    ws.send("Page.addScriptToEvaluateOnNewDocument", source="""(() => {
      const off = %s, D = Date;
      class FD extends D { constructor(...a) { if (a.length) super(...a); else super(D.now() + off); } static now() { return D.now() + off; } }
      window.Date = FD; })()""" % urllib.request.urlopen(base + "/fake").read().decode())
    ws.send("Emulation.setEmulatedMedia", features=[{"name": "prefers-color-scheme", "value": "dark"}])
    for job in JOBS:
        name = job["name"]
        if filt and filt not in name:
            continue
        ws.send("Emulation.setDeviceMetricsOverride", width=375, height=812, deviceScaleFactor=2, mobile=True)
        for api, body in job.get("mock", {}).items():
            urllib.request.urlopen(base + "/mock?api=" + api + "&json=" + urllib.request.quote(json.dumps(body))).read()
        for cmd, reply in job.get("mock_lx", {}).items():
            urllib.request.urlopen(base + "/mocklx?cmd=" + urllib.request.quote(cmd) + "&reply=" + urllib.request.quote(reply)).read()
        ws.send("Page.navigate", url=base + "/manifest.json")
        time.sleep(0.4)
        ws.js("localStorage.clear(); localStorage.setItem('oae-lang', 'en')")
        ws.events.clear()
        ws.send("Page.navigate", url=base + "/#" + job["page"])
        time.sleep(job.get("wait", 4))
        if job.get("sub"):
            ws.js("document.querySelector('#setTabs [data-sub=%s]').click()" % job["sub"])
            time.sleep(1.5)
        for step in job.get("js", []):
            r = ws.js(step)
            if isinstance(r, str) and r.startswith("JSERR"):
                print("  ", name, r)
            time.sleep(job.get("step_wait", 1.0))
        info = ws.js("""(() => { const W = document.documentElement.clientWidth, bad = [];
          for (const e of document.querySelectorAll('body *')) {
            if (!e.getClientRects().length) continue;
            const r = e.getBoundingClientRect();
            if (r.right > W + 0.5 && r.width) bad.push(e.tagName + '#' + e.id + ' ' + Math.round(r.right));
          }
          return {lang: document.documentElement.lang, W, h: document.documentElement.scrollHeight, bad: bad.slice(0, 8)}; })()""")
        clip = None
        if job.get("clip"):
            clip = ws.js(RECT % json.dumps(job["clip"]))
            if not clip:
                print("%s: CLIP NOT FOUND %s" % (name, job["clip"]))
                continue
            ws.send("Emulation.setDeviceMetricsOverride", width=375, height=max(812, int(info["h"])), deviceScaleFactor=2, mobile=True)
            time.sleep(0.6)
            clip = ws.js(RECT % json.dumps(job["clip"]))
            shot = ws.send("Page.captureScreenshot", format="png", captureBeyondViewport=True,
                           clip={"x": clip["x"], "y": clip["y"], "width": clip["w"], "height": clip["h"], "scale": 1})
        else:
            shot = ws.send("Page.captureScreenshot", format="png")
        path = os.path.join(out, "web-%s.png" % name)
        open(path, "wb").write(base64.b64decode(shot["data"]))
        for api in job.get("mock", {}):
            urllib.request.urlopen(base + "/mock?api=" + api).read()
        if job.get("mock_lx"):
            urllib.request.urlopen(base + "/mocklx?clear=1").read()
        msgs = []
        for e in ws.events:
            p = e.get("params", {})
            if e.get("method") == "Runtime.exceptionThrown":
                d = p["exceptionDetails"]
                msgs.append("EXC " + (d.get("exception", {}).get("description") or d.get("text", ""))[:200])
            elif e.get("method") == "Log.entryAdded" and p["entry"]["level"] in ("error", "warning"):
                msgs.append("LOG %s %s" % (p["entry"]["text"][:150], p["entry"].get("url", "")))
            elif e.get("method") == "Runtime.consoleAPICalled" and p.get("type") in ("error", "warning"):
                msgs.append("CON " + " ".join(str(a.get("value", a.get("description", ""))) for a in p["args"])[:200])
        print("%s: lang=%s h=%s clip=%s -> %d KB" % (name, info["lang"], info["h"], clip and int(clip["h"]), os.path.getsize(path) // 1024))
        for b in info["bad"]:
            print("   OVERFLOW", b)
        for m in msgs:
            print("  ", m)
finally:
    proc.terminate()
