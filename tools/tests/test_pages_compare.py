"""pages/compare.worker.js (the compare page's Worker: add, set, render, probe, drop) driven through its exported
handle(msg) in node with a fake postMessage, on synthetic FITS made here. Needs node (skipped without). The JPEG path
needs createImageBitmap and OffscreenCanvas (a browser): checked on the page, not here. No real image is used."""
import json
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = r"""
import { readFileSync } from "node:fs";
const sent = [];
globalThis.postMessage = (m) => sent.push(m);
globalThis.ImageData = class { constructor(data, width, height) { Object.assign(this, { data, width, height }); } };
const W = await import("./compare.worker.js");
const file = (n) => { const b = readFileSync(n); return b.buffer.slice(b.byteOffset, b.byteOffset + b.length); };
let id = 0;
const call = async (msg) => { await W.handle({ id: ++id, ...msg }); return sent.at(-1); };
const add = (n, maxPixels = 1e9, maxCost) => call({ op: "add", name: n, buf: file(n), maxPixels, maxCost });
const out = {};

const stack = await add("stack.fits");
out.stack = stack;
out.frame = await add("frame.fits");
out.siteHidden = !JSON.stringify(stack.cards).includes("SITELAT") && !JSON.stringify(stack.cards).includes("SITELONG");
out.probe2 = await call({ op: "probe", x: 0.5, y: 0.5 });
out.big = await add("stack.fits", 100);
out.probeAfterBig = await call({ op: "probe", x: 0.5, y: 0.5 });
out.short = await add("short.fits");
out.afterShort = await add("frame.fits");
out.set = await call({ op: "set", img: out.frame.img, bayer: "RGGB" });
out.flip = await call({ op: "set", img: out.frame.img, flip: !out.frame.flip });
const r = await call({ op: "render", img: stack.img, crop: { x: -8, y: 4, w: 40, h: 20 }, outW: 80, outH: 40,
  stretch: stack.auto });
out.render = { ok: r.ok, w: r.rgba.width, h: r.rgba.height, len: r.rgba.data.length,
  alphaLeft: r.rgba.data[(10 * 80 + 2) * 4 + 3], alphaIn: r.rgba.data[(10 * 80 + 40) * 4 + 3] };
const off = await call({ op: "render", img: stack.img, crop: { x: 500, y: 500, w: 10, h: 10 }, outW: 7, outH: 7,
  stretch: stack.auto });
out.renderOff = { ok: off.ok, len: off.rgba.data.length };
await call({ op: "drop", img: out.afterShort.img });
out.probeAfterDrop = await call({ op: "probe", x: 0.25, y: 0.75 });
out.noImg = await call({ op: "set", img: 999, bayer: "Mono" });
// a JPEG whose SOF0 says 4000 x 3000: refused from the marker, before any decode (node has none)
const sof = Uint8Array.from([0xFF, 0xD8, 0xFF, 0xE0, 0, 4, 0, 0, 0xFF, 0xC0, 0, 17, 8, 0x0B, 0xB8, 0x0F, 0xA0, 3]);
out.bigJpeg = await call({ op: "add", name: "big.jpg", buf: sof.buffer, maxPixels: 6e6 });
// a colour FITS (a mosaic counts 2 per pixel) just over and just at the cost budget
out.costOver = await add("stack.fits", 1e9, 2 * 64 * 48 - 1);
out.costAt = await add("stack.fits", 1e9, 2 * 64 * 48);
console.log(JSON.stringify(out, (k, v) => (typeof v === "number" && !Number.isFinite(v) ? String(v) : v)));
"""


def card(key, v):
    return ("%-8.8s= %20s" % (key, v)).ljust(80).encode("ascii")


def text(key, v):
    return ("%-8.8s= '%-8s'" % (key, v)).ljust(80).encode("ascii")


def fits(cards, data, pad=True):
    head = b"".join(cards) + b"END".ljust(80)
    head += b" " * (-len(head) % 2880)
    return head + data + (b"\0" * (-len(data) % 2880) if pad else b"")


W, H = 64, 48


def link(bitpix, extra=()):
    return [card("SIMPLE", "T"), card("BITPIX", bitpix), card("NAXIS", 2), card("NAXIS1", W), card("NAXIS2", H),
            text("SWCREATE", "OAFE Link 0.22.0"), text("ROWORDER", "TOP-DOWN"), *extra]


