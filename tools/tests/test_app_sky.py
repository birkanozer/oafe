"""app/images.js skyOfText (the phone's reader of session.txt's `sky:` line, core/Sky skyLine) under node: the function is
cut out of the module (the rest needs a browser). Skipped without node."""
import json
import os
import re
import shutil
import subprocess
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

TEXTS = [
    "id=x\nsky: sqm=20.41 zp=18.32 n=14 rms=0.12 altb=40 flags=moon,floor meth=oafe-sky 1\nend\n",
    "sky: zp=18.31 n=12 flags= err=nodark meth=oafe-sky 1\r\n",
    "sky: flags= err=nosolve meth=oafe-sky 1\nrestack=none\nsky: sqm=19.80 flags= meth=oafe-sky 1\n",  # the last wins
    "sky: sqm=20.41 flags= meth=oafe-sky 2\n",  # another method: not ours
    "sky: sqm=abc flags= meth=oafe-sky 1\n",
    "frames=10\n",
    "",
]


def fns(src, *names):
    """The exported functions, cut out of the module."""
    return "\n".join(re.search(r"^export (function %s\(\w+\) \{.*?^\})" % n, src, re.S | re.M).group(1) for n in names)


ZENITH = (
    "sky: sqm=20.41 zp=18.3 n=14 alt=86 flags=floor utc=20261220T210304Z kind=zenith meth=oafe-sky 1\n"
    "sky: utc=20261220T220100Z kind=zenith flags= err=nosolve meth=oafe-sky 1\r\n"  # meth anywhere, CRLF
    "sky: sqm=19.8 flags=moon,twilight meth=oafe-sky 1 utc=20261220T230000Z kind=zenith\n"
    "sky: sqm=20.0 flags= meth=oafe-sky 2 utc=x\n"  # another method
    "frames=3\n"
)


@unittest.skipUnless(shutil.which("node"), "node not found")
class SkyOfText(unittest.TestCase):
    def test_lines(self):
        with open(os.path.join(ROOT, "app", "images.js"), encoding="utf-8") as f:
            src = f.read()
        fn = fns(src, "skyOfText", "skyOfFields")
        drv = fn + "\nconsole.log(JSON.stringify(%s.map((t) => { const v = skyOfText(t); " \
                   "return v && { ...v, sqm: Number.isFinite(v.sqm) ? v.sqm : null }; })));" % json.dumps(TEXTS)
        got = json.loads(subprocess.run(["node", "-e", drv], check=True, capture_output=True, text=True).stdout)
        self.assertEqual(got, [
            {"sqm": 20.41, "flags": ["moon", "floor"], "err": ""},
            {"sqm": None, "flags": [], "err": "nodark"},
            {"sqm": 19.8, "flags": [], "err": ""},
            None,
            {"sqm": None, "flags": [], "err": ""},
            None,
            None,
        ])

    def test_zenith_file(self):
        with open(os.path.join(ROOT, "app", "images.js"), encoding="utf-8") as f:
            src = f.read()
        drv = fns(src, "skyOfFields", "zenithOfText") + "\nconsole.log(JSON.stringify([zenithOfText(%s), zenithOfText(\"\"), " \
              "skyOfFields({ sqm: 20.4, flags: [\"moon\"] }), skyOfFields({ sqm: null, flags: \"\", err: \"nocat\" })]));" % json.dumps(ZENITH)
        got = json.loads(subprocess.run(["node", "-e", drv], check=True, capture_output=True, text=True).stdout)
        self.assertEqual(got[0], [
            {"sqm": 20.41, "flags": ["floor"], "err": "", "utc": "20261220T210304Z"},
            {"sqm": None, "flags": [], "err": "nosolve", "utc": "20261220T220100Z"},
            {"sqm": 19.8, "flags": ["moon", "twilight"], "err": "", "utc": "20261220T230000Z"},
        ])
        self.assertEqual(got[1], [])
        self.assertEqual(got[2], {"sqm": 20.4, "flags": ["moon"], "err": ""})
        self.assertEqual(got[3], {"sqm": None, "flags": [], "err": "nocat"})


if __name__ == "__main__":
    unittest.main()
