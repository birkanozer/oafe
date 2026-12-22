"""Tests for firmware/iris/tools/app_bundle.py (the phone page as Iris serves it: index.html with the bundled script
and the CSS inline, hashed language files, ETags). No node here, so the bundle of the real app/ gets structural checks; the browser check is manual
(firmware/iris/CLAUDE.md).

Run: .venv/Scripts/python.exe -m unittest discover -s tools/tests
"""
import hashlib
import json
import math
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "firmware/iris/tools"))
import app_bundle as B  # noqa: E402
import test_pages_fits as F  # noqa: E402  (FITS file builders)

APP = REPO / "app"
INDEX = '<!doctype html>\n<link rel="stylesheet" href="style.css">\n<script type="module" src="app.js"></script>\n'
FRESH = 'export const PAGE = "@PAGE_FINGERPRINT@";\n'
WORKER_LAST = '__oac_req(typeof WorkerGlobalScope !== "undefined" ? self.oacEntry : "%s");'


def by_path(files):
    return {a["path"]: a for a in files}


def bundle_of(files):
    html = by_path(files)["/index.html"]["raw"].decode("utf-8")
    [b] = re.findall(r'<script type="module">\n(.*?)</script>', html, re.S)
    return b


class RealApp(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files, cls.fp = B.assets(str(APP))
        cls.paths = by_path(cls.files)
        cls.bundle = bundle_of(cls.files)

    def test_every_module_once(self):
        mods = re.findall(r"^" + re.escape(B.MODULE_MARK) + r"(\S+)$", self.bundle, re.M)
        want = sorted(p.relative_to(APP).as_posix() for p in APP.glob("*.js")) + ["lang/en.js"]
        self.assertEqual(sorted(mods), sorted(want))
        self.assertEqual(len(mods), len(set(mods)))
        self.assertEqual(self.bundle.count("__oac_def['"), len(mods))
        self.assertTrue(self.bundle.rstrip().endswith(WORKER_LAST % "app.js"))  # the measuring Worker's entry (m21)

    def test_no_module_syntax_left(self):
        for line in self.bundle.split("\n"):
            self.assertIsNone(re.match(r"^\s*(import|export)\b", line), line)
        self.assertEqual(self.bundle.count("import("), 1)
        self.assertIn("import(__oac_lang[l] + q)", self.bundle)
        self.assertNotIn("@PAGE_FINGERPRINT@", self.bundle)
        self.assertIn('const PAGE = "%s";' % self.fp, self.bundle)
        # brackets balance outside strings would need a parser; the counts are a cheap tripwire
        srcs = [p.read_text(encoding="utf-8") for p in list(APP.glob("*.js")) + [APP / "lang/en.js"]]
        for o, c in ("{}", "()", "[]"):
            self.assertEqual(self.bundle.count(o) - self.bundle.count(c), sum(s.count(o) - s.count(c) for s in srcs))

    def test_info_keys_exist_in_iris(self):
        """Every /api/info key the page reads is one Iris sends (a renamed key would only show as a missing banner)."""
        page = "".join(p.read_text(encoding="utf-8") for p in APP.glob("*.js"))
        sent = (REPO / "firmware/iris/src/net/Http.cpp").read_text(encoding="utf-8")
        for key in set(re.findall(r"\bS\.info\.(\w+)", page)) - {"page"}:
            self.assertIn(f'\\"{key}\\":', sent, key)

    def test_served_files(self):
        names = sorted(self.paths)
        self.assertIn("/index.html", names)
        self.assertIn("/manifest.json", names)
        self.assertIn("/icon-180.png", names)
        self.assertFalse(any(re.fullmatch(r"/[a-z]+\.js", p) for p in names), names)  # no loose modules
        langs = [p for p in names if p.startswith("/lang/")]
        self.assertEqual(sorted(re.sub(r"\.[0-9a-f]{8}\.js$", "", p) for p in langs),
                         ["/lang/de", "/lang/es", "/lang/fr", "/lang/tr"])
        for code, url in re.findall(r'"([a-z]{2})": "\.(/lang/[^"]+)"', self.bundle):
            self.assertIn(url, self.paths, code)
        html = self.paths["/index.html"]["raw"].decode("utf-8")
        # one file: the bundle and the CSS inline, nothing else the page needs at load (no app.*.js, no style.*.css)
        self.assertFalse(any(re.fullmatch(r"/(app|style)\.[0-9a-f]{8}\.(js|css)", p) for p in names), names)
        self.assertNotIn("<script type=\"module\" src=", html)
        self.assertNotIn('<link rel="stylesheet"', html)
        self.assertEqual(html.count('<script type="module">'), 1)
        [css] = re.findall(r"<style>\n(.*?)</style>", html, re.S)
        self.assertEqual(css, (APP / "style.css").read_text(encoding="utf-8"))
        self.assertLess(html.index("window.oacLoad"), html.index('<script type="module">'))  # the watchdog first

    def test_validators(self):
        for a in self.files:
            self.assertRegex(a["etag"], r'^"[0-9a-f]{16}"$')
            immutable = bool(re.search(r"\.[0-9a-f]{8}\.(js|css)$", a["path"]))
            want = B.IMMUTABLE if immutable else B.NO_CACHE if a["path"] == "/index.html" else B.SHELL_MAX_AGE
            self.assertEqual(a["cache"], want, a["path"])
            self.assertEqual(a["etag"], '"%s"' % hashlib.sha256(a["raw"]).hexdigest()[:16], a["path"])  # raw, not gzip
            self.assertEqual(a["gz"][:2], b"\x1f\x8b")
        self.assertRegex(self.fp, r"^[0-9a-f]{16}$")

    def test_deterministic_and_no_paths(self):
        again, fp = B.assets(str(APP))
        self.assertEqual(fp, self.fp)
        self.assertEqual([(a["path"], a["gz"]) for a in again], [(a["path"], a["gz"]) for a in self.files])
        for a in self.files:
            self.assertNotIn(str(REPO).encode("utf-8"), a["raw"])
            self.assertNotIn(REPO.as_posix().encode("utf-8"), a["raw"])


class Synthetic(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name) / "app"
        (self.root / "lang").mkdir(parents=True)
        self.write("index.html", INDEX)
        self.write("style.css", "body{}\n")
        self.write("fresh.js", FRESH)
        self.write("lang/en.js", 'export default {\n  a: "A",\n};\n')
        self.write("lang/tr.js", 'export default {\n  a: "Ä",\n};\n')
        self.write("ui.js", 'export const $ = (id) => id;\nexport function f() { return 1; }\n'
                            'export async function g() {}\nexport class K {}\n')
        self.write("text.js", 'import en from "./lang/en.js";\nexport const T = { en };\n'
                              'export async function load(l) { return (await import("./lang/" + l + ".js")).default; }\n')
        self.write("app.js", 'import { $, f as ff } from "./ui.js"; // names\nimport * as X from "./text.js";\n'
                             'import "./fresh.js";\nconst y = ff() + X.T.en.a;\n')

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, rel, text):
        (self.root / rel).write_text(text, encoding="utf-8", newline="")

    def build(self):
        return B.assets(str(self.root))

    def fails(self, pattern):
        with self.assertRaisesRegex(B.BundleError, pattern):
            self.build()

    def test_forms_rewritten(self):
        files, fp = self.build()
        b = bundle_of(files)
        self.assertIn("const { $, f: ff } = __oac_req('ui.js');", b)
        self.assertIn("const X = __oac_req('text.js');", b)
        self.assertIn("const en = __oac_req('lang/en.js').default;", b)
        self.assertIn("__oac_req('fresh.js');", b)
        self.assertIn("return Object.freeze({ $: $, f: f, g: g, K: K });", b)
        self.assertIn("const __oac_default = {", b)
        self.assertIn("return Object.freeze({ default: __oac_default });", b)
        self.assertIn("import(__oac_lang[l])", b)
        # dependencies are defined before their importers; the entry is required last
        order = re.findall(r"^" + re.escape(B.MODULE_MARK) + r"(\S+)$", b, re.M)
        self.assertEqual(order, ["ui.js", "lang/en.js", "text.js", "fresh.js", "app.js"])
        tr = [a for a in files if a["path"].startswith("/lang/tr.")]
        self.assertEqual(len(tr), 1)
        self.assertIn('"tr": ".%s"' % tr[0]["path"], b)
        self.assertEqual(tr[0]["raw"].decode("utf-8"), 'export default {\n  a: "Ä",\n};\n')
        self.assertFalse(any(a["path"].startswith("/lang/en") for a in files))

    def test_export_let_fails(self):
        self.write("ui.js", "export let $ = 1;\n")
        self.fails("form not understood")

    def test_export_list_fails(self):
        self.write("ui.js", "const $ = 1;\nexport { $ };\n")
        self.fails("form not understood")

    def test_multiline_import_fails(self):
        self.write("app.js", 'import {\n  $,\n} from "./ui.js";\nimport * as X from "./text.js";\nimport "./fresh.js";\n')
        self.fails("form not understood")

    def test_bare_specifier_fails(self):
        self.write("app.js", 'import x from "lodash";\nimport "./fresh.js";\n')
        self.fails("form not understood")

    def test_single_quotes_fail(self):
        self.write("app.js", "import './fresh.js';\n")
        self.fails("form not understood")

    def test_cycle_fails(self):
        self.write("ui.js", 'import { load } from "./text.js";\nexport const $ = 1;\nexport const f = 2;\n')
        self.write("text.js", 'import { $ } from "./ui.js";\nimport en from "./lang/en.js";\nexport const T = { en };\n')
        self.fails("import cycle")

    def test_other_dynamic_import_fails(self):
        self.write("ui.js", 'export const $ = () => import("./x" + 1);\nexport const f = 1;\n')
        self.fails("dynamic import not understood")

    def test_import_meta_fails(self):
        self.write("ui.js", "export const $ = import.meta.url;\nexport const f = 1;\n")
        self.fails("import.meta")

    def test_top_level_await_fails(self):
        self.write("fresh.js", FRESH + "await 1;\n")
        self.fails("top-level await")

    def test_missing_file_fails(self):
        self.write("app.js", 'import "./nope.js";\n')
        self.fails("no such file")

    def test_unimported_module_fails(self):
        self.write("stray.js", "export const s = 1;\n")
        self.fails("neither imported")

    def test_fingerprint_token_needed(self):
        self.write("fresh.js", "export const PAGE = 1;\n")
        self.fails("PAGE_FINGERPRINT")

    def test_language_file_shape(self):
        self.write("lang/tr.js", 'import x from "./en.js";\nexport default {};\n')
        self.fails("language file")

    def test_lang_import_with_query(self):
        self.write("text.js", 'import en from "./lang/en.js";\nexport const T = { en };\n'
                              'export async function load(l, q) { return import("./lang/" + l + ".js" + q); }\n')
        self.assertIn("import(__oac_lang[l] + q)", bundle_of(self.build()[0]))

    def test_several_declarators_fail(self):
        self.write("ui.js", "export const $ = 1, f = 2;\n")
        self.fails("several names")

    def test_several_declarators_multiline_fail(self):
        self.write("ui.js", "export const $ = {\n  a: 1,\n},\n  f = 2;\n")
        self.fails("several names")

    def test_template_comma_then_declarator_fails(self):
        self.write("ui.js", "export const $ = 1;\nexport const f = `x${[1, 2]}y`, g = 1;\n")
        self.fails("several names")  # the template's comma is inside ${}, the one after it is not

    def test_commas_inside_brackets_pass(self):
        self.write("ui.js", 'export const $ = (a, b) => ({ a: 1, b: [2, 3] });\n'
                            'export const f = /[(,]export/.test("import, export") ? `a${[1, 2]}` : \'b\';\n'
                            "// export const nope = 1, x = 2;\n/* import x from 'y'; */\n"
                            "export function g(x, y) { return x / y / 2; }\nexport async function h() { await 1; }\n"
                            "export class K {}\n")
        self.build()

    def test_mid_line_export_fails(self):
        self.write("ui.js", "export const $ = 1; export const f = 2;\n")
        self.fails("form not understood")

    def test_mid_line_import_fails(self):
        self.write("fresh.js", FRESH + 'const z = 1; import "./ui.js";\n')
        self.fails("form not understood")

    def test_missing_named_export_fails(self):
        self.write("app.js", 'import { $, nope } from "./ui.js";\nimport * as X from "./text.js";\nimport "./fresh.js";\n')
        self.fails("does not export 'nope'")

    def test_missing_default_export_fails(self):
        self.write("app.js", 'import U from "./ui.js";\nimport * as X from "./text.js";\nimport "./fresh.js";\n')
        self.fails("does not export 'default'")

    def test_await_in_declaration_fails(self):
        self.write("fresh.js", FRESH + "const x = await Promise.resolve(1);\n")
        self.fails("top-level await")

    def test_await_in_arrow_passes(self):
        self.write("fresh.js", FRESH + "export const h = async () => await 1;\n")
        self.build()

    def test_unterminated_string_fails(self):
        self.write("fresh.js", FRESH + 'const s = "abc;\n')
        self.fails("unterminated string")

    def test_unknown_type_fails(self):
        self.write("notes.txt", "x")
        self.fails("no content type")

    def test_second_external_script_fails(self):
        self.write("index.html", INDEX + '<script src="other.js"></script>\n')
        self.fails("exactly one")

    def test_script_end_in_bundle_fails(self):
        self.write("ui.js", 'export const $ = (id) => id;\nexport const f = 1;\nconst h = "</scr" + "ipt>";\n'
                   'const k = "</SCRIPT>";\n')
        self.fails("cannot be inlined")

    def test_split_script_end_passes(self):
        self.write("ui.js", 'export const $ = (id) => id;\nexport const f = 1;\nconst h = "</scr" + "ipt>";\n')
        self.build()

    def test_comment_open_in_bundle_fails(self):
        self.write("ui.js", 'export const $ = (id) => id;\nexport const f = 1;\nconst k = "<!--";\n')
        self.fails("cannot be inlined")

    def test_style_end_in_css_fails(self):
        self.write("style.css", "body{}\n/* </style> */\n")
        self.fails("cannot be inlined")

    def test_inline_page(self):
        files, _ = self.build()
        html = by_path(files)["/index.html"]["raw"].decode("utf-8")
        self.assertIn("<style>\nbody{}\n</style>", html)
        self.assertIn("__oac_req('app.js');", bundle_of(files))
        self.assertEqual([p for p in sorted(by_path(files)) if not p.startswith("/lang/")], ["/index.html"])

    def test_fingerprint_follows_any_change(self):
        _, fp1 = self.build()
        self.write("style.css", "body{color:red}\n")
        _, fp2 = self.build()
        self.assertNotEqual(fp1, fp2)


    def test_last_line_without_worker(self):
        self.assertTrue(bundle_of(self.build()[0]).rstrip().endswith("\n__oac_req('app.js');"))

    def test_last_line_with_worker(self):
        self.write("measwork.js", "export function startWorker() { return null; }\n")
        self.write("app.js", (self.root / "app.js").read_text() + 'import { startWorker } from "./measwork.js";\n')
        b = bundle_of(self.build()[0])
        self.assertTrue(b.rstrip().endswith("\n" + WORKER_LAST % "app.js"))
        self.assertNotIn("__oac_req('app.js')", b)


