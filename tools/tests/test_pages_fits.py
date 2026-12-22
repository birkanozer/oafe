"""pages/fits.js and pages/exif.js (the compare page's FITS and JPEG EXIF readers) on synthetic files made here in the
shapes firmware/iris/src/core/Fits.cpp and Exif.cpp write. Needs node (skipped without). No real image is used."""
import json
import os
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = """import { readFileSync } from "node:fs";
import * as F from "./fits.mjs";
import * as E from "./exif.mjs";
const [op, file, opts] = process.argv.slice(2);
const b = readFileSync(file), buf = b.buffer.slice(b.byteOffset, b.byteOffset + b.length);
try {
  if (op === "fits") {
    const r = F.parseFits(buf, opts ? JSON.parse(opts) : undefined);
    const { data, ...image } = r.image;
    console.log(JSON.stringify({ cards: r.cards, image, data: Array.from(data, (v) => (Number.isNaN(v) ? "NaN" : v)),
      exptime: F.card(r.cards, "EXPTIME"), none: F.card(r.cards, "NOPE") ?? "undefined" }));
  } else console.log(JSON.stringify(E.parseJpegExif(buf)));
} catch (e) {
  console.log(JSON.stringify({ error: e.code, fitsError: e instanceof F.FitsError }));
}
"""


def raw(text):
    return text.ljust(80).encode("ascii")


def num(key, v, comment=""):  # as Fits.cpp value(): "%-8.8s= %20s / %s"
    return raw("%-8.8s= %20s / %s" % (key, v, comment))


def txt(key, v, comment=""):  # as Fits.cpp text(): quoted, at least 8 inside
    return raw("%-8.8s= '%-8.68s' / %s" % (key, v, comment))


def fits(cards, data=b"", pad=True):
    head = b"".join(cards) + raw("END")
    head += b" " * (-len(head) % 2880)
    return head + data + (b"\0" * (-len(data) % 2880) if pad else b"")


def image_cards(bitpix, w, h, extra=()):
    return [num("SIMPLE", "T", "FITS standard"), num("BITPIX", bitpix), num("NAXIS", 2), num("NAXIS1", w),
            num("NAXIS2", h), *extra]


# ---- EXIF: an APP1 laid out as Exif.cpp does (TIFF header, IFD0, Exif IFD, GPS IFD) ----
SIZES = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 7: 1}


def ifd_size(entries):
    return 2 + 12 * len(entries) + 4 + sum((len(v) + 1) & ~1 for _, _, _, v in entries if len(v) > 4)


def ifd(entries, at, e):
    out = struct.pack(e + "H", len(entries))
    data, tail = at + 2 + 12 * len(entries) + 4, b""
    for tag, typ, count, v in entries:
        if len(v) <= 4:
            out += struct.pack(e + "HHI", tag, typ, count) + v.ljust(4, b"\0")
        else:
            out += struct.pack(e + "HHII", tag, typ, count, data + len(tail))
            tail += v + (b"\0" if len(v) & 1 else b"")
    return out + struct.pack(e + "I", 0) + tail


def ascii_(tag, s):
    return (tag, 2, len(s) + 1, s.encode() + b"\0")


def short(e, tag, v):
    return (tag, 3, 1, struct.pack(e + "H", v))


def long_(e, tag, v):
    return (tag, 4, 1, struct.pack(e + "I", v))


def rat(e, tag, n, d):
    return (tag, 5, 1, struct.pack(e + "II", n, d))


