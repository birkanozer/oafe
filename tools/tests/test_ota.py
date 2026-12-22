"""tools/ota.py: the .sig check and the refusal hints (no network)."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import ota  # noqa: E402

HEX = "ab" * 64


class OtaTest(unittest.TestCase):
    def sig(self, text):
        with tempfile.NamedTemporaryFile("w", suffix=".sig", delete=False) as f:
            f.write(text + "\n")
        return ota.read_sig(f.name)

    def test_sig_versions(self):
        self.assertEqual(self.sig("0.16.0:" + HEX), "0.16.0:" + HEX)
        self.assertEqual(self.sig("0.16.0-beta.2:" + HEX), "0.16.0-beta.2:" + HEX)
        for bad in ("v0.16.0:" + HEX, "0.16.0-rc.1:" + HEX, "0.16.0:" + HEX[:-2], HEX):
            with self.assertRaises(ota.OtaError):
                self.sig(bad)

    def test_refusals(self):
        ota.check(202, {"ok": True}, "x")
        with self.assertRaisesRegex(ota.OtaError, "custom build"):
            ota.check(409, {"ok": False, "error": "custom"}, "Iris upload")
        with self.assertRaisesRegex(ota.OtaError, "--downgrade"):
            ota.check(409, {"ok": False, "error": "older"}, "Iris upload")



class PartTest(unittest.TestCase):
    def test_github_goes_to_the_right_api(self):
        self.assertEqual(ota.github_request("iris", False), ("/api/update", {"github": "latest"}))
        self.assertEqual(ota.github_request("motus", True), ("/api/motus/update", {"install": "github", "downgrade": True}))
        for bad in ("", "esp32", "Iris", "both", "link", "drive", "bridge", "robin"):
            with self.assertRaises(ota.OtaError, msg=bad):
                ota.github_request(bad, False)

    def test_commands_dispatch_by_part(self):
        seen = []
        old = ota.cmd_iris, ota.cmd_motus, ota.cmd_github
        try:
            ota.cmd_iris = lambda a: seen.append(("upload", "iris"))
            ota.cmd_motus = lambda a: seen.append(("upload", "motus"))
            ota.cmd_github = lambda a: seen.append(("github", a.target))
            for argv in (["iris", "x.bin"], ["motus", "x.bin"], ["github", "iris"], ["github", "motus"]):
                ota.main(argv)
            for old_name in ("link", "bridge", "drive", "robin"):
                with self.assertRaises(SystemExit):  # argparse refuses a name that is not a command
                    ota.main([old_name, "x.bin"])
        finally:
            ota.cmd_iris, ota.cmd_motus, ota.cmd_github = old
        self.assertEqual(seen, [("upload", "iris"), ("upload", "motus"), ("github", "iris"), ("github", "motus")])


if __name__ == "__main__":
    unittest.main()
