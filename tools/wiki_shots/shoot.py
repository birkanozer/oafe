"""Headless Edge or Chrome over CDP: 375 px phone viewport at 2x, English, the clock at 2026-12-01 23:00 UTC+3. Jobs
from jobs.py: navigate, run JS, then capture the viewport or a clip around elements -> <outdir>/web-<name>.png. Prints the
page language, overflowing elements and console errors per job. Stdlib only.
Usage: shoot.py <outdir> <base url> [name-filter]   (BROWSER=<path> picks the browser)
UI audit (not for the wiki): SHOT_AUDIT=1 shoots AUDIT_JOBS (whole pages) for every SHOT_LANGS (default en,tr,fr,de,es)
x SHOT_SIZES (default 375x812,390x844,430x932,360x800) as <name>-<lang>-<width>.png and prints what AUDIT_JS finds:
wider than the screen, tap targets under 44 px, clipped text, "?" buttons that are not round, layers over the dock."""
import base64
import io
import json
import os
import shutil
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
from jobs import JOBS, AUDIT_JOBS  # noqa: E402

EDGE = os.environ.get("BROWSER", r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe")
PORT = int(os.environ.get("CDP_PORT", "9334"))
out, base = sys.argv[1], sys.argv[2]
filt = sys.argv[3] if len(sys.argv) > 3 else ""
AUDIT = os.environ.get("SHOT_AUDIT") == "1"
LANGS = os.environ.get("SHOT_LANGS", "en,tr,fr,de,es" if AUDIT else "en").split(",")
SIZES = [tuple(map(int, x.split("x"))) for x in
         os.environ.get("SHOT_SIZES", "375x812,390x844,430x932,360x800" if AUDIT else "375x812").split(",")]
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

# The audit's checks, run in the page after each job's steps, at the phone's viewport (fixed layers where they sit).
AUDIT_JS = r"""(() => {
  const W = document.documentElement.clientWidth, out = [];
  const vis = (e) => e.getClientRects().length && getComputedStyle(e).visibility !== 'hidden' && !e.closest('[hidden]') &&
    !e.closest('details:not([open]) > :not(summary)'); // a closed <details> box's content still reports boxes
  const id = (e) => e.tagName.toLowerCase() + (e.id ? '#' + e.id : '') + (e.dataset.t ? '[' + e.dataset.t + ']' : '') +
    (e.dataset.k ? '[' + e.dataset.k + ']' : '') + (typeof e.className === 'string' && e.className ? '.' + e.className.split(' ')[0] : '');
  if (document.documentElement.scrollWidth > W + 1) out.push('HSCROLL ' + document.documentElement.scrollWidth);
  const dock = document.querySelector('.dock').getBoundingClientRect();
  for (const e of document.querySelectorAll('button, a, select, input:not([type=checkbox]), summary, .list li')) {
    if (!vis(e)) continue;
    const r = e.getBoundingClientRect();
    if (e.classList.contains('hq')) {
      if (Math.abs(r.width - r.height) > 0.5) out.push('OVAL ' + id(e) + ' ' + Math.round(r.width) + 'x' + Math.round(r.height));
      const ins = -parseFloat(getComputedStyle(e, '::before').top || 0);
      if (r.height + 2 * ins < 43.5) out.push('SMALLHQ ' + id(e) + ' ' + Math.round(r.height + 2 * ins));
      continue;
    }
    if (e.tagName === 'A' && !e.closest('.tabbar') && !e.classList.contains('hbtn')) continue; // links in text
    if (r.height < 43.5 || r.width < 43.5) out.push('SMALL ' + id(e) + ' ' + Math.round(r.width) + 'x' + Math.round(r.height));
    if (r.right > W + 0.5 || r.left < -0.5) out.push('OUT ' + id(e) + ' ' + Math.round(r.left) + '..' + Math.round(r.right));
  }
  for (const e of document.querySelectorAll('button, .tabbar a, h1, h2, dt, dd, label, .list li span, td, th')) {
    if (!vis(e)) continue;
    if (e.scrollWidth > e.clientWidth + 1 && getComputedStyle(e).overflowX !== 'visible')
      out.push('CLIP ' + id(e) + ' ' + e.scrollWidth + '>' + e.clientWidth + ' ' + JSON.stringify(e.textContent.slice(0, 40)));
    else if (e.tagName === 'BUTTON' || e.parentElement.classList.contains('tabbar')) {
      const r = e.getBoundingClientRect(), c = [...e.childNodes].filter(n => n.nodeType === 3 && n.nodeValue.trim());
      if (c.length) { const rg = document.createRange(); rg.selectNodeContents(c[0]); const tr = rg.getBoundingClientRect();
        if (tr.width > r.width + 1) out.push('SPILL ' + id(e) + ' ' + Math.round(tr.width) + '>' + Math.round(r.width) + ' ' + JSON.stringify(e.textContent.slice(0, 40))); }
    }
  }
  // colour: every visible text in the red family (no white, blue, purple) and 4.5:1 on its background (3:1 when disabled)
  const rgb = (c) => (c.match(/[\d.]+/g) || []).map(Number);
  const lum = ([r, g, b]) => [r, g, b].map(v => (v /= 255) <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4)
    .reduce((s, v, i) => s + v * [0.2126, 0.7152, 0.0722][i], 0);
  const bgOf = (e) => { for (; e; e = e.parentElement) { const c = rgb(getComputedStyle(e).backgroundColor); if (c.length && (c[3] ?? 1) > 0.5) return c; } return [0, 0, 0]; };
  const walk = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  for (let n; (n = walk.nextNode());) {
    const e = n.parentElement;
    if (!n.nodeValue.trim() || !e || !vis(e) || e.closest('script,style,option,#loadFail,[inert]')) continue;
    const cs = getComputedStyle(e), c = rgb(cs.color), bg = bgOf(e), dis = e.closest(':disabled, .step:disabled');
    if (c[2] > c[0] || c[1] > c[0] || (c[0] > 200 && c[1] > 150)) out.push('HUE ' + id(e) + ' ' + cs.color);
    let o = 1; for (let q = e; q; q = q.parentElement) o *= +getComputedStyle(q).opacity;
    const fg = c.map((v, i) => i < 3 ? v * o + bg[i] * (1 - o) : v), L1 = lum(fg), L2 = lum(bg);
    const cr = (Math.max(L1, L2) + 0.05) / (Math.min(L1, L2) + 0.05);
    if (cr < (dis ? 3 : 4.5) - 0.05) out.push('CONTRAST ' + id(e) + ' ' + cr.toFixed(2) + (dis ? ' (disabled)' : ''));
  }
  // a "?" after a button sits on the button's line (not wrapped away from it)
  for (const q of document.querySelectorAll('button.hq')) {
    const p = q.previousElementSibling;
    if (!vis(q) || !p || p.tagName !== 'BUTTON' || q.classList.contains('blk')) continue;
    const a = p.getBoundingClientRect(), r = q.getBoundingClientRect();
    if (r.top > a.bottom || r.bottom < a.top) out.push('ORPHAN ' + id(q));
    else if (r.left < a.right && a.width - 44 < 44) out.push('NARROW ' + id(p) + ' ' + Math.round(a.width)); // its own face under 44 px
  }
  // the Point card: above the dock; in landscape not over the catalog
  const pc = document.getElementById('ptConfirm'), pl = document.getElementById('ptList');
  if (pc && vis(pc)) { const r = pc.getBoundingClientRect(), l = pl.getBoundingClientRect();
    if (r.bottom > dock.top + 0.5) out.push('PTCARD under the dock ' + Math.round(r.bottom) + ' > ' + Math.round(dock.top));
    if (innerWidth > innerHeight && r.left < l.right && r.right > l.left && r.height > 0.4 * dock.top) out.push('PTCARD over the catalog ' + Math.round(r.height) + ' of ' + Math.round(dock.top)); }
  // the tab bar under the confirm box: a tap there must not reach a tab
  if (vis(document.getElementById('ask'))) { const a = document.querySelector('.tabbar a').getBoundingClientRect(), h = document.elementFromPoint(a.left + a.width / 2, a.top + a.height / 2);
    if (h && h.closest('.tabbar a') && !h.closest('[inert]')) out.push('TABBAR live under the confirm box'); }
  for (const e of [document.getElementById('helpSheet'), document.querySelector('#ask:not([hidden]) .card'), document.querySelector('#fsView:not([hidden]) .card')]) {
    if (!e || !vis(e)) continue;
    const r = e.getBoundingClientRect();
    if (r.bottom > dock.top + 0.5 || r.top < 0) out.push('LAYER ' + id(e) + ' ' + Math.round(r.top) + '..' + Math.round(r.bottom) + ' dock ' + Math.round(dock.top));
  }
  const last = [...document.querySelectorAll('main section *')].filter(vis).pop();
  if (last) { const room = document.documentElement.scrollHeight - (last.getBoundingClientRect().bottom + scrollY);
    if (room < dock.height - 0.5) out.push('UNDERDOCK ' + id(last) + ' room ' + Math.round(room) + ' dock ' + Math.round(dock.height)); }
  return [...new Set(out)];
})()"""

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
    for lang, (VW, VH), job in [(l, z, j) for l in LANGS for z in SIZES for j in (AUDIT_JOBS if AUDIT else JOBS)]:
        name = job["name"]
        if filt and filt not in name:
            continue
        if job.get("size"):  # one size of its own, shot once per language
            if (VW, VH) != SIZES[0]:
                continue
            VW, VH = job["size"]
        ws.send("Emulation.setDeviceMetricsOverride", width=VW, height=VH, deviceScaleFactor=2, mobile=True)
        for api, body in job.get("mock", {}).items():
            urllib.request.urlopen(base + "/mock?api=" + api + "&json=" + urllib.request.quote(json.dumps(body))).read()
        for cmd, reply in job.get("mock_lx", {}).items():
            urllib.request.urlopen(base + "/mocklx?cmd=" + urllib.request.quote(cmd) + "&reply=" + urllib.request.quote(reply)).read()
        ws.send("Page.navigate", url=base + "/manifest.json")
        time.sleep(0.4)
        ws.js("localStorage.clear(); localStorage.setItem('oae-lang', %r)" % lang)
        ws.events.clear()
        ws.send("Page.navigate", url=base + "/#" + job["page"])
        time.sleep(job.get("wait", 4))
        if job.get("sub"):
            ws.js("document.querySelector('#setTabs [data-sub=%s]').click()" % job["sub"])
            time.sleep(1.5)
        for step in job.get("js", []):
            r = ws.js(step)
            if isinstance(r, str) and r.startswith(("JSERR", "TIMEOUT")):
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
        found = ws.js(AUDIT_JS) if AUDIT else []
        if AUDIT:  # the whole page (the viewport stretched to its height), or the screen for a fixed layer
            path = os.path.join(out, "%s-%s-%d.png" % (name, lang, VW))
            if job.get("full", True) and info["h"] > VH:
                ws.send("Emulation.setDeviceMetricsOverride", width=VW, height=int(info["h"]), deviceScaleFactor=1, mobile=True)
                time.sleep(0.6)
            shot = ws.send("Page.captureScreenshot", format="png")
        elif job.get("clip"):
            clip = ws.js(RECT % json.dumps(job["clip"]))
            if not clip:
                print("%s: CLIP NOT FOUND %s" % (name, job["clip"]))
                continue
            ws.send("Emulation.setDeviceMetricsOverride", width=VW, height=max(VH, int(info["h"])), deviceScaleFactor=2, mobile=True)
            time.sleep(0.6)
            clip = ws.js(RECT % json.dumps(job["clip"]))
            if not clip:  # gone after the resize
                print("%s: CLIP LOST AFTER RESIZE %s" % (name, job["clip"]))
                continue
            shot = ws.send("Page.captureScreenshot", format="png", captureBeyondViewport=True,
                           clip={"x": clip["x"], "y": clip["y"], "width": clip["w"], "height": clip["h"], "scale": 1})
        else:
            shot = ws.send("Page.captureScreenshot", format="png")
        if not AUDIT:
            path = os.path.join(out, "web-%s.png" % name)
        open(path, "wb").write(base64.b64decode(shot["data"]))
        for api in job.get("mock", {}):
            urllib.request.urlopen(base + "/mock?api=" + api).read()
        if job.get("mock_lx"):
            urllib.request.urlopen(base + "/mocklx?clear=1").read()
        urllib.request.urlopen(base + "/mockrun").read()  # an automatic run the job played is forgotten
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
        print("%s: lang=%s w=%d h=%s clip=%s -> %d KB" % (name, info["lang"], VW, info["h"], clip and int(clip["h"]), os.path.getsize(path) // 1024))
        for b in info["bad"]:
            print("   OVERFLOW", b)
        for f in found or []:
            print("   AUDIT", f)
        for m in msgs:
            print("  ", m)
finally:
    # Edge outlives terminate() on Windows (its browser process is not the one started) and each profile grows to
    # hundreds of MB: stop every process on this profile, then delete it.
    proc.terminate()
    if os.name == "nt":
        subprocess.run(["powershell", "-NoProfile", "-Command", "Get-CimInstance Win32_Process -Filter \"Name='%s'\" | "
                        "Where-Object { $_.CommandLine -like '*%s*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force "
                        "-ErrorAction SilentlyContinue }" % (os.path.basename(EDGE), prof)], capture_output=True)
        time.sleep(1)
    shutil.rmtree(prof, ignore_errors=True)