@unittest.skipUnless(shutil.which("node"), "node not found: the compare worker tests cannot run")
class CompareWorker(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        n = W * H
        noise = [(i * 7919) % 101 for i in range(n)]
        stack = fits(link(-32, [text("BAYERPAT", "GRBG"), card("SITELAT", 0.5), card("SITELONG", -25.5)]),
                     struct.pack(">%df" % n, *(0.1 + 0.02 * v / 101 for v in noise)))
        frame = fits(link(16, [text("BAYERPAT", "GRBG")]),
                     struct.pack(">%dh" % n, *((25 + v % 13) << 8 for v in noise)))
        with tempfile.TemporaryDirectory() as d:
            for f in ("compare.worker.js", "fits.js", "exif.js", "imgcore.js", "measure.js"):
                shutil.copy(os.path.join(ROOT, "pages", f), os.path.join(d, f))
            for name, data in (("stack.fits", stack), ("frame.fits", frame), ("short.fits", stack[:2880 + 100])):
                with open(os.path.join(d, name), "wb") as f:
                    f.write(data)
            with open(os.path.join(d, "package.json"), "w") as f:
                f.write('{"type": "module"}')
            with open(os.path.join(d, "drive.mjs"), "w") as f:
                f.write(DRIVER)
            cls.j = json.loads(subprocess.run(["node", "drive.mjs"], cwd=d, check=True, capture_output=True,
                                              text=True).stdout)

    def test_add_fits(self):
        s = self.j["stack"]
        self.assertTrue(s["ok"])
        self.assertEqual((s["kind"], s["w"], s["h"], s["ch"], s["unit"], s["cls"]), ("fits", W, H, 3, "adu", "adu"))
        self.assertIsInstance(s["img"], int)
        for k in ("black", "mid", "white"):
            self.assertIsInstance(s["auto"][k], (int, float))
        self.assertLess(s["auto"]["black"], s["auto"]["white"])
        self.assertAlmostEqual(s["stats"]["median"], 255 * 0.11, delta=1)  # mean ADU / 255 read as ADU
        self.assertIn("SWCREATE", [c["key"] for c in s["cards"]])
        self.assertTrue(self.j["siteHidden"])

    def test_add_two_link_linked_cls(self):
        s, f = self.j["stack"], self.j["frame"]
        self.assertTrue(f["ok"])
        self.assertEqual((f["unit"], f["cls"]), ("adu", "adu"))
        self.assertEqual(s["cls"], f["cls"])
        self.assertNotEqual(s["img"], f["img"])
        self.assertAlmostEqual(f["stats"]["median"], 31, delta=3)  # 8-bit ADU << 8 read as ADU

    def test_caps(self):
        self.assertEqual(self.j["big"], {"id": 4, "ok": False, "error": "toobig"})
        self.assertEqual(len(self.j["probeAfterBig"]["per"]), 2)  # the refused file kept nothing
        self.assertEqual(self.j["bigJpeg"]["error"], "toobig")

    def test_cost_cap(self):
        self.assertEqual((self.j["costOver"]["ok"], self.j["costOver"]["error"]), (False, "toobig"))
        self.assertTrue(self.j["costAt"]["ok"])
        self.assertEqual(self.j["costAt"]["cost"], 2 * W * H)
        self.assertEqual(self.j["frame"]["cost"], 2 * W * H)  # a GRBG frame too

    def test_bad_file_named(self):
        self.assertFalse(self.j["short"]["ok"])
        self.assertEqual(self.j["short"]["error"], "short")
        self.assertTrue(self.j["afterShort"]["ok"])

    def test_set(self):
        s = self.j["set"]
        self.assertTrue(s["ok"])
        self.assertEqual((s["w"], s["h"], s["ch"]), (W, H, 3))
        self.assertIn("mid", s["auto"])
        self.assertNotEqual(self.j["flip"]["flip"], self.j["frame"]["flip"])
        self.assertEqual(self.j["noImg"]["ok"], False)

    def test_render_size(self):
        r = self.j["render"]
        self.assertTrue(r["ok"])
        self.assertEqual((r["w"], r["h"], r["len"]), (80, 40, 80 * 40 * 4))
        self.assertEqual(r["alphaLeft"], 0)  # left of the image: nothing drawn
        self.assertEqual(r["alphaIn"], 255)
        self.assertEqual(self.j["renderOff"], {"ok": True, "len": 7 * 7 * 4})

    def test_probe_all(self):
        per = self.j["probe2"]["per"]
        self.assertEqual([p["img"] for p in per], [self.j["stack"]["img"], self.j["frame"]["img"]])
        for p in per:
            self.assertEqual(p["unit"], "adu")
            self.assertEqual(len(p["value"]), 3)
            self.assertIn("bg", p)
            self.assertIn("noise", p)
        self.assertEqual(len(self.j["probeAfterDrop"]["per"]), 2)  # stack, frame (the third one dropped)


if __name__ == "__main__":
    unittest.main()
