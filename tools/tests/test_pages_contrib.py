"""pages/contrib.js (the image database's export and checker) on synthetic files made here in the shapes
firmware/iris/src/core/Fits.cpp and Exif.cpp write. Needs node (skipped without). No real image is used."""
import base64
import json
import os
import re
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

# Runs every item of one call in one process. check: `head` (the whole FITS header) gets 1280x948 float data here, so no
# 5 MB file goes through the pipe; without `head` the item is the export of `src`.
DRIVER = """import { readFileSync } from "node:fs";
import * as C from "./contrib.js";
import { header } from "./fits.js";
const { op, items } = JSON.parse(readFileSync(0, "utf8"));
const bin = (s) => new Uint8Array(Buffer.from(s, "base64")), b64 = (b) => Buffer.from(b).toString("base64");
const N = 1280 * 948 * 4, DATA = new Uint8Array(Math.ceil(N / 2880) * 2880);
for (let i = 0; i < N; i += 4) DATA[i + 1] = i >> 8;
const join = (...p) => new Uint8Array(Buffer.concat(p));
const OPS = {
  band: (x) => C.latBandOf(x),
  lat: (x) => C.latFrom(bin(x)),
  export: (x) => { const r = C.exportFits(bin(x.fits), { typed: x.typed }); return { buf: b64(r.buf), cards: r.cards, errors: r.errors }; },
  cards: (x) => header(bin(x))[0].map((c) => [c.key, c.value]),
  strip: (x) => b64(C.stripJpeg(bin(x))),
  line: (x) => C.attribution(...x),
  name: (x) => C.nameOf(Object.entries(x).map(([key, value]) => ({ key, value })), "u", "abcdef"),
  consts: () => ({ allow: C.ALLOW, cla: C.CLA_VERSION, min: C.MIN_IRIS, raw: C.RAW,
    rules: C.RULES.map((r) => [r.key, r.where, typeof r.need, typeof r.check]) }),
  check: async (x) => {
    let fits = x.fits !== undefined ? bin(x.fits) : x.head ? join(bin(x.head), DATA, bin(x.tail ?? "")) : null;
    let cards = null;
    if (!fits) { const r = C.exportFits(join(bin(x.src), DATA), { typed: x.typed }); fits = r.buf; cards = r.cards; }
    if (x.poke) { fits = new Uint8Array(fits); fits[fits.length - 1] = 1; }
    const jpg = x.rawJpg ? bin(x.jpg) : new Uint8Array(C.stripJpeg(bin(x.jpg)));
    let json = await C.manifestOf({ github: "example-user", credit: "Test Contributor", consent: true, latBand: 40,
      typed: x.typed, fits, jpg, ...x.form });
    if (x.patch) json = Buffer.from(JSON.stringify({ ...JSON.parse(Buffer.from(json)), ...x.patch }, null, 2) + "\\n");
    if (x.sub) json = Buffer.from(Buffer.from(json).toString().replace(x.sub[0], x.sub[1]));
    if (x.json !== undefined) json = bin(x.json);
    if (x.swapJpg) jpg[jpg.length - 5] ^= 1;
    let name = x.name ?? "x";
    if (!x.name) try { name = C.nameOf(header(new Uint8Array(fits).subarray(0, 23040))[0], x.form?.github ?? "example-user", await C.sha256(fits)); } catch {}
    if (x.noName) name = undefined;
    const t = performance.now();
    const r = await C.checkContribution({ fits, jpg, json, name }, { author: x.author ?? "example-user" });
    return { ...r, ms: performance.now() - t, sha: await C.sha256(fits),
      made: cards && C.nameOf(cards, "example-user", await C.sha256(fits)) };
  },
  check1: (x) => C.RULES.find((r) => r.key === x[0]).check(x[1], []),
  junk: async (x) => C.checkContribution(x, x),
};
const out = [];
for (const x of items) {
  try { out.push(await OPS[op](x)); } catch (e) { out.push({ error: e.code ?? String(e.stack) }); }
}
console.log(JSON.stringify(out));
"""


def raw(text):
    return text.ljust(80)[:80].encode("latin-1")


def num(key, v, comment="c"):  # as Fits.cpp value(): "%-8.8s= %20s / %s"
    return raw("%-8.8s= %20s / %s" % (key, v, comment))


def txt(key, v, comment="c"):  # as Fits.cpp text(): quoted, at least 8 inside
    return raw("%-8.8s= '%-8.68s' / %s" % (key, v, comment))


def head(cards):
    h = b"".join(cards) + raw("END")
    return h + b" " * (-len(h) % 2880)


def b64(b):
    return base64.b64encode(b).decode()


