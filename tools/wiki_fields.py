"""Writes the generated tables of docs/wiki/Field-Reference.md from the sources, so the reference matches the code:

  - web fields: every element of app/index.html with a help text (data-help) plus the rows the page modules build
    (fillGrid), with the English label, the help text from app/lang/en.js and the input limits from index.html;
  - settings: the firmware settings table (`lcd_render --settings-md`, tools/lcd_render) with each row's help text.

  wiki_fields.py <settings.md from lcd_render>          (tools/lcd_render/render.sh runs it)
Checks that every data-help key has an English text; exits 1 otherwise. Stdlib only.
"""
import re
import sys
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP = ROOT / "app"
WIKI = ROOT / "docs" / "wiki" / "Field-Reference.md"

PAGES = {"status": "Status", "point": "Point", "adjust": "Adjust",
         "camera": "Camera", "images": "Images", "settings": "Settings"}
# Names for the few controls whose label is built by the page (no data-t), and blocks that start a section of their own.
NAMES = {"help_stState": "State (big line)", "help_stFlags": "Synced / Target line",
         "help_adTabs": "Axis tabs", "help_afPlot": "Autofocus curve", "help_pad": "Pad (nine buttons)",
         "help_adHomeAx": "Set home for (axis)",
         "help_plRadius": "Radius", "help_fcOut": "In − / Out +", "help_updVersion": "This Link / latest release",
         "help_sdInfo": "Card size and free space", "help_catInfo": "Catalog on the card",
         "help_sdCheck": "Folder check", "help_gdGraph": "Guide graph", "help_optPresets": "Preset list",
         "help_gdBlApply": "Use as DEC backlash", "help_camMode": "Frame / Live", "help_hist": "Histogram", "help_gdRms": "RMS line", "help_slvUseScale": "Use measured"}
BLOCKS = {"ptConfirm": "Target card",
          "adFocus": "Step: Focus", "suConfirm": "Site confirm", "camAll": "View", "camCtl": "Live video settings", "vsFrame": "Frame settings",
          "apForm": "Own WiFi"}
SKIP = {"plSec"}  # the Planes section: switched off in this build (OAFE_PLANES 0)
# Layers outside the page sections that belong to one page: id -> (page, heading).
LAYERS = {"vset": ("camera", None), "sesAdvBox": ("camera", "Custom session")}
SUBS = {"setup": "Settings > Setup", "mount": "Settings > Mount", "opt": "Settings > Optics",
        "cam": "Settings > Camera", "net": "Settings > Network",
        "sd": "Settings > SD card", "upd": "Settings > Update"}


def load_en():
    text = (APP / "lang" / "en.js").read_text(encoding="utf-8")
    out = {}
    for m in re.finditer(r'(?:^|[,{\s])("?)([A-Za-z_][\w ]*)\1\s*:\s*"((?:[^"\\]|\\.)*)"', text, re.M):
        out.setdefault(m.group(2), m.group(3).replace('\\"', '"').replace("\\n", " "))  # a help text's line breaks
    return out


EN = load_en()


def esc(s):
    return s.replace("|", "\\|").replace("\n", " ")


VOID = ("input", "br", "img", "meta", "link", "line", "polyline")


class Page(HTMLParser):
    """Collects (place, heading, label key, help key, limits) for every data-help element, in page order."""

    def __init__(self):
        super().__init__()
        self.stack = []  # (tag, attrs)
        self.page = self.sub = self.heading = None
        self.rows = []
        self.grids = []  # (place, heading, grid id)
        self.pending_h2 = None

    def handle_starttag(self, tag, a):
        a = dict(a)
        if tag not in VOID:
            self.stack.append((tag, a))
        if tag == "section" and "data-page" in a:
            self.page, self.sub, self.heading = a["data-page"], None, None
        if a.get("id") in LAYERS:
            (self.page, self.heading), self.sub = LAYERS[a["id"]], None
        if tag == "div" and a.get("data-sub") and self.page == "settings":
            self.sub, self.heading = a["data-sub"], None
        if a.get("id") in BLOCKS:
            self.heading = BLOCKS[a["id"]]
        if tag in ("h2", "h3", "summary") and a.get("data-t"):
            self.heading = EN.get(a["data-t"], a["data-t"])
        skipped = any(pa.get("id") in SKIP for _, pa in self.stack)
        if tag == "dl" and a.get("id") and "grid" in a.get("class", "") and not skipped:
            self.grids.append((self.place(), self.heading, a["id"]))
        if "data-help" in a and self.page and not skipped:
            self.rows.append((self.place(), self.heading, self.label(tag, a), a["data-help"], limits(tag, a)))

    def handle_endtag(self, tag):
        if tag in VOID:  # never pushed (<line/> ends itself): popping here would empty the stack
            return
        while self.stack:
            t, pa = self.stack.pop()
            if pa.get("id") in LAYERS:
                self.page = None
            if t == tag:
                break
        if tag == "section":
            self.page = None

    def place(self):
        return SUBS[self.sub] if self.sub else PAGES.get(self.page, self.page)

    def label(self, tag, a):
        if a.get("data-t"):
            return a["data-t"]
        for t, pa in reversed(self.stack):
            if t == "label":
                return pa.get("_span") or ""
        return ""

    def handle_data(self, data):
        pass


