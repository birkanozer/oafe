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
            ota.check(409, {"ok": False, "error": "custom"}, "bridge upload")
        with self.assertRaisesRegex(ota.OtaError, "--downgrade"):
            ota.check(409, {"ok": False, "error": "older"}, "bridge upload")


if __name__ == "__main__":
    unittest.main()