# Every card a light stack of Iris can carry (core/Fits.cpp), with the exact site and the full time.
def iris(w=1280, h=948, **kv):
    rows = [("SIMPLE", num, "T"), ("BITPIX", num, "-32"), ("NAXIS", num, "2"), ("NAXIS1", num, w), ("NAXIS2", num, h),
            ("EXPTIME", num, "20."), ("GAIN", num, "2"), ("DATE-OBS", txt, "2027-01-12T21:03:04"), ("OBJECT", txt, "M27"),
            ("OBJCTRA", txt, "19 59 36.3"), ("OBJCTDEC", txt, "+22 43 16"), ("SITELAT", num, "41.3082"),
            ("SITELONG", num, "28.9784"), ("BAYERPAT", txt, "GRBG"), ("ROWORDER", txt, "TOP-DOWN"),
            ("IMAGETYP", txt, "LIGHT"), ("OACVTS", num, "2400"), ("XBINNING", num, "2"), ("YBINNING", num, "2"),
            ("OACMODE", txt, "b2ispB"), ("OACTEMP", txt, "t10"), ("OACBIAS", num, "16.25"), ("CCD-TEMP", num, "11.5"),
            ("OACDIE", num, "44."), ("STACKCNT", num, "30"), ("TELESCOP", txt, "76/700 mm Newtonian"),
            ("APTDIA", num, "76."), ("FOCALLEN", num, "100.8"), ("XPIXSZ", num, "2.8"), ("YPIXSZ", num, "2.8"),
            ("PIXSCALE", num, "5.72958"), ("COMMENT", None, "COMMENT optics: roof at 41.3082 28.9784"),
            ("TELFOCAL", num, "700."), ("EYEPFL", num, "25."), ("EYEPAFOV", num, "50."), ("BARLOW", num, "1."),
            ("CAMLENS", num, "3.6"), ("CAMPOS", txt, "eyepiece"), ("SKYMAG", num, "20.41"), ("SKYZP", num, "18.32"),
            ("SKYNSTAR", num, "14"), ("SKYRMS", num, "0.12"), ("SKYALT", num, "43"), ("SKYFLAG", txt, "moon"),
            ("SKYMETH", txt, "oac-sky 1"), ("INSTRUME", txt, "OAC OV5640"), ("SWCREATE", txt, "OAC Iris 0.24.0"),
            ("HISTORY", None, "HISTORY 2027-01-12T21:03:04 dark t10")]
    kv = {k.replace("_", "-"): v for k, v in kv.items()}
    if kv.get("FOCALLEN"):  # the scale follows, as core/Optics.cpp opticsDerivePreset has it
        kv.setdefault("PIXSCALE", float("%.6G" % (206.264806 * 2.8 / kv["FOCALLEN"])))
    out = []
    for key, how, v in rows:
        if key in kv:
            v = kv.pop(key)
            if v is None:
                continue
            if isinstance(v, bytes):
                out.append(v)
                continue
            how = txt if isinstance(v, str) else num
        out.append(raw(v) if how is None else how(key, v))
    return out + [v if isinstance(v, bytes) else (txt if isinstance(v, str) else num)(k, v) for k, v in kv.items()]


# The design's allow-list (plans/m26-image-db): a card added here is a privacy decision.
ALLOW = """SIMPLE BITPIX NAXIS NAXIS1 NAXIS2 EXPTIME GAIN DATE-OBS OBJECT OBJCTRA OBJCTDEC BAYERPAT ROWORDER IMAGETYP OACVTS
XBINNING YBINNING OACMODE OACTEMP OACBIAS OACDIE STACKCNT TELESCOP APTDIA FOCALLEN XPIXSZ YPIXSZ PIXSCALE TELFOCAL EYEPFL
EYEPAFOV BARLOW CAMLENS CAMPOS SKYMAG SKYZP SKYNSTAR SKYRMS SKYALTB SKYFLAG SKYERR SKYMETH INSTRUME SWCREATE
BENCHVER""".split()

PRIME = dict(CAMPOS="prime", EYEPFL=0, CAMLENS=0, EYEPAFOV=None, FOCALLEN=700)


def seg(marker, body):
    return b"\xff" + bytes([marker]) + struct.pack(">H", len(body) + 2) + body


JFIF = seg(0xE0, b"JFIF\0\x01\x01\0\0\x01\0\x01\0\0")
GPS = seg(0xE1, b"Exif\0\0MM\0*\0\0\0\x08\0\x01\x88\x25\0\x04\0\0\0\x01\0\0\0\x1aGPS SITELAT=41.3082 21:03:04")
DQT, DHT = seg(0xDB, b"\0" + b"\x10" * 64), seg(0xC4, b"\0" + b"\x01" + b"\0" * 15 + b"\x05")
SCAN = b"\x12\xff\x00\x34\xff\xd0\x56\xff\x00"


def sof(w=1280, h=948, marker=0xC0):
    return seg(marker, struct.pack(">BHHB", 8, h, w, 3) + b"\x01\x11\0\x02\x11\0\x03\x11\0")


SOS = seg(0xDA, b"\x03\x01\0\x02\0\x03\0\0\x3f\0") + SCAN
CLEAN = b"\xff\xd8" + JFIF + DQT + sof() + DHT + SOS + b"\xff\xd9"
DIRTY = (b"\xff\xd8" + JFIF + GPS + seg(0xED, b"Photoshop 41.3082") + seg(0xFE, b"roof 28.9784") + DQT + sof() + DHT + SOS +
         GPS + b"\xff\xff\xd9" + b"trailer 41.3082")


