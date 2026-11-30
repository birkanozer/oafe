"""Phone page text check: EN and TR hold the same keys, every help key the page uses exists in both, every row of the
firmware settings table has a help text, and no help text is empty or an untranslated copy.
Run: .venv/Scripts/python.exe tools/check_app_text.py   (exit 1 on a problem; unused help keys are only listed)."""
import json
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent
app = root / "app"

TOKEN = re.compile(r'\s+|//[^\n]*|"(?:[^"\\]|\\.)*"|[A-Za-z_]\w*|-?\d+(?:\.\d+)?|[{}\[\]:,]')


def parse(src, lang):
    """TEXT.<lang> as {key: text}; a nested object's keys are joined with a dot, an array stays a list."""
    head = "\n  %s: {" % lang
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
                assert toks[pos[0] + 1] == ":", "text.js: bad syntax near " + k
                pos[0] += 2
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
        return json.loads(t) if t.startswith('"') else t

    flat = {}

    def walk(x, path):
        if isinstance(x, dict):
            for k, v in x.items():
                walk(v, path + [k])
        else:
            flat[".".join(path)] = x

    walk(value(), [])
    return flat


def main():
    src = (app / "text.js").read_text(encoding="utf-8")
    en, tr = parse(src, "en"), parse(src, "tr")
    bad = []
    for k in sorted(set(en) - set(tr)):
        bad.append("missing in TR: " + k)
    for k in sorted(set(tr) - set(en)):
        bad.append("missing in EN: " + k)
    for k in sorted(set(en) & set(tr)):
        if isinstance(en[k], list) and len(en[k]) != len(tr[k]):
            bad.append("list length differs EN %d / TR %d: %s" % (len(en[k]), len(tr[k]), k))
    for lang, d in (("EN", en), ("TR", tr)):
        for k, v in d.items():
            if k.startswith("help_") and (not isinstance(v, str) or not v.strip()):
                bad.append("empty help text %s: %s" % (lang, k))
    for k, v in en.items():
        if k.startswith("help_") and isinstance(v, str) and tr.get(k) == v and re.search(r"[a-z]{4}", v):
            bad.append("help text not translated: " + k)
    used = set()
    for f in [app / "index.html"] + sorted(app.glob("*.js")):
        if f.name != "text.js":
            used |= set(re.findall(r"\bhelp_[A-Za-z0-9_]+", f.read_text(encoding="utf-8")))
    for k in sorted(used):
        if k.endswith("_") or k in ("help_mot_",):
            continue  # a prefix the page builds a key from (settings rows)
        if k not in en or k not in tr:
            bad.append("help key used but not defined: " + k)
    # Settings rows: the page asks help_<key>, else help_mot_<key without the axis prefix> (setup.js).
    cpp = (root / "firmware/robin/src/core/ui/UiSettings.cpp").read_text(encoding="utf-8")
    rowkeys = re.findall(r'^\s*\{[^"\n]*?"([a-z0-9]+)",\s*"[^"]*",\s*(?:SettingGroup::\w+|M)', cpp, re.M)
    if len(rowkeys) < 30:
        bad.append("settings table keys not found in UiSettings.cpp (%d)" % len(rowkeys))
    for k in rowkeys:
        generic = "help_mot_" + re.sub(r"^(ra|dec|az|alt)", "", k)
        if not ("help_" + k in en and "help_" + k in tr) and not (generic in en and generic in tr):
            bad.append("settings row without help text: " + k)
    unused = sorted(k for k in en if k.startswith("help_") and k not in used and not k.startswith("help_mot_")
                    and k[5:] not in rowkeys)
    print("keys EN %d TR %d, help keys %d, used by the page %d, settings rows %d" % (
        len(en), len(tr), sum(k.startswith("help_") for k in en), len(used), len(rowkeys)))
    if unused:
        print("note: help keys no control uses yet: " + ", ".join(unused))
    for b in bad:
        print("FAIL", b)
    return 1 if bad else 0


sys.exit(main())
