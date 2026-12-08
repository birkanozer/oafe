"""Tests for tools/leak_scan.py (docs/releasing.md).

Run: .venv/Scripts/python.exe -m unittest discover -s tools/tests
"""
import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import leak_scan as L  # noqa: E402

BIN = bytes(range(256)) * 8  # binary filler with every byte value


class Scan(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name) / "repo"
        (self.root / "firmware/link/include").mkdir(parents=True)
        (self.root / "firmware/drive/Configuration_local_examples").mkdir(parents=True)
        (self.root / "firmware/link/include/Configuration_bridge.hpp").write_text(
            '#define OAFE_AP_SSID "OAFE-Link"\n#define OAFE_MDNS_HOST "oafe"\n#define OAFE_HOME_WIFI_SSID ""\n')

    def tearDown(self):
        self.tmp.cleanup()

    def pats(self, **kw):
        kw.setdefault("users", {"jdoe"})
        kw.setdefault("hosts", {"DESKTOP-AB12CD"})
        kw.setdefault("home", Path("C:/Users/jdoe"))
        return L.machine_patterns(self.root, **kw)

    def rules(self, data, **kw):
        return {f.rule for f in L.scan(BIN + data + BIN, self.pats(**kw))}

    def test_clean_image_passes(self):
        self.assertEqual(L.scan(BIN + b"esp32-hal-uart.c\x00./cores/esp32/main.cpp\x00http://oafe.local\x00" + BIN,
                                self.pats()), [])

    def test_absolute_paths(self):
        self.assertIn("windows path", self.rules(b"E:\\work\\proj\\x.c\x00"))
        self.assertIn("windows path", self.rules(b"e:/work/proj/x.c\x00"))
        for p in (b"/Users/ann/src/x.c", b"/home/ann/x.c", b"/root/.platformio/x", b"/Volumes/Disk/x", b"/tmp/build/x",
                  b"/var/folders/ab/x"):
            self.assertIn("posix path", self.rules(p + b"\x00"), p)

    def test_machine_strings(self):
        self.assertIn("user name", self.rules(b"by jdoe\x00"))
        self.assertNotIn("user name", self.rules(b"jdoexyz\x00"))  # whole words only
        self.assertIn("host name", self.rules(b"built on desktop-ab12cd\x00"))
        self.assertIn("home folder", self.rules(b"C:/Users/jdoe\x00"))
        self.assertIn("repo root", self.rules(str(self.root.resolve()).encode() + b"\x00"))

    def test_generic_ci_user_is_not_a_word_hit(self):
        self.assertEqual(self.rules(b"task runner\x00", users={"runner"}, home=Path("/home/runner")), set())
        self.assertIn("posix path", self.rules(b"/home/runner/work/x.c\x00", users={"runner"}))

    def test_email(self):
        self.assertIn("email", self.rules(b"mail ann.doe+x@example.co.uk now\x00"))
        self.assertNotIn("email", self.rules(b"user@host\x00"))  # no domain dot
        self.assertNotIn("email", self.rules(b"\x01Z@N.Ld!&j\x00"))  # allowed: chance bytes in the Link image

    def test_local_config_strings(self):
        (self.root / "firmware/link/include/Configuration_bridge_local.hpp").write_text(
            '#undef OAFE_HOME_WIFI_SSID\n#define OAFE_HOME_WIFI_SSID "Kitchen-5G"\n'
            '#define OAFE_HOME_WIFI_PASS "s3cretpass"  // "commentstring"\n#define OAFE_MDNS_HOST "oafe"\n')
        (self.root / "firmware/drive/Configuration_local_robin_e3.hpp").write_text(
            '#include "Configuration_local_examples/Configuration_local_robin_e3.hpp"\n#define SITE "Hilltop"\n')
        self.assertIn("local config Configuration_bridge_local.hpp", self.rules(b"kitchen-5g\x00"))
        self.assertIn("local config Configuration_bridge_local.hpp", self.rules(b"s3cretpass\x00"))
        self.assertIn("local config Configuration_local_robin_e3.hpp", self.rules(b"Hilltop\x00"))
        self.assertEqual(self.rules(b"oafe\x00commentstring\x00Configuration_local_examples\x00"), set())

    def test_personal_list(self):
        (self.root / L.PERSONAL).write_text("# my list\nMoonfield Road\n\nab\n")
        self.assertIn("personal list", self.rules(b"moonfield road\x00"))
        self.assertEqual(self.rules(b"ab\x00"), set())  # too short to be meaningful

    def test_allow_list(self):
        self.assertEqual(self.rules(b"birkanozer/oafe\x00https://birkanozer.github.io/oafe/loc.html\x00"
                                    b"OAFE-Link\x00oafe12345\x00OAFE-Bridge\x00oae12345\x00", users={"birkanozer"}), set())
        # an allowed string inside a local path never hides the path (~/oafe is the installer's default folder)
        self.assertIn("posix path", self.rules(b"/home/birkanozer/oafe/x.c\x00", users={"birkanozer"}))
        self.assertIn("windows path", self.rules(b"C:/Users/birkanozer/oafe/x.c\x00", users={"birkanozer"}))
        self.assertIn("home folder", self.rules(b"C:\\Users\\jdoe\\oafe-bridge\\x\x00"))

    def test_main_exit_codes(self):
        bad, good = self.root / "bad.bin", self.root / "good.bin"
        bad.write_bytes(BIN + b"/home/ann/x.c\x00")
        good.write_bytes(BIN)
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(L.main([str(good), "--root", str(self.root)]), 0)
            self.assertEqual(L.main([str(bad), str(good), "--root", str(self.root)]), 1)
            self.assertEqual(L.main([str(self.root / "none.bin")]), 2)
        self.assertIn("bad.bin: 0x", out.getvalue())


if __name__ == "__main__":
    unittest.main()
