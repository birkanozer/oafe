"""Tests for release signing (tools/sign_release.py) and the installer's --release checks (tools/installer.py).

Run: .venv/Scripts/python.exe -m unittest discover -s tools/tests
"""
import contextlib
import hashlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import installer as I  # noqa: E402
import sign_release as S  # noqa: E402


def robin_image(size=4096, fill=0x5A):
    """A minimal STM32 image: initial SP in RAM, Thumb reset vector in flash, then filler."""
    head = (0x2000C000).to_bytes(4, "little") + (0x08000101).to_bytes(4, "little")
    return head + bytes([fill]) * (size - len(head))


class SignedMessage(unittest.TestCase):
    def test_bridge_format_is_unchanged(self):
        """Bridges in the field verify exactly this (core/ImageSig signedMessage): never change it."""
        self.assertEqual(S.signed_message("1.2.3", b"abc").hex(),
                         "3b549bc709d95dc42dfbaa3a85dc60024e46a4281399d311e00dc88d959eec12"
                         "e1b423f20a9b7a60ddec7f166c05b54383340268a44aacafda59360d67b8ce8b")

    def test_domains_differ(self):
        self.assertEqual(S.asset_domain("release/v1/robin-firmware.bin"), S.ROBIN_DOMAIN)
        self.assertEqual(S.asset_domain("stars.bin"), b"oafe-asset stars.bin ")
        msgs = {S.signed_message("1.2.3", b"abc", d) for d in (S.BRIDGE_DOMAIN, S.ROBIN_DOMAIN, S.asset_domain("x.bin"))}
        self.assertEqual(len(msgs), 3)

    def test_stm32_image_check(self):
        self.assertIsNone(S.stm32_image_problem(robin_image()))
        self.assertIn("bytes", S.stm32_image_problem(robin_image(size=S.ROBIN_FLASH + 4)))
        self.assertIn("stack", S.stm32_image_problem((0x12345678).to_bytes(4, "little") + robin_image()[4:]))
        bad_reset = robin_image()[:4] + (0x08000100).to_bytes(4, "little") + robin_image()[8:]
        self.assertIn("reset", S.stm32_image_problem(bad_reset))


class RobinReleaseCheck(unittest.TestCase):
    def setUp(self):
        self.key = S.Ed25519PrivateKey.generate()
        self.pub = S.raw_public(self.key)
        self.patch = mock.patch.object(S, "firmware_public", lambda: self.pub)
        self.patch.start()
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.patch.stop()
        self.tmp.cleanup()

    def write(self, data, version, domain=S.ROBIN_DOMAIN, key=None):
        img, sig = self.dir / "robin-firmware.bin", self.dir / "robin-firmware.bin.sig"
        img.write_bytes(data)
        sig.write_text(f"{version}:{S.sign_bytes(key or self.key, data, version, domain).hex()}\n", encoding="ascii")
        return img, sig

    def test_good_image_passes(self):
        img, sig = self.write(robin_image(), "0.15.0")
        self.assertEqual(I.verify_robin_image(img, sig, "v0.15.0"), "0.15.0")

    def test_refusals(self):
        cases = {
            "older release replayed": (robin_image(), "0.14.0", S.ROBIN_DOMAIN, None, "signed as 0.14.0"),
            "bridge-domain signature": (robin_image(), "0.15.0", S.BRIDGE_DOMAIN, None, "BAD signature"),
            "other key": (robin_image(), "0.15.0", S.ROBIN_DOMAIN, S.Ed25519PrivateKey.generate(), "BAD signature"),
            "too big for the flash": (robin_image(size=S.ROBIN_FLASH + 16), "0.15.0", S.ROBIN_DOMAIN, None, "not a Robin"),
        }
        for label, (data, ver, domain, key, msg) in cases.items():
            img, sig = self.write(data, ver, domain, key)
            with self.assertRaisesRegex(I.InstallError, msg, msg=label):
                I.verify_robin_image(img, sig, "v0.15.0")

    def test_tampered_image_and_missing_sig(self):
        img, sig = self.write(robin_image(), "0.15.0")
        img.write_bytes(robin_image(fill=0x5B))
        with self.assertRaisesRegex(I.InstallError, "BAD signature"):
            I.verify_robin_image(img, sig, "v0.15.0")
        sig.unlink()
        with self.assertRaisesRegex(I.InstallError, "signature check"):
            I.verify_robin_image(img, sig, "v0.15.0")


class FakeResponse(io.BytesIO):
    def __enter__(self):
        return self

    def __exit__(self, *a):
        return False


class ReleaseCache(unittest.TestCase):
    """The cache is keyed by tag + SHA-256 and a file that no longer matches is downloaded again."""

    def test_stale_cache_redownloaded_and_bad_download_refused(self):
        good = robin_image()
        served = {"data": good}
        rel = {"tag_name": "v0.15.0", "assets": [{"name": "robin-firmware.bin", "browser_download_url": "https://x/robin",
                                                  "digest": "sha256:" + hashlib.sha256(good).hexdigest()}]}

        def urlopen(req, timeout=None, context=None):
            url = req.full_url if hasattr(req, "full_url") else req
            return FakeResponse(json.dumps(rel).encode() if "api.github.com" in url else served["data"])

        I.CACHE_DIR.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=I.CACHE_DIR) as tmp, \
                mock.patch.object(I, "CACHE_DIR", Path(tmp)), mock.patch.object(I.urllib.request, "urlopen", urlopen), \
                mock.patch.object(I, "OUT", I.Out()), contextlib.redirect_stdout(io.StringIO()):
            files, tag = I.fetch_release(["robin-firmware.bin"])
            path = files["robin-firmware.bin"]
            self.assertEqual(path.read_bytes(), good)
            self.assertIn(hashlib.sha256(good).hexdigest()[:16], str(path))
            path.write_bytes(b"swapped")  # a file changed in the cache
            files, _ = I.fetch_release(["robin-firmware.bin"])
            self.assertEqual(files["robin-firmware.bin"].read_bytes(), good)
            served["data"] = b"tampered on the way"
            with self.assertRaisesRegex(I.InstallError, "SHA-256"):
                I.fetch_release(["robin-firmware.bin"], fresh=True)


if __name__ == "__main__":
    unittest.main()
