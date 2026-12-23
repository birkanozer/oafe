"""Headless Edge or Chrome over CDP: 375 px phone viewport at 2x, English, the clock at 2026-12-01 23:00 UTC+3. Jobs
from jobs.py: navigate, run JS, then capture the phone screen or a clip around elements -> <outdir>/web-<name>.png. A page
shot is the screen as the phone shows it (fixed layers where they sit); a page longer than one screen gets
web-<name>-2.png, -3, ... each scrolled by one usable screen (below the sticky header, above the dock) less OVERLAP px:
no gap, and a line cut at the edge shows whole in the next shot (a job with "one": True keeps its first screen only).
FOLD_REPORT=<file> writes the controls below the first screen of every page shot (an unfiltered run only; it only
reports). Prints the page language, overflowing elements and console errors per job. Stdlib only.
Usage: shoot.py <outdir> <base url> [name-filter]   (BROWSER=<path> picks the browser)
UI audit (not for the wiki): SHOT_AUDIT=1 shoots AUDIT_JOBS (whole pages) for every SHOT_LANGS (default en,tr,fr,de,es)
x SHOT_SIZES (default 375x812,390x844,430x932,360x800) as <name>-<lang>-<width>.png and prints what AUDIT_JS finds:
wider than the screen, tap targets under 44 px, clipped text, "?" buttons that are not round, layers over the dock."""
import base64
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request

sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from cdp import WS  # noqa: E402
from jobs import JOBS, AUDIT_JOBS  # noqa: E402