@unittest.skipUnless(shutil.which("node"), "node not found: contrib.js cannot run")
class ContribTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        for f in ("contrib.js", "fits.js", "labels.js"):
            shutil.copy(os.path.join(ROOT, "pages", f), cls.tmp.name)
        with open(os.path.join(cls.tmp.name, "package.json"), "w") as f:
            f.write('{"type": "module"}')
        with open(os.path.join(cls.tmp.name, "drive.js"), "w") as f:
            f.write(DRIVER)
        cls.good = cls.exported(iris())

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    @classmethod
    def js(cls, op, *items):
        r = subprocess.run(["node", "drive.js"], input=json.dumps({"op": op, "items": items}), cwd=cls.tmp.name,
                           check=True, capture_output=True, text=True, timeout=120)
        return json.loads(r.stdout)

    # The exported header's cards (END and the padding cut) of a small file with these source cards.
    @classmethod
    def exported(cls, cards, **typed):
        small = [c if c[:6] not in (b"NAXIS1", b"NAXIS2") else num(c[:6].decode(), 2) for c in cards]
        r = cls.js("export", {"fits": b64(head(small) + b"\0" * 2880), "typed": typed})[0]
        if "error" in r:
            raise AssertionError(r)
        h = base64.b64decode(r["buf"])[:-2880]
        out = [h[i:i + 80] for i in range(0, len(h), 80)]
        out = out[:out.index(raw("END"))]
        size = {b"NAXIS1": 1280, b"NAXIS2": 948}
        return [raw("%-8s= %20s" % (c[:6].decode(), size[c[:6]])) if c[:6] in size else c for c in out]

    # {(key, code)} of each contribution; an item is a dict over the good one.
    def errors(self, *items):
        base = {"src": b64(head(iris())), "jpg": b64(DIRTY)}
        res = self.js("check", *[{**base, **i} for i in items])
        for r in res:
            self.assertNotIn("error", r)
            self.assertEqual(r["ok"], not r["errors"])
        return [{(e["key"], e["code"]) for e in r["errors"]} for r in res]

    def src(self, **kv):
        return {"src": b64(head(iris(**kv)))}

    def table(self, rows):  # [(item, expected errors)]
        got = self.errors(*[i for i, _ in rows])
        for (item, want), g in zip(rows, got):
            with self.subTest(want=want, item=str({k: v for k, v in item.items() if len(str(v)) < 300})):
                self.assertEqual(g, want)

    # ---- the export ----
    def test_no_site_value_survives(self):
        cards = iris(OBJECT="SITELAT=41.3082 28.9784", TELESCOP="GPS 41.3082", SKYALTB=43) + [
            num("OBSGEO-B", "41.3082"), num("LAT-OBS", "41.3082"), num("LONG-OBS", "28.9784"), num("sitelat", "41.3082"),
            raw("HIERARCH OAC SITELAT = 41.3082"), raw("CONTINUE  '41.3082 28.9784'"), raw("COMMENT 21:03:04"),
            raw("        41.3082"), num("GAIN", "2", "SITELAT 41.3082"), num("ALT-OBS", "43"), num("SKYALT", "43")]
        out = b"".join(self.exported(cards)).decode("ascii")
        for leak in ("41.3", "28.9", "3082", "9784", "21:03", "T21", "SITE", "OBSGEO", "OBS'", "GPS", "COMMENT", "HISTORY",
                     "HIERARCH", "CONTINUE", "CCD-TEMP", "OBJECT ", "TELESCOP", "  43", "/", "SKYALT "):
            self.assertNotIn(leak, out)
        self.assertIn("DATE-OBS= '2027-01-12'", out)
        self.assertIn("SKYALTB = %20d " % 40, out)

    def test_export_keeps_the_rest(self):
        out = {c[:8].decode().strip(): c[10:].decode().strip() for c in self.good}
        self.assertEqual(out["TELESCOP"], "'76/700 mm Newtonian'")
        self.assertEqual((out["EXPTIME"], out["PIXSCALE"], out["SKYZP"], out["SIMPLE"]), ("20", "5.72958", "18.32", "T"))
        self.assertEqual(out["OBJECT"], "'M27     '")
        self.assertEqual(list(out), [k for k in self.js("consts", 0)[0]["allow"] if k in out])
        self.assertIn("SKYFLAG = '        '", b"".join(self.exported(iris(SKYFLAG=""))).decode())

    def test_every_iris_card_survives(self):
        # the cards and forms of core/Fits.cpp: a card it writes and the list allows must reach the shared copy with its value
        with open(os.path.join(ROOT, "firmware", "iris", "src", "core", "Fits.cpp"), encoding="utf-8") as f:
            written = set(re.findall(r'(?:c\.\w+|fixed2)\("([A-Z0-9-]+)"', f.read()))
        self.assertEqual(set(ALLOW) - written, set())
        full = dict(SKYALTB=40, BENCHVER="oac-bench 1", OBJECT="BENCH-NPS1")
        variants = [dict(OBJCTRA=ra, OBJCTDEC=dec) for ra, dec in (
            ("00 00 00.0", "+00 00 00"), ("05 35 17.3", "-05 23 28"), ("21 30 00.0", "+21 30 00"), ("23 59 59.9", "-00 30 15"), ("12 00 00.0", "-33 52 10"),
            ("02 31 49.1", "+89 15 51"), ("20 03 04.5", "-23 59 59"), ("17 45 40.0", "-90 00 00"), ("09 12 14.0", "+90 00 00"))]
        variants += [dict(SKYERR=e, SKYMAG=None) for e in ("nosolve", "nocat", "fewstars", "nodark", "noscale", "busy", "notrack")]
        variants += [dict(SKYFLAG=f) for f in ("", "moon", "twilight", "floor", "moon,twilight", "moon,twilight,floor")]
        variants += [dict(SKYALTB=b, SKYALT=None) for b in (-10, 0, 80)] + [dict(SKYZP=-2.1), dict(SKYRMS=0, SKYNSTAR=64)]
        variants += [dict(TELESCOP=t % (a, f), APTDIA=a, TELFOCAL=f, FOCALLEN=round(f * 0.144, 6)) for t, a, f in (
            ("%g/%g mm Newtonian", 76, 700), ("%g/%g mm catadioptric", 114.3, 1000.5), ("%g/%g mm refractor", 101.625, 900.125))]
        variants += [dict(TELESCOP="finder %g mm" % f, CAMPOS="finder", APTDIA=30, TELFOCAL=f, FOCALLEN=round(f * 0.144, 6)) for f in (120, 162.125)]
        variants += [dict(BAYERPAT=b) for b in ("RGGB", "BGGR", "GRBG", "GBRG")] + [dict(OACTEMP=t) for t in ("notemp", "t0", "t-5", "t35")]
        heads = [iris(**{**full, **v}) for v in variants]
        self.assertEqual(self.errors(*[{"src": b64(head(h))} for h in heads]), [set()] * len(heads))
        got = self.js("export", *[{"fits": b64(head([num("NAXIS1", 2) if c[:6] == b"NAXIS1" else num("NAXIS2", 2) if c[:6] == b"NAXIS2" else c
                                                      for c in h]) + b"\0" * 2880)} for h in heads])
        sources = self.js("cards", *[b64(head(h)) for h in heads])
        for v, g, src in zip(variants, got, sources):
            with self.subTest(v=v):
                src = {k: x for k, x in src if k in ALLOW}
                src.update({"DATE-OBS": "2027-01-12", "NAXIS1": 2, "NAXIS2": 2})
                self.assertEqual({c["key"]: c["value"] for c in g["cards"]}, src)
                self.assertEqual(dict(map(tuple, self.js("cards", g["buf"])[0])), src)
                self.assertEqual(g["errors"], [])
        self.assertEqual(set(ALLOW), {k for x in sources for k, _ in x if k in ALLOW})

    def test_a_card_left_out_is_an_error(self):
        bad = [("OBJCTRA", "24 00 00.0", "format"), ("OBJCTRA", "05 60 17.3", "format"), ("OBJCTDEC", "-91 00 00", "format"), ("OBJCTDEC", "+90 00 01", "format"),
               ("OBJCTDEC", 41.3, "format"), ("OBJECT", "SITELAT-41", "site"), ("OBJECT", "M 42", "format"), ("TELESCOP", "at 41.3082", "site"), ("TELESCOP", "41.0082/28.9784 mm Newtonian", "site"),
               ("TELESCOP", "finder 41.0082 mm", "site"),
               ("INSTRUME", "cam 21:03", "time"), ("DATE-OBS", "2027-01-12T01:00:00+03:00", "time"), ("DATE-OBS", "12/01/27", "format"),
               ("SKYALTB", "high", "format"), ("GAIN", "2", "format"), ("SKYERR", "No Dark", "format"), ("BENCHVER", "bench", "format"),
               ("SKYFLAG", "roof", "format"), ("SKYMETH", "x", "format"), ("OACMODE", "b2 41.3", "format"), ("CAMPOS", "roof", "format")]
        got = self.js("export", *[{"fits": b64(head(iris(2, 2, **{k: v})) + b"\0" * 2880)} for k, v, _ in bad])
        for (k, v, code), g in zip(bad, got):
            with self.subTest(k=k, v=v):
                self.assertEqual(g["errors"], [{"key": k, "code": code}])
                self.assertNotIn(k, [c["key"] for c in g["cards"]])
        typed = self.js("export", {"fits": b64(head(iris(2, 2, OBJECT="M 42")) + b"\0" * 2880), "typed": {"target": "M42"}})[0]
        self.assertEqual(typed["errors"], [])

    def test_typed_target(self):
        for typed, want in (("M31", b"OBJECT  = 'M31     '"), ("", b"OBJECT  = 'FIELD   '")):
            self.assertIn(raw(want.decode()), self.exported(iris(OBJECT="FIELD"), target=typed))

    def test_export_data_unchanged(self):
        data = bytes(range(1, 25))
        f = head(iris(3, 2)) + data + b"\0" * (2880 - 24)
        a, b = self.js("export", {"fits": b64(f)}, {"fits": b64(f[:-100] + b"X" * 5000)})
        a, b = base64.b64decode(a["buf"]), base64.b64decode(b["buf"])
        self.assertEqual(len(a) % 2880, 0)
        self.assertEqual(a[-2880:], data + b"\0" * (2880 - 24))
        self.assertEqual(a, b)  # what follows the data (padding, extensions) is not copied
        self.assertEqual(base64.b64decode(self.js("export", {"fits": b64(a)})[0]["buf"]), a)  # an export stays as it is

    def test_export_refuses(self):
        tail = b"\0" * 2880
        cases = [(b"", "notfits"), (b"JUNK" * 1000, "notfits"), (head(iris())[:2880], "short"), (head(iris()) + tail, "short"),
                 (head(iris(2, 2, BITPIX=16)) + tail, "bitpix"), (head(iris(2, 2, NAXIS=3)) + tail, "naxis"),
                 (head(iris(-2, 2)) + tail, "naxis"), (head(iris(1e300, 1e300)) + tail, "naxis"),
                 (head(iris(2, 2, BSCALE=2)) + tail, "scale"), (head(iris(2, 2, BZERO=1)) + tail, "scale"),
                 (raw("SIMPLE  =                    F") + head(iris(2, 2)[1:]) + tail, "notfits"),
                 (head(iris(2, 2) + [raw("COMMENT")] * 1500) + tail, "header"), (head(iris(2, 2) + [raw("COMMENT")] * 400) + tail, None)]
        got = self.js("export", *[{"fits": b64(f)} for f, _ in cases])
        self.assertEqual([g.get("error") for g in got], [w for _, w in cases])

    def test_latitude(self):
        self.assertEqual(self.js("band", 41.3, -2.4, 87.6, -87.6, 42.5, 0), [40, 0, 90, -90, 45, 0])
        f = [b64(head(iris(2, 2, SITELAT=v)) + b"\0" * 2880) for v in (41.3, -33.9, None, 97.0, "41.3")]
        self.assertEqual(self.js("lat", *f), [40, -35, None, None, None])

    def test_strip_jpeg(self):
        prog = b"\xff\xd8" + DQT + sof(marker=0xC2) + DHT + SOS
        thumb = seg(0xE0, b"JFIF\0\x01\x01\0\0\x01\0\x01\x01\x01abc")
        long = seg(0xE0, JFIF[4:] + b"41.3082" * 4)  # no thumbnail, but more bytes than a JFIF header has
        self.assertEqual(base64.b64decode(self.js("strip", b64(b"\xff\xd8" + long + CLEAN[20:]))[0]), b"\xff\xd8" + CLEAN[20:])
        got = self.js("strip", b64(DIRTY), b64(CLEAN), b64(prog + GPS + DHT + SOS + b"\xff\xd9"),
                      b64(b"\xff\xd8" + thumb + JFIF + JFIF + CLEAN[20:]))
        self.assertEqual([base64.b64decode(g) for g in got], [CLEAN, CLEAN, prog + DHT + SOS + b"\xff\xd9", CLEAN])

    def test_strip_jpeg_refuses(self):
        S = b"\xff\xd8"
        bad = [b"", S, b"\xff\xd9" + CLEAN[2:], CLEAN[:-2], CLEAN[:-1], S + b"\xff\xd9", S + b"\xff\xe1\xff\xff" + b"a" * 9,
               S + b"\xff\xe1\0\x01" + CLEAN[2:], S + SOS + b"\xff\xd9", S + sof() + sof() + SOS + b"\xff\xd9",
               S + b"junk" + CLEAN[2:], S + b"\xff" * 5000, S + sof(marker=0xC9) + SOS + b"\xff\xd9",
               S + seg(0xDB, b"\0" * 9000) + CLEAN[2:], S + seg(0xDC, b"\0\1") + CLEAN[2:], S + DQT * 5000 + CLEAN[2:], CLEAN.replace(DQT, b""), CLEAN.replace(DHT, b""), CLEAN.replace(SCAN, b""),
               CLEAN.replace(sof(), seg(0xC0, b"\x08\x03\xb4\x05\0\0")), CLEAN.replace(sof(), seg(0xC0, b"\x08\x03\xb4\x05\0\2" + b"\1\x11\0" * 2)),
               CLEAN.replace(SOS, seg(0xDA, b"\0\0\x3f\0") + SCAN), CLEAN.replace(SOS, seg(0xDA, b"\2\1\0\2\0\0\x3f\0") + SCAN),
               S + sof() + seg(0xDA, SOS[4:14] + b"\0") + SCAN + b"\xff\xd9"]
        self.assertEqual([g.get("error") if isinstance(g, dict) else g for g in self.js("strip", *map(b64, bad))],
                         ["jpeg"] * len(bad))

    # ---- the checker ----
    def test_good_contributions(self):
        ok = [{}, self.src(**PRIME), self.src(CAMPOS="finder", APTDIA=30, TELFOCAL=120, FOCALLEN=17.28, TELESCOP="finder 120 mm"),
              self.src(**{**PRIME, "CAMPOS": "finder"}), self.src(OACTEMP="notemp"), self.src(SKYFLAG="moon,floor"),
              self.src(SKYMAG=None, SKYERR="nodark"),
              self.src(SKYMAG=None, SKYZP=None, SKYNSTAR=None, SKYRMS=None, SKYALT=None, SKYFLAG=None, SKYMETH=None),
              self.src(SITELAT=None, SITELONG=None), self.src(OBJECT="FIELD"), self.src(STACKCNT=1), self.src(OACTEMP="t-10"),
              self.src(BARLOW=2, FOCALLEN=201.6),
              # the ends of what Iris accepts (core/Optics.cpp): the shortest finder, the longest telescope
              self.src(CAMPOS="finder", APTDIA=20, TELFOCAL=30, BARLOW=0.2, EYEPFL=60, CAMLENS=1, FOCALLEN=0.1),
              self.src(APTDIA=500, TELFOCAL=5000, BARLOW=6, EYEPFL=2, CAMLENS=100, FOCALLEN=1500000),
              self.src(BENCHVER="oac-bench 1", OBJECT="BENCH-NPS1"),
              {**self.src(OBJECT="FIELD"), "typed": {"target": "NGC-7000"}}, {"author": "Example-User"},
              {"form": {"note": "Clear sky, seeing 2.5 - 3.5, 20 s frames at -5 °C, f/4.5"}},
              {"form": {"credit": "Zoë Ünal-O'Neil Jr."}},
              *[self.src(OBJECT=o) for o in ("SH2-155", "PK-164-31-1", "MCG-01-24-014", "M42-20261129", "PSR-J0534-2200", "Flat-1")],
              *[self.src(SWCREATE="OAC Iris " + v) for v in ("0.24.0-beta.4", "0.24.0-beta.10", "0.24.0-rc.1", "0.24.1-beta.1", "1.0.0")],
              *[{"form": {"latBand": b}} for b in (-90, 0, 90)]]
        self.table([(i, set()) for i in ok])

    def test_card_rows(self):
        rows = [(self.src(**{k: None}), {(k, "missing")}) for k in (
            "SWCREATE", "EXPTIME", "GAIN", "STACKCNT", "TELFOCAL", "APTDIA", "EYEPFL", "BARLOW", "INSTRUME", "CAMLENS", "CAMPOS",
            "OACTEMP", "OBJECT", "FOCALLEN", "PIXSCALE", "XPIXSZ", "IMAGETYP", "SKYMETH")] + [(self.src(DATE_OBS=None), {("DATE-OBS", "missing")})]
        rows += [(self.src(**{k: v}), {(k, "range")}) for k, v in (
            ("EXPTIME", 0), ("EXPTIME", 26.9), ("EXPTIME", -1), ("GAIN", 0), ("GAIN", 9), ("GAIN", 1.5),
            ("STACKCNT", 0), ("STACKCNT", 1000), ("APTDIA", 19), ("APTDIA", 1001), ("SKYMAG", 13.9), ("SKYMAG", 23.1),
            ("OACTEMP", "t65"), ("OACTEMP", "t-30"), ("IMAGETYP", "DARK"), ("EYEPAFOV", 500))]
        rows += [(self.src(**{k: v}), {(k, "range"), ("FOCALLEN", "optics")}) for k, v in (
            ("TELFOCAL", 29), ("TELFOCAL", 5001), ("BARLOW", 0.1), ("BARLOW", 6.1), ("EYEPFL", 1.9), ("EYEPFL", 61),
            ("CAMLENS", 0.9), ("CAMLENS", 101), ("EYEPFL", 0), ("CAMLENS", 0))]
        rows += [(self.src(**{k: "7"}), {(k, "missing")}) for k in ("GAIN", "EXPTIME", "STACKCNT")]  # a quoted number
        rows += [(self.src(SWCREATE="OAC Iris " + v), {("SWCREATE", "old")}) for v in ("0.24.0-beta.3", "0.24.0-alpha.9", "0.23.9")]
        rows += [(self.src(SWCREATE=v), {("SWCREATE", "missing")}) for v in ("Siril 1.2", "OAC Iris", "OAC Iris 1.0", "OAC Iris 1.0.0+41.3")]
        rows += [(self.src(OBJECT=v), {("OBJECT", "missing")}) for v in (
            "NT", "nt", "M 42", "a" * 41, "SITELAT-41", "GPS-1", "41-3082", "41-308-28-978", "LAT41", "M42-20270112210304",
            "2027-01-12T21-03", "a_b")]
        rows += [(self.src(INSTRUME=v), {("INSTRUME", "missing")}) for v in ("", "x" * 41, "a''b", "cam 41.3082", "cam \xe9", "at 21:03")]
        rows += [(self.src(CAMPOS="roof"), {("CAMPOS", "missing")}), (self.src(OACTEMP="10"), {("OACTEMP", "missing")}),
                 (self.src(DATE_OBS="2027-02-30T01:00:00"), {("DATE-OBS", "missing")}),
                 (self.src(DATE_OBS="2027-01-12T01:00:00+03:00"), {("DATE-OBS", "missing")}),
                 (self.src(SKYMETH="other 2"), {("SKYMETH", "missing")}),
                 (self.src(**{**PRIME, "EYEPFL": 25, "CAMLENS": 3.6}), {("EYEPFL", "range"), ("CAMLENS", "range"), ("FOCALLEN", "optics")}),
                 (self.src(FOCALLEN=102), {("FOCALLEN", "optics")}),
                 (self.src(**{**PRIME, "CAMPOS": "finder", "CAMLENS": 3.6}), {("FOCALLEN", "optics")}),
                 (self.src(**{**PRIME, "EYEPFL": None}), {("EYEPFL", "missing")}),
                 (self.src(**{**PRIME, "CAMPOS": "finder", "APTDIA": None}), {("APTDIA", "missing")})]
        self.table(rows)

    def test_pixel_scale_follows_from_the_optics(self):
        finder = dict(CAMPOS="finder", APTDIA=30, TELFOCAL=120, FOCALLEN=17.28)
        rows = []
        for optics, right in (({}, 5.72958), (finder, 33.4225), (PRIME, 0.825059)):
            rows += [(self.src(**{**optics, "PIXSCALE": right * k}), set()) for k in (1, 0.995, 1.005)]
            rows += [(self.src(**{**optics, "PIXSCALE": v}), {("PIXSCALE", "optics")}) for v in (0.001, right / 2, right * 2, right * 1.02)]
        rows += [(self.src(PIXSCALE=0), {("PIXSCALE", "range"), ("PIXSCALE", "optics")}),
                 (self.src(XPIXSZ=1.4), {("PIXSCALE", "optics")}), (self.src(XPIXSZ=1.4, PIXSCALE=2.86479), set()),
                 (self.src(XPIXSZ=0.5), {("XPIXSZ", "range"), ("PIXSCALE", "optics")})]
        self.table(rows)

    def test_checker_refuses_a_hand_made_header(self):
        g = self.good

        def with_(*new, drop=()):
            return {"head": b64(head([c for c in g if c[:8].decode().strip() not in drop] + list(new)))}

        def swap(key, new):
            return {"head": b64(head([new if c[:8].decode().strip() == key else c for c in g]))}
        odd = {("fits", "format")}
        self.table([
            ({"head": b64(head(g))}, set()),
            *[(with_(num(k, "41.3")), {(k, "forbidden")}) for k in ("SITELAT", "SITELONG", "SKYALT", "OBSGEO-B", "sitelat", "BZERO1")],
            (with_(raw("COMMENT optics: x")), {("COMMENT", "forbidden")}), (with_(raw("HISTORY x")), {("HISTORY", "forbidden")}),
            (with_(raw("CONTINUE  'x'")), {("CONTINUE", "forbidden")}), (with_(raw("HIERARCH SITELAT = 41.3")), {("HIERARCH", "forbidden")}),
            (with_(raw("         41.3082")), {("", "forbidden")}),
            (swap("DATE-OBS", raw("DATE-OBS= '2027-01-12T21:03:04'")), {("DATE-OBS", "time")}),
            (swap("OBJECT", raw("OBJECT  = 'SITELAT-41'")), {("OBJECT", "site")}),
            (swap("OBJECT", raw("OBJECT  = 'M 27'")), {("OBJECT", "format")}),
            (swap("TELESCOP", raw("TELESCOP= 'x 41.3082'")), {("TELESCOP", "site")}),
            (swap("SKYALTB", raw("SKYALTB = %20d" % 43)), {("SKYALTB", "range")}),
            (swap("SKYFLAG", raw("SKYFLAG = 'moon,roof'")), {("SKYFLAG", "format")}),
            (swap("NAXIS1", raw("NAXIS1  = %20d" % 948)), {("NAXIS1", "range")}),
            (swap("GAIN", num("GAIN", "2", "41.3082")), odd), (swap("GAIN", raw("GAIN    = 2")), odd),
            (with_(raw("GAIN    = %20d" % 2)), odd), (with_(*[raw("")] * 40), odd),
            ({"head": b64(head(g)[:-2] + b"41")}, odd), ({"head": b64(head(g)), "poke": 1}, odd),
            ({"head": b64(head(g)), "tail": b64(b"\0" * 2880)}, odd)])

    def test_manifest(self):
        form = lambda **kv: {"form": kv}
        patch = lambda **kv: {"patch": kv}
        self.table([
            (form(consent=False), {("consent", "consent")}), (form(consent="yes"), {("consent", "consent")}),
            (form(latBand=None), {("latBand", "format")}), (form(latBand=41), {("latBand", "range")}),
            (form(latBand=95), {("latBand", "range")}), (form(latBand="40"), {("latBand", "format")}),
            (form(credit=""), {("credit", "format")}), (form(credit="x" * 61), {("credit", "format")}),
            (form(credit="Me 41.3082"), {("credit", "site")}), (form(credit="a\u202eb"), {("credit", "format")}),
            (form(github="other-user"), {("github", "author")}), (form(github="../x"), {("github", "format")}),
            (form(github="-a"), {("github", "format")}), (form(github="a" * 40), {("github", "format")}),
            ({"author": ""}, {("github", "author")}),
            (patch(cla="0"), {("cla", "old")}), (patch(cla=1), {("cla", "old")}), (patch(licence="CC0"), {("licence", "format")}),
            (patch(format="oac-contrib 2"), {("format", "format")}), (patch(lat=41.3), {("lat", "forbidden")}),
            (patch(typed={"target": "M27", "lat": 41.3}), {("typed", "format")}), (patch(typed=[]), {("typed", "format")}),
            (patch(typed={"target": "M31"}), {("typed", "target")}), (patch(files={}), {("files", "format")}),
            (patch(files=None), {("files", "format")}), (patch(note=""), {("note", "format")}), (patch(note=5), {("note", "format")}),
            (patch(note={"a": 1}), {("note", "format")}),
            ({"swapJpg": 1}, {("jpg", "hash")}),
            ({"sub": ['"consent"', '"credit": "SITELAT 41.3082",\n  "consent"']}, {("credit", "site")}),
            ({"sub": ['"credit"', '"credit": "SITELAT 41.3082",\n  "credit"']}, {("json", "format")}),
            ({"sub": ["{\n", "{ \n"]}, {("json", "format")}), ({"sub": ['"bytes"', '"x": 1, "bytes"']}, {("files", "format")}),
            ({"sub": ['"format"', '"__proto__": {"cla": "1"},\n  "format"']}, {("__proto__", "forbidden")}),
            *[({"json": b64(j)}, {("json", c)}) for j, c in (
                (b"", "format"), (b"{", "format"), (b"[]", "format"), (b"null", "format"), (b"\xff\xfe", "format"),
                (b"[" * 4000, "format"), (b" " * 4097, "size"))]])

    def test_note_patterns(self):
        rows = [("x" * 201, "format"), ("a\nb", "format"), ("zero\u200bwidth", "format"), ("see https://a.example", "url"),
                ("my site example.com", "url"), ("www.example", "url"), ("me@example", "email"), ("at 41.3082", "site"),
                ("41,3082", "site"), ("41.3, 28.9", "site"), ("41.3N 28.9E", "site"), ("41.3 -28.9", "site"), ("41°18'", "site"),
                ("41 N", "site"), ("lat 41", "site"), ("Lon: 28", "site"), ("４１．３０８２", "site"), ("GPS off", "site"),
                ("sitelat", "site"), ("at 21:03", "time"), ("9 pm", "time"), ("21h03", "time"), ("21 UTC", "time")]
        self.table([({"patch": {"note": n}}, {("note", c)}) for n, c in rows])

    def test_free_text(self):
        # as a note; the credit has the same patterns but the URL and e-mail ones
        site = ("N41.00 E28.97", "N41.0 E28.9", "N 41.00, E 28.97", "41.00E28.97", "S33.86 E151.21", "41N", "28.97 E", "N41", "41N 29E",
                "41.0N,28.9E", "n41.0 e28.9", "41.0n 28.9e", "41.0K 28.9D", "41.3°", "41.3 deg", "41,3 derece", "41 deg 18 min", "41d18m",
                "latitude 41", "Longitude: 28", "enlem 41", "LONGITUD 28", "SITELAT41", "altitude 43", "HD 41.0083", "IC 41N 28E",
                "41° N", "41°N", "41° N, 29° E", "41 deg N", "41 deg. N", "41 degrees north", "N 41°", "N: 41", "north 41", "41' N", "41° 18′ N",
                "41° 18' 30\" N", "41 deg 18 min N", "41° n", "41n 29e", "n41, e29", "41°", "41º N", "IC 41 N", "HD 41°", "HR 2130 N", "NGC 2130 °",
                "IC 2130 deg", "NGC 2130 E", "lat = -33.86", "lon = 28")
        time = ("around 2130", "at 21h", "21 h", "21  h", "21  Z", "2103Z", "2103", "210304", "21.30 local", "21 30 00", "2130-2200", "21h03", "UTC+3",
                "2130 UTC", "9 o'clock", "saat 21", "20270112T2103", "20270112 2103", "NGC 7000 at 2130", "IC 21:03",
                "hr 2130", "hr 2130 local", "HR 2130 local", "HR 2130h", "HR 2130 h", "NGC 2130 UTC", "NGC 2130 Uhr", "NGC 2130 GMT", "Mel 9 pm", "Mel 0930 pm",
                "NGC 0930am", "ic 2130", "pk 2130", "mel 2130", "cr 2130", "2130 NGC 7000", "20261222_213015", "stack_2130", "NGC 2130 2103", "HD 21:30")
        fine = ("NGC 7000", "NGC 2130", "NGC2130", "IC 1396", "IC-1396", "M 31", "M31", "Sh2-155", "HD 209458", "HD 1200", "HR 2130", "HD 210304", "ngc 2130", "NGC 2130, 30 frames", "NGC 7000 Emission", "Abell 2151", "f/9",
                "25 mm", "x2", "f/5.5, 25 mm, x2 Barlow", "1200 mm", "1300mm", "102/1300", "76.2/635.5 mm Newtonian", "20 s x 30",
                "2.5 s frames", "25 mm.Seeing good", "seeing 2.5 - 3.5", "10.5 °C", "-5 °C", "10.5 deg C", "Canon EOS 2000D", "2026-12-22", "25 Exposures",
                "SQM 20.55", "30 frames, 3 h total", "1500 frames", "Elevation Astro", "Platitude Photos", "Ne pas", "OAC OV5640")
        rows = [("site", x) for x in site] + [("time", x) for x in time] + [(None, x) for x in fine]
        for key in ("note", "credit"):
            got = self.js("check1", *[[key, x] for _, x in rows])
            self.assertEqual([], [(key, x, g) for (w, x), g in zip(rows, got) if g != w])
        urls = ("example.com", "Example.COM", "Example.Com", "a.example/x")
        self.assertEqual(self.js("check1", *[["note", x] for x in urls]), ["url"] * len(urls))

    def test_target_names(self):
        # the phone page's own targets (app/reachplan.js idKey of the ids in app/catalog.js), then the forms of OpenNGC's names
        # (firmware/iris/tools/make_objects.py), of a chart star (app/point.js) and of a sky test (core/Bench.hpp)
        with open(os.path.join(ROOT, "app", "catalog.js"), encoding="utf-8") as f:
            ids = re.findall(r"^(?:const \w+ = `)?([^|\n/]+)\|", f.read(), re.M)
        self.assertGreater(len(ids), 200)
        app = [re.sub(r"[^A-Z0-9-]", "", i.upper())[:16] for i in ids]
        fine = app + ["FIELD", "NPS1", "BENCH-NPS1", "MOON", "JUPITER", "STAR", "NGC7000", "NGC-7000", "NGC2130", "NGC169A", "NGC5194N", "NGC771NED01",
                      "IC1396", "IC80NED02", "B33", "C9", "CL399", "ESO56-115", "H5", "HCG79", "MWSC146", "MEL22", "PGC2130", "UGC2130", "TYC5949-2777-1",
                      "TYC123-4567-1", "TYC5949-2130-1", "NGC-2130", "IC-1805", "PSR-J0534-2200", "ESO-97-13", "Sh2-155", "W5", "W51", "N44", "M31N", "HD209458", "HR2130", "1227-Geranium", "C-2023-A3", "PSR-B0531-21",
                      "SN2004am", "SN2011h", "SN1987A", "SN2023ixf", "Mel-22"]
        got = self.js("check1", *[["OBJECT", x] for x in fine])
        self.assertEqual([], [(x, g) for x, g in zip(fine, got) if g])
        bad = [("time", x) for x in ("M27-9pm", "M31-21UTC", "M31-21h", "21h", "M27-9-pm", "M27-0930pm", "M27-21h03", "M27-2130Z", "M27-2130UTC", "M27-21-GMT",
                                     "M27-21Uhr", "M27-21local",
                                     "M42-21-30-00", "21-30-00", "M42-2130", "M42-213000", "M42-2130-b")]
        bad += [("site", x) for x in ("41N-28E", "41N", "M27-41N", "41-01N", "41-N", "N41-E29", "N41E29", "X41N28E", "LAT-41", "N41-0082", "M42-N41-0082")]
        got = self.js("check1", *[["OBJECT", x] for _, x in bad])
        self.assertEqual([], [(w, x, g) for (w, x), g in zip(bad, got) if g != w])
        self.assertEqual(self.js("check1", ["TELESCOP", "76.2/635.5 mm Newtonian"]), [None])

    def test_files(self):
        big = {"rawJpg": 1, "jpg": b64(CLEAN[:-2] + b"\0" * 4_000_000 + b"\xff\xd9")}
        other = CLEAN.replace(sof(), sof(948, 1280))
        self.table([({"rawJpg": 1, "jpg": b64(DIRTY)}, {("jpg", "metadata")}),
                    ({"rawJpg": 1, "jpg": b64(CLEAN + b"x")}, {("jpg", "metadata")}),
                    ({"rawJpg": 1, "jpg": b64(b"GIF89a")}, {("jpg", "jpeg")}), ({"jpg": b64(other)}, {("jpg", "dims")}),
                    (big, {("jpg", "size")}), ({"fits": b64(b"x" * 100)}, {("fits", "notfits")}),
                    ({"fits": b64(b"\0" * 6_000_001)}, {("fits", "size")})])

    def test_junk_never_throws(self):
        for r in self.js("junk", None, 5, {}, {"fits": None, "jpg": None, "json": None}, {"fits": 5, "jpg": "x", "json": {}, "author": 7}):
            self.assertIs(r["ok"], False)

    def test_hostile_files_are_fast_and_bounded(self):
        fits = raw("SIMPLE  =                    T") + num("SITELAT", "1") * 70_000
        many = head(self.good + [num("K%d" % i, "1") for i in range(200)])
        jpg = CLEAN[:-2] + b"\xff\x00" * 1_900_000 + b"\xff\xd9"
        base = {"src": b64(head(iris())), "jpg": b64(CLEAN)}
        r = self.js("check", {**base, "fits": b64(fits)}, {**base, "head": b64(many)}, {**base, "jpg": b64(jpg)},
                    {**base, "patch": {"note": "1." * 100}}, {**base, "patch": {"credit": "1 " * 1800}})
        self.assertEqual([x["ok"] for x in r], [False, False, True, False, False])
        for x in r:
            self.assertLess(x["ms"], 3000)
            self.assertLessEqual(len(x["errors"]), 50)

    def test_error_keys_are_printable(self):
        bad = self.good + [b"\x1b[2J\x07\x80= 1".ljust(80)]
        self.assertEqual(self.errors({"head": b64(head(bad))}, {"patch": {"a\n::set-output " + "x" * 99: 1}}),
                         [{("?[2J??=", "forbidden")}, {(("a?::set-output " + "x" * 99)[:40], "forbidden")}])

    def test_name(self):
        base = {"src": b64(head(iris())), "jpg": b64(CLEAN)}
        r = self.js("check", base)[0]
        self.assertEqual(r["made"], "example-user_M27_20x2_n30_20270112_" + r["sha"][:4])
        self.assertEqual(r["name"], r["made"])
        got = self.js("check", {**base, "name": r["made"]}, {**base, "name": "M27_20270112210304"}, {**base, "noName": 1})
        self.assertEqual([x["errors"] for x in got], [[], [{"key": "name", "code": "name"}], [{"key": "name", "code": "missing"}]])
        self.assertEqual(got[2]["name"], r["made"])
        cards = {"OBJECT": "FIELD", "GAIN": 2, "STACKCNT": 5, "DATE-OBS": "2026-12-22"}
        self.assertEqual(self.js("name", *({**cards, "EXPTIME": e} for e in (5.00004, 10.0001, 0.5, 26.2))),
                         [f"u_FIELD_{e}x2_n5_20261222_abcd" for e in ("5", "10", "0.5", "26.2")])

    def test_contract(self):
        c = self.js("consts", 0)[0]
        self.assertEqual((c["cla"], c["min"]), ("1", "0.24.0-beta.4"))
        self.assertEqual(c["raw"], "https://raw.githubusercontent.com/birkanozer/openastrocam-images/")
        for k, where, need, check in c["rules"]:
            self.assertIn(where, ("card", "manifest"))
            self.assertEqual((need in ("string", "function"), check), (True, "function"), k)
        self.assertFalse({"SITELAT", "SITELONG", "SKYALT", "COMMENT", "HISTORY", "CCD-TEMP"} & set(c["allow"]))
        self.assertEqual(c["allow"], ALLOW)

    def test_attribution(self):
        line = "Photo: A B / OpenAstroCam Images (github.com/birkanozer/openastrocam-images), CC BY-NC 4.0"
        self.assertEqual(self.js("line", ["A B"], ["A B", True]), [line, line + ", modified"])


if __name__ == "__main__":
    unittest.main()