def limits(tag, a):
    if tag == "select":
        return "choice"
    if tag != "input":
        return ""
    typ = a.get("type", "text")
    if typ in ("checkbox", "file"):
        return {"checkbox": "on/off", "file": "file"}[typ]
    parts = []
    if "min" in a and "max" in a:
        parts.append("%s to %s" % (a["min"], a["max"]))
    elif "min" in a:
        parts.append("from %s" % a["min"])
    if a.get("step") not in (None, "any"):
        parts.append("step %s" % a["step"])
    if "value" in a:
        parts.append("default %s" % a["value"])
    if "maxlength" in a:
        parts.append("up to %s characters" % a["maxlength"])
    if "minlength" in a:
        parts.append("at least %s" % a["minlength"])
    if a.get("placeholder"):
        parts.append("e.g. %s" % a["placeholder"])
    return ", ".join(parts) or ("number" if typ == "number" else "text")


def label_spans(html):
    """Marks every <label>'s first <span data-t> on the label (HTMLParser sees the span after the control otherwise)."""
    def repl(m):
        span = re.search(r'<span data-t="(\w+)"', m.group(0))
        return m.group(0).replace("<label", '<label _span="%s"' % span.group(1), 1) if span else m.group(0)
    return re.sub(r"<label\b.*?</label>", repl, html, flags=re.S)


def grid_rows(grid):
    """(label key, help key) of the rows a page module builds into dl#grid with fillGrid."""
    for f in sorted(APP.glob("*.js")):
        js = f.read_text(encoding="utf-8")
        call = js.find('fillGrid($("%s")' % grid)
        if call < 0:
            continue
        end = js.find("]);", call) + 3
        prev = js.rfind("fillGrid(", 0, call)
        start = js.rfind("\nfunction ", 0, call) if prev < 0 else js.find("]);", prev) + 3
        start = max(start, js.rfind("\nfunction ", 0, call))
        return re.findall(r'\[t\("(\w+)"\)[^\[\]]*?"(help_\w+)"\]', js[start:end])
    return []


def web_fields():
    p = Page()
    p.feed(label_spans((APP / "index.html").read_text(encoding="utf-8")))
    missing = sorted({k for _, _, _, k, _ in p.rows if k not in EN})
    entries = [(pl, hd, lab, k, lim) for pl, hd, lab, k, lim in p.rows]
    for pl, hd, grid in p.grids:
        for lab, k in grid_rows(grid):
            entries.append((pl, hd, lab, k, "shown"))
            if k not in EN:
                missing.append(k)
    order = list(PAGES.values())[:-1] + list(SUBS.values())
    out = []
    for place in order:
        rows = [e for e in entries if e[0] == place]
        if not rows:
            continue
        out.append("### %s\n" % place)
        out.append("| Field | Section | What it is | Values |")
        out.append("| --- | --- | --- | --- |")
        seen = set()
        for _, hd, lab, k, lim in rows:
            name = NAMES.get(k) or (EN.get(lab) if lab else None)
            if not name:
                base = k[len("help_"):]
                name = EN.get(base, base)
            name = re.sub(r"\s*\{\d\}", "", name)
            if (name, k, hd) in seen:
                continue
            seen.add((name, k, hd))
            out.append("| %s | %s | %s | %s |" % (esc(name), esc(hd or ""), esc(EN.get(k, "")), esc(lim)))
        out.append("")
    return "\n".join(out), missing


def settings_table(md):
    lines = Path(md).read_text(encoding="utf-8").replace("\r\n", "\n").strip().split("\n")
    out = [lines[0] + " What it does |", lines[1] + " --- |"]
    for ln in lines[2:]:
        key = re.match(r"\| `(\w+)`", ln).group(1)
        kind = re.sub(r"^(ra|dec|az|alt)", "", key)
        helptext = EN.get("help_" + key) or EN.get("help_mot_" + kind) or ""
        out.append(ln + " %s |" % esc(helptext))
    return "\n".join(out) + "\n"


def splice(text, name, body):
    start, end = "<!-- generated:%s -->" % name, "<!-- /generated:%s -->" % name
    i, j = text.index(start) + len(start), text.index(end)
    return text[:i] + "\n" + body + text[j:]


def main():
    text = WIKI.read_text(encoding="utf-8")
    web, missing = web_fields()
    text = splice(text, "web-fields", web)
    if len(sys.argv) > 1:
        text = splice(text, "lcd-settings", settings_table(sys.argv[1]))
    WIKI.write_text(text, encoding="utf-8", newline="\n")
    if missing:
        print("help keys without an English text:", ", ".join(missing))
        return 1
    print("Field-Reference.md updated")
    return 0


sys.exit(main())
