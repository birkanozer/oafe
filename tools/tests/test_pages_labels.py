"""pages/labels.js (the compare page's label line, grouping, header table and Copy as text) on synthetic metadata in the
shapes pages/fits.js and pages/exif.js return. Needs node (skipped without). No real image is used."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = """import * as L from "./labels.mjs";
const { op, args } = JSON.parse(process.argv[2]);
console.log(JSON.stringify(L[op](...args)));
"""


def cards(**kv):
    return [{"key": k.replace("_", "-"), "value": v, "comment": ""} for k, v in kv.items()]


def iris(name="m42.fits", **kv):
    base = dict(OBJECT="M42", EXPTIME=10, GAIN=4, STACKCNT=20, IMAGETYP="LIGHT", FOCALLEN=600, OACTEMP="t20",
                SWCREATE="OAC Iris 0.22.0", DATE_OBS="2026-11-29T21:03:04")
    base.update(kv)
    return {"name": name, "kind": "fits", "cards": cards(**base), "w": 1280, "h": 948}


@unittest.skipUnless(shutil.which("node"), "node not found: labels.js cannot run")
class LabelsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        shutil.copy(os.path.join(ROOT, "pages", "labels.js"), os.path.join(cls.tmp.name, "labels.mjs"))
        with open(os.path.join(cls.tmp.name, "drive.mjs"), "w") as f:
            f.write(DRIVER)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def js(self, op, *args):
        r = subprocess.run(["node", "drive.mjs", json.dumps({"op": op, "args": args})], cwd=self.tmp.name, check=True,
                           capture_output=True, text=True, timeout=60)
        return json.loads(r.stdout)

    def test_label_iris_stack(self):
        got = self.js("labelOf", iris())
        self.assertEqual([(p["key"], p["text"]) for p in got["parts"]], [
            ("lblTarget", "M42"), ("lblExpGain", "10 s x4"), ("lblFrames", "20"), ("lblFocal", "600 mm"),
            ("lblTemp", "20"), ("lblVersion", "0.22.0"), ("lblFile", "m42.fits")])

    def test_label_other_shapes(self):
        # a single frame without target or temperature; a JPEG from Iris (EXIF fallbacks, UserComment keys)
        m = iris(OBJECT=None, STACKCNT=None, OACTEMP="notemp")
        m["cards"] = [c for c in m["cards"] if c["value"] is not None]
        keys = [p["key"] for p in self.js("labelOf", m)["parts"]]
        self.assertEqual(keys, ["lblNoTarget", "lblExpGain", "lblOneFrame", "lblFocal", "lblNoTemp", "lblVersion",
                                "lblFile"])
        jpg = {"name": "a.jpg", "kind": "jpeg", "w": 640, "h": 480, "fields": [
            {"key": "ImageDescription", "value": "M31, stack of 5, RA 00 42 44 Dec +41 16 09 (J2000)"},
            {"key": "Software", "value": "OAC Iris 0.22.0"}, {"key": "ExposureTime", "value": 6},
            {"key": "ISOSpeedRatings", "value": 200}, {"key": "STACKCNT", "value": 5}]}
        got = self.js("labelOf", jpg)
        self.assertEqual([(p["key"], p["text"]) for p in got["parts"]], [
            ("lblTarget", "M31"), ("lblExpGain", "6 s x2"), ("lblFrames", "5"), ("lblVersion", "0.22.0"),
            ("lblFile", "a.jpg")])

    def test_label_dark_master(self):
        got = self.js("labelOf", iris(IMAGETYP="DARK", OBJECT=None, OACTEMP="t15"))
        self.assertIn(["lblDarkMaster", "20"], [[p["key"], p["text"]] for p in got["parts"]])
        self.assertNotIn("lblFrames", [p["key"] for p in got["parts"]])
        one = iris(IMAGETYP="DARK", STACKCNT=0)
        one["cards"] = [c for c in one["cards"] if c["key"] != "STACKCNT"]
        self.assertIn("lblDarkFrame", [p["key"] for p in self.js("labelOf", one)["parts"]])

    def test_table_differs(self):
        t = self.js("tableOf", [iris("a.fits"), iris("b.fits", EXPTIME=20)])
        rows = {r["key"]: r for r in t}
        self.assertEqual(rows["EXPTIME"], {"key": "EXPTIME", "values": ["10", "20"], "differs": True})
        self.assertFalse(rows["GAIN"]["differs"])
        self.assertEqual([r["key"] for r in t][:8], ["OBJECT", "EXPTIME", "GAIN", "STACKCNT", "IMAGETYP", "FOCALLEN",
                                                     "OACTEMP", "SWCREATE"])
        # a file without the key shows an empty value and is no difference (a JPEG next to FITS marks nothing)
        c = iris("c.fits")
        c["cards"] = [x for x in c["cards"] if x["key"] != "OBJECT"]
        self.assertEqual(self.js("tableOf", [iris("a.fits"), c])[0], {"key": "OBJECT", "values": ["M42", ""],
                                                                    "differs": False})
        d = iris("d.fits", OBJECT="M31")
        self.assertTrue(self.js("tableOf", [iris("a.fits"), c, d])[0]["differs"])
        # HISTORY/COMMENT repeat and never make rows
        h = iris()
        h["cards"] += cards(HISTORY="one") + cards(COMMENT="two")
        self.assertNotIn("HISTORY", [r["key"] for r in self.js("tableOf", [h])])

    def test_table_hides_site(self):
        a = iris("a.fits", SITELAT=41.5, SITELONG=-5.25, GPSLatitude=41.5, gpsmap="x")
        b = {"name": "b.jpg", "kind": "jpeg", "w": 640, "h": 480, "fields": [
            {"key": "GPSLatitude", "value": 41.5}, {"key": "sitelat", "value": 41.5}, {"key": "EXPTIME", "value": 10}]}
        table = self.js("tableOf", [a, b])
        self.assertTrue(table)
        dump = json.dumps(table).lower()
        for bad in ("sitelat", "sitelong", "gps", "41.5", "5.25"):
            self.assertNotIn(bad, dump)
        tsv = self.js("tableTsv", table, ["a.fits", "b.jpg"])
        for bad in ("sitelat", "sitelong", "gps", "41.5"):
            self.assertNotIn(bad, tsv.lower())
        # even a table that was built by hand with a location row never prints it
        self.assertNotIn("GPS", self.js("tableTsv", [{"key": "GPSLatitude", "values": ["1"], "differs": False}], ["a"]))
        lab = json.dumps(self.js("labelOf", a)) + json.dumps(self.js("labelOf", b))
        self.assertNotIn("41.5", lab)

    def test_sky_label_and_hidden_altitude(self):
        # m18: SKYMAG joins the label; SKYALT and SKYALTB (an altitude, a location hint) never show
        a = iris("a.fits", SKYMAG=20.43, SKYALT=61, SKYALTB=60)
        got = self.js("labelOf", a)
        self.assertIn(("lblSky", "20.4"), [(p["key"], p["text"]) for p in got["parts"]])
        table = self.js("tableOf", [a])
        self.assertEqual([r["values"][0] for r in table if r["key"] == "SKYMAG"], ["20.43"])
        self.assertNotIn("skyalt", (json.dumps(table) + self.js("tableTsv", table, ["a"])).lower())
        self.assertNotIn("61", self.js("tableTsv", table, ["a"]).replace("\n", " ").split())

    def test_sky_altitude_in_a_value(self):
        # the value filter uses the same list as the key filter: a HIERARCH SKYALT card and a UserComment pair
        h = iris("h.fits")
        h["cards"] += [{"key": "HIERARCH", "value": "SKYALT = 61 / deg", "comment": ""}]
        j = {"name": "j.jpg", "kind": "jpeg", "w": 1, "h": 1, "fields": [
            {"key": "GAIN", "value": "4 SKYALTB=60"}, {"key": "EXPTIME", "value": 10}]}
        table = self.js("tableOf", [h, j])
        dump = json.dumps(table) + self.js("tableTsv", table, ["h", "j"]) + json.dumps(self.js("labelOf", j))
        for bad in ("SKYALT", "= 61", "=60"):
            self.assertNotIn(bad, dump)

    def test_foreign_site_keys_and_key_regex(self):
        keys = ["OBSGEO-X", "OBSGEO-Y", "OBSGEO-Z", "OBSGEO-B", "OBSGEO-L", "OBSGEO-H", "LAT-OBS", "LONG-OBS", "LATITUDE",
                "LONGITUD", "SITEELEV", "ALT-OBS", "ELEVATIO", "OBS-LAT", "OBS-LONG", "SITE-LAT", "SITE-LON", "latitude"]
        m = iris("x.fits")
        m["cards"] += [{"key": k, "value": 41.5, "comment": ""} for k in keys]
        m["cards"] += [{"key": "SITELAT=", "value": "41.0", "comment": ""}, {"key": "SKYALT=", "value": "6", "comment": ""}]
        table = self.js("tableOf", [m])
        self.assertEqual([r["key"] for r in table if r["key"] not in ("SIMPLE",) and r["key"] not in
                          ("OBJECT", "EXPTIME", "GAIN", "STACKCNT", "IMAGETYP", "FOCALLEN", "OACTEMP", "SWCREATE",
                           "DATE-OBS")], [])
        self.assertNotIn("41", self.js("tableTsv", table, ["x"]))

    def test_one_frame_and_optics(self):
        one = [p["key"] for p in self.js("labelOf", iris(STACKCNT=1))["parts"]]
        self.assertIn("lblOneFrame", one)
        self.assertNotIn("lblFrames", one)
        self.assertIn("lblDarkFrame", [p["key"] for p in self.js("labelOf", iris(STACKCNT=1, IMAGETYP="DARK"))["parts"]])
        m = iris(TELFOCAL=1200, EYEPFL=25, BARLOW=2, CAMPOS="eyepiece")
        got = [(p["key"], p["text"]) for p in self.js("labelOf", m)["parts"]]
        for want in (("lblPos", "eyepiece"), ("lblTelFocal", "1200 mm"), ("lblEyepiece", "25 mm"), ("lblBarlow", "x2")):
            self.assertIn(want, got)
        self.assertNotIn("lblBarlow", [p["key"] for p in self.js("labelOf", iris(BARLOW=1))["parts"]])
        head = self.js("labelOf", iris())["head"]
        self.assertEqual([p["key"] for p in head], ["lblTarget", "lblExpGain"])

    def test_object_field_is_no_target(self):
        # m26: Iris writes OBJECT = FIELD for a light with no target
        keys = [p["key"] for p in self.js("labelOf", iris(OBJECT="FIELD"))["parts"]]
        self.assertIn("lblNoTarget", keys)
        self.assertNotIn("lblTarget", keys)
        self.assertEqual(self.js("labelOf", iris(OBJECT="field"))["group"], "field|10 s x4")  # exactly FIELD, as Iris writes it
        self.assertIn("lblTarget", [p["key"] for p in self.js("labelOf", iris(OBJECT="FIELDS"))["parts"]])
        order = self.js("sortOrder", [iris("a.fits", OBJECT="FIELD"), iris("b.fits", OBJECT="M42")])
        self.assertEqual(order, [1, 0])  # no target last
        # a zero eyepiece (prime focus) is no eyepiece
        got = [p["key"] for p in self.js("labelOf", iris(EYEPFL=0, CAMPOS="prime"))["parts"]]
        self.assertNotIn("lblEyepiece", got)

    def test_value_level_leaks(self):
        # a HIERARCH card reads as key HIERARCH with the site in its value; a UserComment pair with a space before "="
        h = iris("h.fits")
        h["cards"] += [{"key": "HIERARCH", "value": "SITELAT = 41.5 / lat", "comment": ""}]
        j = {"name": "j.jpg", "kind": "jpeg", "w": 1, "h": 1, "fields": [
            {"key": "GAIN", "value": "4 SITELAT =41.5"}, {"key": "ImageDescription", "value": "M42, GPS 41.5"},
            {"key": "Software", "value": "OAC Iris 0.22.0"}, {"key": "EXPTIME", "value": 10}]}
        table = self.js("tableOf", [h, j])
        self.assertNotIn("HIERARCH", [r["key"] for r in table])
        self.assertNotIn("GAIN", [r["key"] for r in table if r["values"][1]])
        dump = json.dumps(table) + self.js("tableTsv", table, ["h", "j"]) + json.dumps(self.js("labelOf", j))
        for bad in ("SITELAT", "41.5", "lat"):
            self.assertNotIn(bad, dump)
        self.assertEqual([p["key"] for p in self.js("labelOf", j)["parts"]], ["lblNoTarget", "lblExpGain",
                                                                              "lblOneFrame", "lblVersion", "lblFile"])
        t = self.js("tableTsv", [{"key": "GPSLatitude", "values": ["1"], "differs": False},
                                 {"key": "X", "values": ["SITELONG=1"], "differs": False}], ["a"])
        self.assertEqual(t, "\ta")

    def test_foreign_site_key_in_a_value(self):
        h = iris()
        h["cards"] += [{"key": "HIERARCH", "value": v, "comment": ""} for v in ("OBS-LAT = 41.0082", "ESO obs-lat=41.0082", "LATITUDE = 41")]
        self.assertNotIn("HIERARCH", [r["key"] for r in self.js("tableOf", [h])])
        h = iris()
        h["cards"] += [{"key": "NOTE", "value": "good latitude for M42", "comment": ""}]
        self.assertIn("NOTE", [r["key"] for r in self.js("tableOf", [h])])  # the word alone is no site

    def test_table_order_and_case(self):
        a = iris("a.fits")
        a["cards"] += cards(ZED=1, ALPHA=2, MID=3, EXPTIME=99)  # a second EXPTIME card never replaces the first
        b = iris("b.fits")
        b["cards"] += [{"key": "mid", "value": 4, "comment": ""}, {"key": "LATE", "value": 5, "comment": ""}]
        t = self.js("tableOf", [a, b])
        keys = [r["key"] for r in t]
        self.assertEqual(keys[keys.index("DATE-OBS"):], ["DATE-OBS", "ZED", "ALPHA", "MID", "LATE"])
        self.assertEqual({r["key"]: r["values"] for r in t}["EXPTIME"], ["10", "10"])
        self.assertEqual({r["key"]: r["values"] for r in t}["MID"], ["3", "4"])

    def test_odd_values(self):
        m = iris("", EXPTIME="10 s", OBJECT=0, GAIN=True, FOCALLEN="long")
        m["cards"] += cards(EMPTY=None, FLAG=True)
        got = self.js("labelOf", m)
        self.assertEqual([p["key"] for p in got["parts"]], ["lblNoTarget", "lblFrames", "lblTemp", "lblVersion"])
        self.assertEqual(got["group"], "|")
        rows = {r["key"]: r["values"] for r in self.js("tableOf", [m])}
        self.assertEqual((rows["EMPTY"], rows["FLAG"], rows["GAIN"]), ([""], ["T"], ["T"]))  # booleans show T / F
        f = iris("f.fits")
        f["cards"] += cards(EXTEND=True)
        g = iris("g.fits")
        g["cards"] += cards(EXTEND=False)
        self.assertTrue({r["key"]: r for r in self.js("tableOf", [f, g])}["EXTEND"]["differs"])
        zero = [iris("z.fits", OBJECT=0, EXPTIME=5), iris("m.fits", OBJECT="M1", EXPTIME=5)]
        self.assertEqual(self.js("sortOrder", zero), [1, 0])  # 0 is no target: last
        # a phone photo's caption is not a target; an Iris JPEG's is
        phone = {"name": "p.jpg", "kind": "jpeg", "w": 1, "h": 1, "fields": [
            {"key": "ImageDescription", "value": "Taken in Paris, France"}, {"key": "Software", "value": "Camera 1"}]}
        self.assertEqual(self.js("labelOf", phone)["parts"][0]["key"], "lblNoTarget")

    def test_tsv_formula_cells(self):
        t = self.js("tableOf", [iris("a.fits", OBJECT="=SUM(A1)", EXPTIME=-5), iris("b.fits", OBJECT="@x")])
        lines = self.js("tableTsv", t, ["a.fits", "b.fits"]).split("\n")
        self.assertEqual(lines[1], "OBJECT\t'=SUM(A1)\t'@x")
        self.assertEqual(lines[2], "EXPTIME\t'-5\t10")

    def test_table_tsv(self):
        t = self.js("tableOf", [iris("a.fits"), iris("b.fits", EXPTIME=20, OBJECT="M\t4\n2")])
        lines = self.js("tableTsv", t, ["a.fits", "b.fits"]).split("\n")
        self.assertEqual(lines[0], "\ta.fits\tb.fits")
        self.assertEqual(lines[1], "OBJECT\tM42\tM 4 2")
        self.assertEqual(lines[2], "EXPTIME\t10\t20")

    def test_group_order(self):
        metas = [iris("a.fits", OBJECT="M45", EXPTIME=10), iris("b.fits", OBJECT="M42", EXPTIME=20),
                 iris("c.fits", OBJECT="M42", EXPTIME=10, DATE_OBS="2026-11-29T22:00:00"),
                 iris("d.fits", OBJECT="M42", EXPTIME=10), iris("e.fits", OBJECT=None)]
        metas[4]["cards"] = [c for c in metas[4]["cards"] if c["key"] != "OBJECT"]
        order = self.js("sortOrder", metas)
        # target (no target last), then exposure x gain (numeric), then time
        self.assertEqual([metas[i]["name"] for i in order], ["d.fits", "c.fits", "b.fits", "a.fits", "e.fits"])
        groups = [self.js("labelOf", metas[i])["group"] for i in order]
        self.assertEqual(groups[0], groups[1])
        self.assertEqual(len(set(groups)), 4)
        # a JPEG's time comes from EXIF (DateTimeOriginal) and sorts with FITS DATE-OBS
        j = {"name": "j.jpg", "kind": "jpeg", "w": 1, "h": 1, "fields": [
            {"key": "ImageDescription", "value": "M42, stack of 5"}, {"key": "ExposureTime", "value": 10},
            {"key": "ISOSpeedRatings", "value": 400}, {"key": "Software", "value": "OAC Iris 0.22.0"},
            {"key": "DateTimeOriginal", "value": "2026:11:29 21:30:00"}]}
        pair = [iris("late.fits", DATE_OBS="2026-11-29T22:00:00"), j, iris("early.fits")]
        self.assertEqual(self.js("sortOrder", pair), [2, 1, 0])


if __name__ == "__main__":
    unittest.main()