EDGE = os.environ.get("BROWSER", r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe")
PORT = int(os.environ.get("CDP_PORT", "9334"))
out, base = sys.argv[1], sys.argv[2]
filt = sys.argv[3] if len(sys.argv) > 3 else ""
AUDIT = os.environ.get("SHOT_AUDIT") == "1"
LANGS = os.environ.get("SHOT_LANGS", "en,tr,fr,de,es" if AUDIT else "en").split(",")
SIZES = [tuple(map(int, x.split("x"))) for x in
         os.environ.get("SHOT_SIZES", "375x812,390x844,430x932,360x800" if AUDIT else "375x812").split(",")]
prof = tempfile.mkdtemp(prefix="oac-shots-")
proc = subprocess.Popen([EDGE, "--headless=new", "--disable-gpu", "--no-first-run", "--hide-scrollbars", "--lang=en-US",
                         "--remote-debugging-port=%d" % PORT, "--user-data-dir=" + prof, "about:blank"],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


RECT = """(sel => {
  const els = sel.split('|').flatMap(s => [...document.querySelectorAll(s)]).filter(e => e.getClientRects().length);
  if (!els.length) return null;
  let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
  for (const e of els) { const r = e.getBoundingClientRect(); x0 = Math.min(x0, r.left); y0 = Math.min(y0, r.top + scrollY);
    x1 = Math.max(x1, r.right); y1 = Math.max(y1, r.bottom + scrollY); }
  return {x: 0, y: Math.max(0, y0 - 8), w: document.documentElement.clientWidth, h: y1 - y0 + 16};
})(%s)"""

OVERLAP = 40  # px of the page shown again at the top of the next screen: about one line of text
# The usable part of the screen (below the sticky header, above the dock), whether a layer covers the page, and the
# interactive controls whose top edge is below it (the "?" help buttons only counted; controls in the dock, the header
# and layers are left out).
SCREEN = r"""(() => {
  const hd = document.querySelector('header').getBoundingClientRect(), dk = document.querySelector('.dock').getBoundingClientRect();
  const LAYERS = '.overlay, #vset, #helpSheet, #pickPanel, #alerts .card, #pick', has = (e) => e.getClientRects().length;
  const vis = (e) => has(e) && getComputedStyle(e).visibility !== 'hidden' && !e.closest('[hidden]') &&
    !e.closest('details:not([open]) > :not(summary)');
  const below = [], lists = {};
  let help = 0;
  for (const e of document.querySelectorAll('button, input:not([type=hidden]), select, textarea, summary, a.hbtn, .list li')) {
    if (!vis(e) || e.closest('.dock, header, ' + LAYERS)) continue;
    const y = Math.round(e.getBoundingClientRect().top + scrollY);
    if (y <= dk.top + 0.5) continue;
    if (e.classList.contains('hq')) { help++; continue; }
    if (e.matches('.list li')) { const l = e.closest('.list'), k = l.id || l.className; (lists[k] = lists[k] || {n: 0, y}).n++; continue; }
    const label = ((e.labels && e.labels[0] || e).innerText || e.value || e.placeholder || e.getAttribute('aria-label') || '').trim().replace(/\s+/g, ' ').slice(0, 40);
    below.push({y, id: e.tagName.toLowerCase() + (e.id ? '#' + e.id : '') + (e.dataset.t ? '[' + e.dataset.t + ']' : ''), label});
  }
  return {top: hd.bottom, bottom: dk.top, y: scrollY, h: document.documentElement.scrollHeight, vh: innerHeight,
          layer: [...document.querySelectorAll(LAYERS)].some(has), below, lists, help};
})()"""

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
    fold = []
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
        ws.js("localStorage.clear(); localStorage.setItem('oac-lang', %r)" % lang)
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
            scr = ws.js(SCREEN)
            shot = ws.send("Page.captureScreenshot", format="png")
        if not AUDIT:
            path = os.path.join(out, "web-%s.png" % name)
            for f in os.listdir(out):  # screens an earlier, longer page left behind
                if re.fullmatch(r"web-%s-\d+\.png" % re.escape(name), f):
                    os.remove(os.path.join(out, f))
        open(path, "wb").write(base64.b64decode(shot["data"]))
        more = 0
        if not AUDIT and not clip:  # the rest of a page longer than one screen: one usable screen further each time
            fold.append((name, scr))
            while not scr["layer"] and not job.get("one"):
                if more >= 12:
                    print("   MORE SCREENS NOT SHOT: stopped at the 12-screen cap")
                    break
                y = ws.js("scrollY")
                ws.js("scrollTo(0, %d)" % min(y + scr["bottom"] - scr["top"] - OVERLAP, scr["h"] - scr["vh"]))
                time.sleep(0.4)
                if ws.js("scrollY") <= y + 1:
                    break
                more += 1
                open(os.path.join(out, "web-%s-%d.png" % (name, more + 1)), "wb").write(
                    base64.b64decode(ws.send("Page.captureScreenshot", format="png")["data"]))
                if ws.js("scrollY") + scr["vh"] >= scr["h"] - 1:
                    break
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
        print("%s: lang=%s w=%d h=%s clip=%s screens=%d -> %d KB" % (name, info["lang"], VW, info["h"], clip and int(clip["h"]),
                                                                  1 + more, os.path.getsize(path) // 1024))
        for b in info["bad"]:
            print("   OVERFLOW", b)
        for f in found or []:
            print("   AUDIT", f)
        for m in msgs:
            print("  ", m)
    if os.environ.get("FOLD_REPORT") and fold and not filt:  # a filtered run would overwrite the full report
        lines = ["# Controls below the first screen", "",
                 "Every page shot job (not the close-up clips): the buttons, inputs, selects and summaries whose top edge is below "
                 "the first screen's usable area (above the dock), with the page height and y (px of the page, 375 px wide). "
                 "The \"?\" help buttons are only counted. Generated by tools/wiki_shots/shoot.py; it reports and never fails.", ""]
        for n, sc in fold:
            lines.append("## %s" % n)
            lines.append("page %d px, first screen ends at %d px%s" % (sc["h"], sc["bottom"], ", a layer covers the page" if sc["layer"] else ""))
            if sc["layer"]:  # the controls under a layer are not what the shot shows
                lines += ["- (not listed)", ""]
                continue
            lines += ["- y=%d %s %s" % (b["y"], b["id"], b["label"]) for b in sc["below"]]
            lines += ["- list %s: %d rows, first at y=%d" % (k, v["n"], v["y"]) for k, v in sc["lists"].items()]  # a list is one line
            if not sc["below"] and not sc["lists"]:
                lines.append("- none")
            if sc["help"]:
                lines.append("- (+ %d \"?\" help buttons)" % sc["help"])
            lines.append("")
        os.makedirs(os.path.dirname(os.environ["FOLD_REPORT"]), exist_ok=True)
        open(os.environ["FOLD_REPORT"], "w", encoding="utf-8").write("\n".join(lines))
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
