"""Tests for tools/wiring_diagrams/diagrams.py: its pin tables match docs/wiring.md (and Iris's board file), the
committed SVGs are its current output and each PNG has the size of a 2x render of its SVG (the PNG's pixels are not
compared: Chrome builds differ), and the resistor colour bands match their values.

Run: python3 -m unittest discover -s tools/tests
"""
import re
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "wiring_diagrams"))
import diagrams as D  # noqa: E402

WIRING = (ROOT / "docs" / "wiring.md").read_text(encoding="utf-8")
BOARD = (ROOT / "firmware" / "iris" / "include" / "boards" / "esp32s3_cam.hpp").read_text(encoding="utf-8")


def table(heading):
    """Rows (cells stripped, ** and ⚠ dropped) of the first table after the '## <heading>...' line."""
    part = WIRING[WIRING.index("\n## " + heading):]
    rows = []
    for line in part.splitlines()[1:]:
        if line.startswith("|"):
            cells = [c.replace("**", "").replace("⚠", "").strip() for c in line.strip().strip("|").split("|")]
            if not set(cells[0]) <= set("-: "):
                rows.append(cells)
        elif rows:
            break
    return rows[1:]  # without the header row


def define(name):
    return int(re.search(r"#define %s (-?\d+)" % name, BOARD).group(1))


class MatchesWiring(unittest.TestCase):
    def test_steppers(self):
        got = {r[0]: tuple(r[1:6]) for r in table("Steppers")}
        self.assertEqual(got, D.STEPPERS)


    def test_link_cable(self):
        rows = {r[0]: r for r in table("OAC Iris")}
        self.assertEqual(set(rows), set(D.LINK_CABLE))
        for line, (contacts, motus_end, iris_end) in D.LINK_CABLE.items():
            self.assertEqual(rows[line][1], contacts, line)
            self.assertIn(motus_end, rows[line][2], line)
            self.assertIn(iris_end, rows[line][3], line)
        self.assertIn(D.CABLE_GND_PIN, rows["GND"][2])
        for line in ("D+", "D-"):
            self.assertIn("through " + D.SERIES_R, rows[line][2])
        self.assertEqual("GPIO%d" % define("OAC_MOTUS_RX_PIN"), D.LINK_CABLE["D+"][2])
        self.assertEqual("GPIO%d" % define("OAC_MOTUS_TX_PIN"), D.LINK_CABLE["D-"][2])

    def test_focus(self):
        pins = re.search(r"Focus ULN2003 IN1-IN4 \(camera module\): (.+)\.", WIRING).group(1).split(", ")
        self.assertEqual(tuple(pins), D.FOCUS)
        self.assertEqual(tuple("GPIO%d" % define("OAC_FOCUS_IN%d_PIN" % i) for i in range(1, 5)), D.FOCUS)

    def test_camera_power(self):
        self.assertIn("cable VBUS -> Mini-360 IN+; Mini-360 OUT+ (5.1 V) -> ESP32 5V pin and ULN2003 +", WIRING)
        self.assertIn("**%s electrolytic" % D.MINI360_CAPS[0], WIRING)
        self.assertIn("plus %s ceramic**" % D.MINI360_CAPS[1], WIRING)

    def test_supply_sense(self):
        self.assertIn("\n## Supply sense (J8, bed thermistor, %s)" % D.J8_SENSE_PIN, WIRING)
        self.assertIn("R21 100 Ω node → %s" % D.J8_SENSE_PIN, WIRING)
        rows = table("Supply sense")
        self.assertEqual(len(rows), len(D.SUPPLY_SENSE))
        for (part, frm, to), r in zip(D.SUPPLY_SENSE, rows):
            self.assertEqual(r[0], part)
            self.assertIn(frm, r[1])
            self.assertIn(to, r[2])

    def test_temp_sensor(self):
        self.assertEqual([tuple(r) for r in table("Camera temperature sensor")], D.TEMP_SENSOR)
        pin = int(D.TEMP_SENSOR[0][2][len("GPIO"):])
        self.assertTrue(1 <= pin <= 10, "an ADC1 pin")  # ADC2 does not work with WiFi on
        self.assertEqual(define("OAC_CAM_TEMP_PIN"), pin)  # the board file takes the pin the picture and wiring.md use
        used = {define(n) for n in re.findall(r"#define (OAC_\w+_PIN) -?\d+", BOARD) if n != "OAC_CAM_TEMP_PIN"}
        self.assertNotIn(pin, used | {0, 3, 17, 18, 43, 44, 45, 46})


class Bands(unittest.TestCase):
    def test_values(self):
        red, brown, black, orange, yellow, gold = "#d00", "#8b4513", "#111", "#ff8c00", "#f2d500", "#c9a227"
        self.assertEqual(D.bands("220 Ω"), [red, red, brown, gold])
        self.assertEqual(D.bands("10 kΩ 1 %"), [brown, black, orange, brown])
        self.assertEqual(D.bands("R_top 100 kΩ 1 %"), [brown, black, yellow, brown])
        self.assertEqual(D.bands("R_bot 10 kΩ 1 %"), [brown, black, orange, brown])

    def test_every_drawn_resistor(self):
        for value in (D.SERIES_R, D.SUPPLY_SENSE[0][0], D.SUPPLY_SENSE[1][0], D.TEMP_SENSOR[0][0]):
            D.bands(value)  # parses, two significant digits


class Pictures(unittest.TestCase):
    def test_committed_pictures_are_current(self):
        for name, svg in D.generate().items():
            path = D.OUT / name
            self.assertTrue(path.exists(), f"{name} missing: run tools/wiring_diagrams/diagrams.py --png")
            self.assertEqual(path.read_text(encoding="utf-8"), svg,
                             f"{name} is stale: run tools/wiring_diagrams/diagrams.py --png")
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