def link_stack():
    """A small Iris-style mosaic stack (BITPIX -32, mean ADU / 255) with 30 Gaussian stars, seeded."""
    rnd, w, h = random.Random(7), 256, 192
    d = [(40 + rnd.gauss(0, 3)) / 255 for _ in range(w * h)]
    s = 3 / 2.3548
    for _ in range(30):
        cx, cy, fl = rnd.uniform(12, w - 12), rnd.uniform(12, h - 12), rnd.uniform(300, 560)
        for y in range(int(cy) - 9, int(cy) + 10):
            for x in range(int(cx) - 9, int(cx) + 10):
                d[y * w + x] += fl * math.exp(-((x - cx) ** 2 + (y - cy) ** 2) / (2 * s * s)) / (2 * math.pi * s * s) / 255
    cards = F.image_cards(-32, w, h, [F.txt("SWCREATE", "OAC Iris 0.22"), F.txt("BAYERPAT", "RGGB"),
                                      F.num("EXPTIME", 10), F.num("PIXSCALE", 2.5)])
    return F.fits(cards, struct.pack(">%df" % (w * h), *d))


# The real bundle run as the Worker would: a fake WorkerGlobalScope, `self` capturing postMessage.
WORKER_DRIVER = """
import { readFileSync } from "node:fs";
const text = readFileSync("bundle.js", "utf8"), b = readFileSync("stack.fits"), msgs = [];
const self = { oacEntry: "measwork.js", postMessage: (m) => msgs.push(m) };
new Function("self", "WorkerGlobalScope", text)(self, class {});
const buf = b.buffer.slice(b.byteOffset, b.byteOffset + b.length);
self.onmessage({ data: { id: 5, buf } });
self.onmessage({ data: { id: 6, buf: new ArrayBuffer(64) } });
console.log(JSON.stringify(msgs));
"""


@unittest.skipUnless(shutil.which("node"), "node not found: the Worker test cannot run")
class MeasureWorker(unittest.TestCase):
    def test_bundle_in_a_worker_scope_measures(self):
        files, _ = B.assets(str(APP))
        with tempfile.TemporaryDirectory() as d:
            for name, data in (("bundle.js", bundle_of(files).encode()), ("stack.fits", link_stack()),
                               ("drive.mjs", WORKER_DRIVER.encode())):
                (Path(d) / name).write_bytes(data)
            out = subprocess.run(["node", "drive.mjs"], cwd=d, check=True, capture_output=True, text=True).stdout
        ok, bad = json.loads(out)
        self.assertEqual((ok["id"], ok["ok"]), (5, True))
        self.assertGreater(ok["meas"]["stars"], 10)
        self.assertGreater(ok["meas"]["fwhmPx"], 1)
        self.assertIn("BAYERPAT", [c["key"] for c in ok["cards"]])  # the header comes back too (the sky test's SKYMAG)
        self.assertEqual((bad["id"], bad["ok"], bad["error"]), (6, False, "notfits"))  # no FITS: an error, no throw


if __name__ == "__main__":
    unittest.main()
