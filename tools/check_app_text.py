"""Phone page text check (and the Pages calculator's, pages/lang/, by the same rules). app/lang/en.js is the reference; every other app/lang/<code>.js must have exactly its keys,
no empty text, the same {0}..{9} placeholders, lists of the same length and no sentence left in English. Also: LANGS in
app/text.js names exactly the files in app/lang/, every key the page uses (data-t, data-help, literal t("..."))
exists in en.js, and every row of the firmware settings table has a help text and a row name.
Run: .venv/Scripts/python.exe tools/check_app_text.py   (exit 1 on a problem; unused help keys are only listed).
The files are read as JS object literals with double-quoted strings only (no template or single-quoted strings)."""
import json
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent
app = root / "app"
langdir = app / "lang"

TOKEN = re.compile(r'\s+|//[^\n]*|"(?:[^"\\]|\\.)*"|[A-Za-z_]\w*|-?\d+(?:\.\d+)?|[{}\[\]:,;]|\S')
PLACE = re.compile(r"\{\d\}")


def parse(path):
    """The file's `export default {...}` as {key: text}; a nested object's keys are joined with a dot, a list stays."""
    src = path.read_text(encoding="utf-8")
    head = "export default {"
    if head not in src:
        raise SystemExit("FAIL %s: no 'export default {'" % path.name)
    start = src.index(head) + len(head) - 1
    toks = [m.group(0) for m in TOKEN.finditer(src, start) if not m.group(0).isspace() and not m.group(0).startswith("//")]
    pos = [0]

    def value():
        t = toks[pos[0]]
        pos[0] += 1
        if t == "{":
            d = {}
            while toks[pos[0]] != "}":
                k = toks[pos[0]]
                if toks[pos[0] + 1] != ":":
                    raise SystemExit("FAIL %s: bad syntax near %s" % (path.name, k))
                pos[0] += 2
                k = json.loads(k) if k.startswith('"') else k
                if k in d:
                    raise SystemExit("FAIL %s: %s stands twice" % (path.name, k))
                d[k] = value()
                if toks[pos[0]] == ",":
                    pos[0] += 1
            pos[0] += 1
            return d
        if t == "[":
            a = []
            while toks[pos[0]] != "]":
                a.append(value())
                if toks[pos[0]] == ",":
                    pos[0] += 1
            pos[0] += 1
            return a
        if t.startswith('"'):
            return json.loads(t)
        raise SystemExit("FAIL %s: not a double-quoted string near %r" % (path.name, t))

    flat = {}

    def walk(x, path_):
        if isinstance(x, dict):
            for k, v in x.items():
                walk(v, path_ + [k])
        else:
            flat[".".join(path_)] = x

    walk(value(), [])
    return flat


def sentence(s):
    """Text that is clearly prose (three or more lower-case words; RA, DEC, FITS do not count): an identical copy of it
    is untranslated."""
    return isinstance(s, str) and sum(any(c.islower() for c in w) for w in re.findall(r"[^\W\d_]{2,}", s)) >= 3


def places(v):
    return [sorted(PLACE.findall(x)) for x in v] if isinstance(v, list) else sorted(PLACE.findall(v))


def check_langs(base, langdir_, en, bad, tag=""):
    """Every lang/<code>.js against en.js (keys, empty text, placeholders, lists, untranslated prose) and the LANGS
    registry in base/text.js; returns the key counts."""
    files = {p.stem: p for p in sorted(langdir_.glob("*.js"))}
    m = re.search(r"export const LANGS = \{([^}]*)\}", (base / "text.js").read_text(encoding="utf-8"))
    registry = re.findall(r"(\w+):\s*\"", m.group(1)) if m else []
    if not registry:
        bad.append(tag + "text.js: LANGS not found")
    for c in sorted(set(files) - set(registry)):
        bad.append("%slang/%s.js is not in LANGS (text.js)" % (tag, c))
    for c in sorted(set(registry) - set(files)):
        bad.append("%sLANGS names %s but there is no lang/%s.js" % (tag, c, c))

    for k, v in en.items():
        if (isinstance(v, str) and not v.strip() and k != "sync_idle") or (isinstance(v, list) and not v):
            bad.append(tag + "en: empty text: " + k)
    counts = ["%sen %d" % (tag, len(en))]
    for code, path in files.items():
        if code == "en":
            continue
        d = parse(path)
        code = tag + code
        counts.append("%s %d" % (code, len(d)))
        for k in sorted(set(en) - set(d)):
            bad.append("%s: missing (shows English): %s" % (code, k))
        for k in sorted(set(d) - set(en)):
            bad.append("%s: not in en.js: %s" % (code, k))
        for k in sorted(set(en) & set(d)):
            e, v = en[k], d[k]
            if type(e) is not type(v):
                bad.append("%s: text vs list differs from en: %s" % (code, k))
                continue
            if isinstance(e, list) and len(e) != len(v):
                bad.append("%s: list length %d, en %d: %s" % (code, len(v), len(e), k))
                continue
            if (isinstance(v, str) and not v.strip() and e.strip()) or (isinstance(v, list) and any(
                    not x.strip() and y.strip() for x, y in zip(v, e))):
                bad.append("%s: empty text: %s" % (code, k))
            if places(v) != places(e):
                bad.append("%s: placeholders differ from en (%s): %s" % (code, " ".join(PLACE.findall(str(e))) or "none", k))
            if v == e and (sentence(e) if isinstance(e, str) else any(sentence(x) for x in e)):
                bad.append("%s: not translated (same as en): %s" % (code, k))
    return counts


