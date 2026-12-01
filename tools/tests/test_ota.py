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
            ota.check(409, {"ok": False, "error": "custom"}, "Link upload")
        with self.assertRaisesRegex(ota.OtaError, "--downgrade"):
            ota.check(409, {"ok": False, "error": "older"}, "Link upload")



class PartTest(unittest.TestCase):
    def test_names_map_to_their_part(self):
        for name, want in (("link", "link"), ("bridge", "link"), ("drive", "drive"), ("robin", "drive")):
            self.assertEqual(ota.part(name), want, name)
        for bad in ("", "esp32", "Link", "both"):
            with self.assertRaises(ota.OtaError):
                ota.part(bad)

    def test_github_goes_to_the_right_api(self):
        for name in ("link", "bridge"):
            self.assertEqual(ota.github_request(name, False), ("/api/update", {"github": "latest"}))
        for name in ("drive", "robin"):
            self.assertEqual(ota.github_request(name, True), ("/api/robin/update", {"install": "github", "downgrade": True}))
        with self.assertRaises(ota.OtaError):
            ota.github_request("esp32", False)

    def test_commands_dispatch_by_part(self):
        seen = []
        old = ota.cmd_bridge, ota.cmd_robin, ota.cmd_github
        try:
            ota.cmd_bridge = lambda a: seen.append(("upload", "link"))
            ota.cmd_robin = lambda a: seen.append(("upload", "drive"))
            ota.cmd_github = lambda a: seen.append(("github", ota.part(a.target)))
            for argv in (["link", "x.bin"], ["bridge", "x.bin"], ["drive", "x.bin"], ["robin", "x.bin"],
                         ["github", "link"], ["github", "bridge"], ["github", "drive"], ["github", "robin"]):
                ota.main(argv)
        finally:
            ota.cmd_bridge, ota.cmd_robin, ota.cmd_github = old
        self.assertEqual(seen, [("upload", "link"), ("upload", "link"), ("upload", "drive"), ("upload", "drive"),
                                ("github", "link"), ("github", "link"), ("github", "drive"), ("github", "drive")])


if __name__ == "__main__":
    unittest.main()
