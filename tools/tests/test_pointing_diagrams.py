"""Tests for tools/pointing_diagrams/diagrams.py: its Python twin of firmware/common/oafe_pointing gives the numbers the
C++ gives (fixed tables below, printed from the C++ library and its test), the committed SVGs are its current output and
each PNG has the size of a 2x render of its SVG (the PNG's pixels are not compared: Chrome builds differ).

Run: python3 -m unittest discover -s tools/tests
"""
import importlib.util
import re
import struct
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("pointing_diagrams", ROOT / "tools" / "pointing_diagrams" / "diagrams.py")
D = importlib.util.module_from_spec(_spec)  # not `import diagrams`: tools/wiring_diagrams has a module of that name
_spec.loader.exec_module(D)

REAL = [600, -900, 1200, -1500, 1800, -600]
BIG = [7200, -7200, 7200, -7200, 7200, -7200]

# delta(REAL, H, d, side) -> (dH, dD): firmware/link/test/test_core/test_oafe_pointing.cpp OafePointing.PythonTwinVectors
DELTA = [
    (0, 0, 1, 0.500000000000, -0.416666666667), (45, 30, 1, 0.038838706988, -0.014297739604),
    (-60, -40, -1, -0.529432634458, -0.266346035226), (150, 70, -1, 1.297583627216, 0.644337567297),
    (-170, 84, 1, 4.351540836516, -0.172689463331), (30, 88, 1, -6.673146233212, -0.144337567297),
    (100, -89, -1, -7.536762730364, 0.771345239451),
]
# (terms, lst, ra, dec, side, skyRA, skyDec, rawRA, rawDec): skyFromRaw and rawFromSky of oafe_pointing (double),
# including the pole clamp, the 2 degree cap (BIG) and the RA wrap
SKY_RAW = [
    ("REAL", 77.7, 10, 20, 1, 9.755441846749, 20.149362165938, 10.245830013553, 19.852117150891),
    ("REAL", 77.7, 200, -35, -1, 200.817733226623, -35.083572191713, 199.187951878471, -34.910678212967),
    ("REAL", 77.7, 300, 60, 1, 299.442097163395, 60.209778105918, 300.548420723840, 59.787776858391),
    ("REAL", 77.7, 120, 84, -1, 121.509284398930, 83.790221894082, 118.299909118796, 84.201931903629),
    ("REAL", 250, 45, -70, 1, 44.152502053683, -70.310257833031, 45.836103589580, -69.697388973894),
    ("REAL", 250, 350, 88, 1, 347.902812813572, 87.286537486438, 352.308212583774, 88.702979115033),
    ("BIG", 10, 100, 70, 1, 96.741743753172, 68.339236152193, 103.675798342812, 71.630361121778),
    ("BIG", 10, 100, -70, -1, 105.847608800326, -70.000000000000, 94.179002295296, -69.920995177341),
    ("REAL", 0, 359.9, 0, 1, 359.400000000000, -0.415793748636, 0.393296269257, 0.420094862576),
]


class Twin(unittest.TestCase):
    def test_delta_matches_the_cpp_test(self):
        for h, d, s, dh, dd in DELTA:
            got = D.delta(REAL, h, d, s)
            self.assertAlmostEqual(got[0], dh, 8, (h, d, s))
            self.assertAlmostEqual(got[1], dd, 8, (h, d, s))

    def test_sky_and_raw_match_the_cpp_library(self):
        for name, lst, ra, dec, s, sra, sdec, rra, rdec in SKY_RAW:
            t = REAL if name == "REAL" else BIG
            for got, want in ((D.sky_from_raw(t, lst, ra, dec, s), (sra, sdec)),
                              (D.raw_from_sky(t, lst, ra, dec, s), (rra, rdec))):
                self.assertAlmostEqual(got[0], want[0], 7, (name, lst, ra, dec, s))
                self.assertAlmostEqual(got[1], want[1], 7, (name, lst, ra, dec, s))

    def test_zero_terms_are_the_identity(self):
        self.assertEqual(D.delta([0] * 6, 33.0, 12.0, 1), (0.0, 0.0))
        self.assertEqual(D.raw_from_sky([0] * 6, 5.0, 100.0, -20.0, -1), (100.0, -20.0))


class Pictures(unittest.TestCase):
    def test_committed_pictures_are_current(self):
        pics = D.generate()
        self.assertEqual(len(pics), 6)
        for name, svg in pics.items():
            path = D.OUT / name
            self.assertTrue(path.exists(), f"{name} missing: run tools/pointing_diagrams/diagrams.py --png")
            self.assertEqual(path.read_text(encoding="utf-8"), svg,
                             f"{name} is stale: run tools/pointing_diagrams/diagrams.py --png")
            png = path.with_suffix(".png").read_bytes()
            w, h = struct.unpack(">II", png[16:24])  # IHDR
            sw, sh = (int(v) for v in re.search(r'viewBox="0 0 (\d+) (\d+)"', svg).groups())
            self.assertEqual((w, h), (2 * sw, 2 * sh), f"{name}: PNG is stale, run diagrams.py --png")

    def test_plain_svg(self):
        for name, svg in D.generate().items():
            for bad in ("<script", "href", "@import", "<image", "url("):
                self.assertNotIn(bad, svg, name)


if __name__ == "__main__":
    unittest.main()