def main():
    bad = []
    en = parse(langdir / "en.js")
    counts = check_langs(app, langdir, en, bad)

    # The Pages calculator, explainer and compare page (pages/lang/, the same rules) and the keys their pages use.
    pages = root / "pages"
    pen = parse(pages / "lang" / "en.js")
    counts += check_langs(pages, pages / "lang", pen, bad, "pages/")
    for f in sorted(pages.glob("*.html")) + sorted(pages.glob("*.js")):
        if f.name in ("text.js", "sw.js"):
            continue
        s = f.read_text(encoding="utf-8")
        for k in sorted(set(re.findall(r'data-(?:t|ph|title)="([A-Za-z0-9_]+)"', s)) |
                        set(re.findall(r'\bt\("([A-Za-z0-9_]+)"', s))):
            if k not in pen and not any(x.startswith(k + ".") for x in pen):  # a nested object: camNames
                bad.append("key used by pages/%s but not in pages/lang/en.js: %s" % (f.name, k))

    # Keys the page uses.
    used_help, used_t = set(), set()
    for f in [app / "index.html"] + sorted(app.glob("*.js")):
        if f.name == "text.js":
            continue
        s = f.read_text(encoding="utf-8")
        used_help |= set(re.findall(r"\bhelp_[A-Za-z0-9_]+", s))
        used_t |= set(re.findall(r'data-t="([A-Za-z0-9_]+)"', s))
        used_t |= set(re.findall(r'\b(?:t|notify|say)\("([A-Za-z0-9_]+)"', s))  # an alert box's head is a key too
    for k in sorted(used_help | used_t):
        if k.endswith("_"):
            continue  # a prefix the page builds a key from: t("b_" + id), help_mot_ + kind
        if k not in en:
            bad.append("key used by the page but not in en.js: " + k)

    # Settings rows: the page asks help_<key>, else help_mot_<key without the axis prefix> (setup.js); same for row_.
    cpp = (root / "firmware/motus/src/core/ui/UiSettings.cpp").read_text(encoding="utf-8")
    # (not the retired rows: kept in the table for the store, shown nowhere)
    rowkeys = re.findall(r'^\s*\{[^"\n]*?"([a-z0-9]+)",\s*"[^"]*",\s*(?:SettingGroup::(?!Retired)\w+|M)', cpp, re.M)
    if len(rowkeys) < 30:
        bad.append("settings table keys not found in UiSettings.cpp (%d)" % len(rowkeys))
    for k in rowkeys:
        kind = re.sub(r"^(ra|dec|az|alt)", "", k)
        for pre in ("help_", "row_"):
            if pre + k not in en and pre + "mot_" + kind not in en:
                bad.append("settings row without %s text in en.js: %s" % (pre.rstrip("_"), k))
    unused = sorted(k for k in en if k.startswith("help_") and k not in used_help and not k.startswith("help_mot_")
                    and k[5:] not in rowkeys)
    print("keys: %s; help keys %d, used by the page %d, settings rows %d" % (
        ", ".join(counts), sum(k.startswith("help_") for k in en), len(used_help | used_t), len(rowkeys)))
    if unused:
        print("note: help keys no control uses yet: " + ", ".join(unused))
    for b in bad:
        print("FAIL", b)
    return 1 if bad else 0


sys.exit(main())