def jpeg(comment, e="<", gps=False):
    cm = b"ASCII\0\0\0" + comment.encode()
    ex = [rat(e, 0x829A, 10000, 1000), short(e, 0x8827, 400), ascii_(0x9003, "2026:11:29 21:03:04"),
          rat(e, 0x920A, 6000, 10), (0x9286, 7, len(cm), cm), long_(e, 0xA002, 1280), long_(e, 0xA003, 948)]
    g = [(0, 1, 4, bytes([2, 3, 0, 0])), ascii_(1, "N"), (2, 5, 3, struct.pack(e + "6I", 41, 1, 0, 1, 0, 100))]
    i0 = [ascii_(0x010E, "M31, stack of 20"), ascii_(0x010F, "76/700"), ascii_(0x0110, "25 mm x2"), short(e, 0x0112, 1),
          ascii_(0x0131, "OAC Iris 0.22.0"), ascii_(0x0132, "2026:11:29 21:03:04"), long_(e, 0x8769, 0)]
    if gps:
        i0.append(long_(e, 0x8825, 0))
    s0, s1 = ifd_size(i0), ifd_size(ex)
    i0[6] = long_(e, 0x8769, 8 + s0)
    if gps:
        i0[7] = long_(e, 0x8825, 8 + s0 + s1)
    tiff = (b"II" if e == "<" else b"MM") + struct.pack(e + "HI", 42, 8) + ifd(i0, 8, e) + ifd(ex, 8 + s0, e)
    if gps:
        tiff += ifd(g, 8 + s0 + s1, e)
    body = b"Exif\0\0" + tiff
    jfif = b"JFIF\0\1\1\0\0\1\0\1\0\0"
    return (b"\xff\xd8" + b"\xff\xe0" + struct.pack(">H", 2 + len(jfif)) + jfif
            + b"\xff\xe1" + struct.pack(">H", 2 + len(body)) + body + b"\xff\xd9")


COMMENT = "IMAGETYP=LIGHT EXPTIME=10 GAIN=4 STACKCNT=20 BAYERPAT=GRBG OBJCTRA=05 35 17.3 OBJCTDEC=-05 23 28"
EXPECT_EXIF = [("ImageDescription", "M31, stack of 20"), ("Make", "76/700"), ("Model", "25 mm x2"),
               ("Software", "OAC Iris 0.22.0"), ("DateTime", "2026:11:29 21:03:04"), ("ExposureTime", 10),
               ("ISOSpeedRatings", 400), ("DateTimeOriginal", "2026:11:29 21:03:04"), ("FocalLength", 600),
               ("PixelXDimension", 1280), ("PixelYDimension", 948), ("IMAGETYP", "LIGHT"), ("EXPTIME", 10),
               ("GAIN", 4), ("STACKCNT", 20), ("BAYERPAT", "GRBG"), ("OBJCTRA", "05 35 17.3"),
               ("OBJCTDEC", "-05 23 28")]


