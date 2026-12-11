"""Tests for tools/leak_scan.py (docs/releasing.md).

Run: .venv/Scripts/python.exe -m unittest discover -s tools/tests
"""
import contextlib
import io
import subprocess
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
        self.assertIn("windows path", self.rules("C:\\Users\\Ann Özer\\x.c\x00".encode()))  # UTF-8 user name
        self.assertIn("windows path", self.rules("C:\\Users\\Özer\\x.c\x00".encode("cp1254")))  # ANSI user name
        # Random image bytes that only look like "U:/..." (release v0.22.0-beta.3, bridge-firmware.bin 0x35862).
        self.assertNotIn("windows path", self.rules(
            b"U:/\xb0#\xf1\xa9\xd5\xe6\xee\xc08\xa2Nl\xe8.\xa4\xf8\xa1\xbb\xb1\xed\xcbz\xd5\\\xa3"))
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


class RepoScan(unittest.TestCase):
    """leak_scan --repo: the tracked text files of a (temporary) git repo."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name) / "work" / "oafe-copy"
        self.root.mkdir(parents=True)
        self.git("init", "-q")

    def tearDown(self):
        self.tmp.cleanup()

    def git(self, *args):
        subprocess.run(["git", "-C", str(self.root), *args], check=True, capture_output=True)

    def track(self, **files):
        for name, content in files.items():
            p = self.root / name.replace("_md", ".md").replace("_png", ".png")
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(content if isinstance(content, bytes) else content.encode("utf-8"))
        self.git("add", ".")

    def run_scan(self, personal=None, users=("jdoe",), home="C:/Users/jdoe", allow=()):
        pats, found = L.repo_patterns(self.root, personal=personal, users=set(users), home=Path(home))
        lines = []
        n = L.scan_repo(self.root, pats, allow=allow, out=lines.append)
        return n, lines, found

    def test_clean_repo(self):
        self.track(a_md="WiFi OAFE-Link, 192.168.4.1, https://github.com/birkanozer/oafe, birkanozer\n")
        n, lines, _ = self.run_scan(users=("birkanozer"[:5],))  # a prefix of the public owner name is no whole word
        self.assertEqual((n, lines), (0, []))

    def test_user_name_is_a_whole_unicode_word(self):
        self.track(a_md="by jdoe\n", b_md="jdoexyz\n", c_md="jdoeç gece\n")
        n, lines, _ = self.run_scan()
        self.assertEqual(n, 1)
        self.assertTrue(lines[0].startswith("a.md:1: [user name]"), lines)

    def test_home_folder_and_repo_path(self):
        self.track(a_md="x\nC:\\Users\\jdoe\\src\n", b_md="at /c/Users/jdoe/x\n",
                   c_md="in " + str(self.root.resolve()) + "\\x\n", d_md="in " + self.root.resolve().as_posix() + "/x\n")
        n, lines, _ = self.run_scan(home="C:/Users/jdoe")
        rules = {(l.split(":")[0], l.split("[")[1].split("]")[0]) for l in lines}
        self.assertIn(("a.md", "home folder"), rules)
        self.assertIn(("b.md", "home folder"), rules)
        self.assertIn(("c.md", "repo root"), rules)
        self.assertIn(("d.md", "repo root"), rules)
        self.assertIn("a.md:2: [home folder]", "\n".join(lines))

    def test_generic_ci_home_is_not_a_pattern(self):
        self.track(a_md="/home/runner/work/x and the runner\n")
        self.assertEqual(self.run_scan(users=("runner",), home="/home/runner")[0], 0)

    def test_lan_addresses(self):
        net = "192.168."  # split: the repo scan reads this file too
        self.track(a_md=f"ping {net}0.99 and {net}1.7\n", b_md=f"the Link is {net}4.1; {net}10.1\n")
        n, lines, _ = self.run_scan()
        self.assertEqual(n, 1)  # one per line and rule; the access point address and other ranges are fine
        self.assertTrue(lines[0].startswith("a.md:1: [LAN address]"), lines)

    def test_personal_list_present_and_missing(self):
        self.track(a_md="Moonfield Road\n", b_md="nothing\n")
        lst = Path(self.tmp.name) / "personal.txt"
        n, lines, found = self.run_scan(personal=lst)  # missing file
        self.assertEqual((n, found), (0, False))
        lst.write_text("# mine\nmoonfield road\nab\n", encoding="utf-8")
        n, lines, found = self.run_scan(personal=lst)
        self.assertEqual((n, found), (1, True))
        self.assertTrue(lines[0].startswith("a.md:1: [personal list]"))

    def test_local_config_strings(self):
        (self.root / "firmware/link/include").mkdir(parents=True)
        (self.root / "firmware/link/include/Configuration_bridge_local.hpp").write_text(
            '#define OAFE_HOME_WIFI_SSID "Kitchen-5G"\n')
        self.track(a_md="join Kitchen-5G\n")
        self.git("rm", "-q", "--cached", "firmware/link/include/Configuration_bridge_local.hpp")  # git-ignored in the real repo
        n, lines, _ = self.run_scan()
        self.assertEqual(n, 1)
        self.assertIn("[local config Configuration_bridge_local.hpp]", lines[0])

    def test_binary_files_are_skipped(self):
        self.track(a_png=b"\x89PNG\x00\x00jdoe\x00", b_md="clean\n")
        self.assertEqual(self.run_scan()[0], 0)

    def test_allow_list_is_exact_and_per_file(self):
        net = "192.168."
        self.track(a_md=f"test value {net}0.99\n", b_md=f"test value {net}0.99\n", c_md=f"{net}0.98 {net}0.99\n")
        n, lines, _ = self.run_scan(allow=(("a.md", f"{net}0.99"),))
        self.assertEqual(sorted(l.split(":")[0] for l in lines), ["b.md", "c.md"])  # not a.md; c.md's .98 is no exception

    def test_repo_allow_entries_exist(self):
        for name, s in L.REPO_ALLOW:
            self.assertTrue((Path(__file__).resolve().parent.parent.parent / name).is_file(), name)

    def test_main_exit_codes(self):
        self.track(a_md="hello\n")
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(L.main(["--repo", "--root", str(self.root), "--personal", str(self.root / "no.txt")]), 0)
            self.track(b_md="at 192.168." + "1.5\n")
            self.assertEqual(L.main(["--repo", "--root", str(self.root)]), 1)
            self.assertEqual(L.main(["--repo", "x.bin"]), 2)
        self.assertIn("personal list not found", out.getvalue())


if __name__ == "__main__":
    unittest.main()