@unittest.skipUnless(shutil.which("node"), "node not found: the readers cannot run")
class ReadersTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        for m in ("fits", "exif"):
            shutil.copy(os.path.join(ROOT, "pages", m + ".js"), os.path.join(cls.tmp.name, m + ".mjs"))
        with open(os.path.join(cls.tmp.name, "drive.mjs"), "w") as f:
            f.write(DRIVER)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_js(self, op, data, opts=None):
        path = os.path.join(self.tmp.name, "in.bin")
        with open(path, "wb") as f:
            f.write(data)
        args = ["node", "drive.mjs", op, path] + ([json.dumps(opts)] if opts else [])
        return json.loads(subprocess.run(args, cwd=self.tmp.name, check=True, capture_output=True, text=True,
                                         timeout=60).stdout)

    def test_bitpix_values(self):
        vals = [0, 1, 2, 3, 100, 200, 250, 255, 7, 8, 9, 10]
        cases = [(8, ">B", vals, [], vals), (16, ">h", [v - 32768 for v in vals], [num("BZERO", "32768.")], vals),
                 (32, ">i", vals, [num("BSCALE", "2.")], [2 * v for v in vals]), (-32, ">f", [0.5 * v for v in vals], [],
                                                                                [0.5 * v for v in vals]),
                 (-64, ">d", [0.25 * v for v in vals], [], [0.25 * v for v in vals])]
        for bitpix, fmt, stored, extra, want in cases:
            with self.subTest(bitpix=bitpix):
                r = self.run_js("fits", fits(image_cards(bitpix, 4, 3, extra), b"".join(struct.pack(fmt, v) for v in stored)))
                self.assertEqual(r["image"], {"w": 4, "h": 3})
                self.assertEqual(r["data"], want)

    def test_link_frame_cards(self):
        cards = image_cards(16, 2, 2, [
            num("BZERO", "32768.", "unsigned 16-bit"), num("DATAMAX", 65280, "8-bit sensor ADU << 8"),
            num("EXPTIME", "10.", "s"), txt("SWCREATE", "OAC Iris 0.22.0-beta.7"), txt("BAYERPAT", "GRBG", "CFA pattern"),
            txt("ROWORDER", "TOP-DOWN"), raw("HISTORY dark subtracted, k 1.02"), raw("COMMENT optics: 25 mm x2")])
        r = self.run_js("fits", fits(cards, struct.pack(">4h", 0, 1, 2, 3)))
        keys = [c["key"] for c in r["cards"]]
        self.assertEqual(keys, ["SIMPLE", "BITPIX", "NAXIS", "NAXIS1", "NAXIS2", "BZERO", "DATAMAX", "EXPTIME", "SWCREATE",
                                "BAYERPAT", "ROWORDER", "HISTORY", "COMMENT"])
        by = {c["key"]: c for c in r["cards"]}
        self.assertIs(by["SIMPLE"]["value"], True)
        self.assertEqual(by["SWCREATE"]["value"], "OAC Iris 0.22.0-beta.7")
        self.assertEqual(by["BAYERPAT"]["value"], "GRBG")
        self.assertEqual(by["BAYERPAT"]["comment"], "CFA pattern")
        self.assertEqual(by["DATAMAX"]["value"], 65280)
        self.assertEqual(by["HISTORY"]["value"], "dark subtracted, k 1.02")
        self.assertEqual(by["COMMENT"]["value"], "optics: 25 mm x2")
        self.assertEqual(r["exptime"], 10)
        self.assertEqual(r["none"], "undefined")

    def test_multi_block_header(self):
        cards = image_cards(8, 2, 1, [txt("K%d" % i, "v%d" % i) for i in range(40)])
        r = self.run_js("fits", fits(cards, b"\x05\x06"))
        self.assertEqual(r["data"], [5, 6])
        self.assertEqual(r["cards"][-1], {"key": "K39", "value": "v39", "comment": ""})

    def test_truncated(self):
        good = fits(image_cards(16, 2, 2), struct.pack(">4h", 1, 2, 3, 4), pad=False)
        self.assertEqual(self.run_js("fits", good)["data"], [1, 2, 3, 4])
        r = self.run_js("fits", good[:-1])
        self.assertEqual((r["error"], r["fitsError"]), ("short", True))
        self.assertEqual(self.run_js("fits", good[:2880])["error"], "short")  # header without END
        self.assertEqual(self.run_js("fits", good[:1000])["error"], "short")

    def test_not_fits(self):
        self.assertEqual(self.run_js("fits", b"")["error"], "notfits")
        self.assertEqual(self.run_js("fits", b"\xff\xd8\xff\xe0" + bytes(5000))["error"], "notfits")

    def test_bad_bitpix(self):
        self.assertEqual(self.run_js("fits", fits(image_cards(12, 2, 2), bytes(8)))["error"], "bitpix")

    def test_naxis1(self):
        for cards in (image_cards(8, 0, 2), image_cards(8, 2, 2)[:3] + [num("NAXIS2", 2)],
                      [num("SIMPLE", "T"), num("BITPIX", 8), num("NAXIS", 1), num("NAXIS1", 4)],
                      [num("SIMPLE", "T"), num("BITPIX", 8), num("NAXIS", 3), num("NAXIS1", 2), num("NAXIS2", 2),
                       num("NAXIS3", 4)]):
            self.assertEqual(self.run_js("fits", fits(cards, bytes(16)))["error"], "naxis")

    def test_three_planes(self):
        cards = [num("SIMPLE", "T"), num("BITPIX", 8), num("NAXIS", 3), num("NAXIS1", 2), num("NAXIS2", 1),
                 num("NAXIS3", 3)]
        r = self.run_js("fits", fits(cards, bytes(range(6))))
        self.assertEqual(r["image"], {"w": 2, "h": 1, "planes": 3})
        self.assertEqual(r["data"], [0, 1, 2, 3, 4, 5])

    def test_toobig(self):
        data = fits(image_cards(8, 4, 3), bytes(12))
        self.assertEqual(self.run_js("fits", data, {"maxPixels": 10})["error"], "toobig")
        self.assertEqual(len(self.run_js("fits", data, {"maxPixels": 12})["data"]), 12)

    def test_nan_kept(self):
        nan = b"\x7f\xc0\x00\x00"
        r = self.run_js("fits", fits(image_cards(-32, 2, 1), struct.pack(">f", 1.5) + nan))
        self.assertEqual(r["data"], [1.5, "NaN"])

    def test_exif_link_shape(self):
        for e in "<>":
            with self.subTest(order=e):
                got = [(f["key"], f["value"]) for f in self.run_js("jpeg", jpeg(COMMENT, e))["fields"]]
                self.assertEqual(got, EXPECT_EXIF)

    def test_gps_not_returned(self):
        data = jpeg(COMMENT + " SITELAT=41.0 SITELONG=29.0", gps=True)
        self.assertIn(b"SITELAT=41.0", data)
        got = [f["key"] for f in self.run_js("jpeg", data)["fields"]]
        self.assertEqual(got, [k for k, _ in EXPECT_EXIF])
        self.assertFalse([k for k in got if k.startswith("GPS") or k.startswith("SITE")])

    def test_exif_values_with_spaces(self):  # a value runs to the next KEY=; a site value never reaches the table
        c = ("IMAGETYP=LIGHT OBJCTRA=12 30 00 OBJCTDEC=-05 23 28 SKYMAG=20.41 SKYFLAG=moon,floor SKYMETH=oac-sky 1"
             " SITELAT=41.5 SKYALT=43 TELFOCAL=700,SITELONG=29.0 SKYALTB=40 EYEPFL=25")
        got = {f["key"]: f["value"] for f in self.run_js("jpeg", jpeg(c))["fields"]}
        self.assertEqual((got["OBJCTRA"], got["OBJCTDEC"], got["SKYMETH"]), ("12 30 00", "-05 23 28", "oac-sky 1"))
        self.assertEqual((got["SKYMAG"], got["SKYFLAG"], got["TELFOCAL"], got["EYEPFL"]), (20.41, "moon,floor", 700, 25))
        self.assertFalse([k for k in got if k.startswith("SITE")])
        self.assertFalse([v for v in got.values() if "41.5" in str(v) or "29.0" in str(v)])

    def test_fits_site_cards_not_hidden_by_reader(self):  # the page hides them; the reader stays a plain reader
        r = self.run_js("fits", fits(image_cards(8, 1, 1, [num("SITELAT", "41.")]), b"\0"))
        self.assertIn("SITELAT", [c["key"] for c in r["cards"]])

    def test_exif_absent_or_cut(self):
        self.assertEqual(self.run_js("jpeg", b"\xff\xd8\xff\xd9"), {"fields": []})
        self.assertEqual(self.run_js("jpeg", b"not a jpeg"), {"fields": []})
        whole = jpeg(COMMENT)
        for cut in (14, 30, 60, 120, 200):  # a cut file keeps what was read before it, never throws
            r = self.run_js("jpeg", whole[:cut])
            self.assertIn("fields", r)
        self.assertEqual(self.run_js("jpeg", whole[:200])["fields"][0]["key"], "ImageDescription")

    def test_crafted_fits(self):  # untrusted headers: a FitsError with the right code, never another exception
        def cards(**kw):
            base = dict(BITPIX=num("BITPIX", 8), NAXIS=num("NAXIS", 2), NAXIS1=num("NAXIS1", 2), NAXIS2=num("NAXIS2", 2))
            base.update({k: v for k, v in kw.items()})
            return [num("SIMPLE", "T")] + [v for v in base.values() if v]
        big = num("NAXIS1", "1000000000"), num("NAXIS2", "1000000000")
        cases = [
            ("bitpix", cards(BITPIX=txt("BITPIX", "constructor"))),
            ("bitpix", cards(BITPIX=txt("BITPIX", "toString"), NAXIS1=big[0], NAXIS2=big[1])),
            ("bitpix", cards(BITPIX=txt("BITPIX", "16"))),
            ("bitpix", cards(BITPIX=num("BITPIX", "T"))),
            ("short", cards(NAXIS1=big[0], NAXIS2=big[1])),
            ("naxis", cards(NAXIS=num("NAXIS", 0))),
            ("naxis", cards(NAXIS=num("NAXIS", -2))),
            ("naxis", cards(NAXIS1=num("NAXIS1", -3))),
            ("naxis", cards(NAXIS1=num("NAXIS1", "2.5"))),
            ("naxis", cards(NAXIS1=txt("NAXIS1", "2"))),
        ]
        for code, c in cases:
            with self.subTest(code=code, cards=[x[:30] for x in c]):
                self.assertEqual(self.run_js("fits", fits(c, bytes(16)))["error"], code)
        # no END: cut short, or refused after 40 blocks however long the file is
        self.assertEqual(self.run_js("fits", b"".join(cards()).ljust(41 * 2880))["error"], "header")
        self.assertNotIn("error", self.run_js("fits", fits(cards() + [raw("COMMENT")] * 1400, b"\0" * 2880)))
        self.assertEqual(self.run_js("fits", b"".join(cards()).ljust(5760))["error"], "short")
        # a string BZERO/BSCALE is ignored, not turned into NaN pixels
        r = self.run_js("fits", fits(cards(BZERO=txt("BZERO", "abc"), BSCALE=txt("BSCALE", "x")), bytes([1, 2, 3, 4])))
        self.assertEqual(r["data"], [1, 2, 3, 4])
        # a HISTORY card that looks like a value card stays text
        r = self.run_js("fits", fits([*cards(), raw("HISTORY = 'a' / b")], bytes(4)))
        self.assertEqual(r["cards"][-1], {"key": "HISTORY", "value": "= 'a' / b", "comment": ""})

    def test_crafted_exif(self):  # untrusted APP1: a result, never an exception
        good = jpeg(COMMENT)
        app1 = good.index(b"\xff\xe1")
        tiff = app1 + 10
        full = [(f["key"], f["value"]) for f in self.run_js("jpeg", good)["fields"]]
        self.assertEqual(full, EXPECT_EXIF)

        def seg(length):  # an APP1 whose declared length is too short for a TIFF header
            return b"\xff\xd8\xff\xe1" + struct.pack(">H", length) + b"Exif\0\0" + bytes(20) + b"\xff\xd9"

        for length in range(0, 9):
            with self.subTest(length=length):
                self.assertEqual(self.run_js("jpeg", seg(length)), {"fields": []})

        def patched(at, fmt, v):
            b = bytearray(good)
            struct.pack_into(fmt, b, at, v)
            return bytes(b)

        ifd0 = tiff + 8
        cases = {
            "ifd0 offset past block": patched(tiff + 4, "<I", 0x7FFFFFF0),
            "ifd0 offset past block, file longer": patched(tiff + 4, "<I", len(good) - tiff - 2),
            "entry count huge": patched(ifd0, "<H", 0xFFFF),
            "ascii count huge": patched(ifd0 + 2 + 4, "<I", 0xFFFFFFFF),
            "ascii offset past block": patched(ifd0 + 2 + 8, "<I", len(good) - 10),
            "exif pointer past block": patched(ifd0 + 2 + 12 * 6 + 8, "<I", 0xFFFFFF00),
            "bad byte order": good[:tiff] + b"XX" + good[tiff + 2:],
        }
        for name, data in cases.items():
            with self.subTest(name):
                r = self.run_js("jpeg", data)
                self.assertIn("fields", r)
                self.assertFalse([f for f in r["fields"] if f["key"] in ("SITELAT", "SITELONG")])
        # a string outside the APP1 block (JPEG data after it) is not read as text
        self.assertEqual(self.run_js("jpeg", cases["ascii offset past block"] + b"secret" * 50)["fields"][:1], [])
        self.assertEqual(self.run_js("jpeg", cases["bad byte order"]), {"fields": []})

    def test_site_pairs_never_leak(self):  # the page never shows the site, whatever the separator, case or NULs
        for comment in ("EXPTIME=10\0\0\0\0\0\0 SITELAT=41.0 B=2", "GAIN=4,SITELAT=41.0 B=2", "GAIN=4 sitelat=41.0 B=2",
                        "GAIN=4;SiteLong=29.0 B=2", "GAIN=4 SITELAT=41.0\0 SITELONG=29.0 B=2"):
            with self.subTest(comment):
                fields = self.run_js("jpeg", jpeg(comment))["fields"]
                self.assertFalse([f for f in fields if f["key"].upper() in ("SITELAT", "SITELONG")])
                self.assertFalse([f for f in fields if f["key"] in ("EXPTIME", "GAIN", "B")
                                  and ("41" in str(f["value"]) or "29" in str(f["value"]))])
                self.assertEqual([f["value"] for f in fields if f["key"] == "B"], [2])


if __name__ == "__main__":
    unittest.main()
