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


def motus_image(size=4096, fill=0x5A):
    """A minimal STM32 image: initial SP in RAM, Thumb reset vector in flash, then filler."""
    head = (0x2000C000).to_bytes(4, "little") + (0x08000101).to_bytes(4, "little")
    return head + bytes([fill]) * (size - len(head))


class SignedMessage(unittest.TestCase):
    def test_iris_format_is_unchanged(self):
        """Iris verifies exactly this (core/ImageSig signedMessage): never change it."""
        self.assertEqual(S.signed_message("1.2.3", b"abc").hex(),
                         "8b5624e5abcca080005a0dd49975db343b0ac1599c6b9672239a18758c3e612c"
                         "7e12517856cba123e9d9bcc4c999f2cd1c992b04d1749db96290f8901e0b7a32")
        # the message of the retired domain "oae-bridge " is another one
        self.assertNotEqual(S.signed_message("1.2.3", b"abc", b"oae-bridge ").hex(),
                            S.signed_message("1.2.3", b"abc").hex())

    def test_domains_differ(self):
        self.assertEqual(S.asset_domain("release/v1/motus-firmware.bin"), S.MOTUS_DOMAIN)
        self.assertEqual(S.asset_domain("stars.bin"), b"oac-asset stars.bin ")
        msgs = {S.signed_message("1.2.3", b"abc", d) for d in (S.IRIS_DOMAIN, S.MOTUS_DOMAIN, S.asset_domain("x.bin"))}
        self.assertEqual(len(msgs), 3)

    def test_versions_are_at_most_15_characters(self):
        """The devices sign over 15 characters of the version (OacSig signedMessage): sign_release takes no longer one."""
        import re
        for v in ("0.16.0", "0.16.0-beta.10", "0.16.10-beta.10"):
            self.assertTrue(re.fullmatch(S.VERSION, v), v)
        for v in ("0.16.10-beta.100", "999.999.999-beta.999"):
            self.assertFalse(re.fullmatch(S.VERSION, v), v)
            self.assertFalse(re.fullmatch(r"v(" + S.VERSION + r")", "v" + v), v)
            self.assertEqual(S.VERSION_RE.findall(b"OAC_IRIS_VERSION=" + v.encode() + b"\x00"), [])
        self.assertEqual(S.VERSION_RE.findall(b"OAC_IRIS_VERSION=0.16.10-beta.10\x00"), [b"0.16.10-beta.10"])

    def test_motus_build_reads_beta_versions(self):
        """firmware/motus/scripts/oac_version.py takes every version sign_release.py signs (the beta channel too)."""
        import re
        src = (Path(__file__).resolve().parents[2] / "firmware" / "motus" / "scripts" / "oac_version.py").read_text(encoding="utf-8")
        pattern = re.search(r"re\.search\(r'(.+?)',\s*$", src, re.M).group(1)
        for v in ("0.16.0", "0.16.0-beta.1", "1.2.3-beta.100"):
            self.assertEqual(re.search(pattern, f'#define OAC_IRIS_VERSION "{v}"').group(1), v)
        self.assertIsNone(re.search(pattern, '#define OAC_IRIS_VERSION "0.16.0-rc1"'))

    def test_stm32_image_check(self):
        self.assertIsNone(S.stm32_image_problem(motus_image()))
        self.assertIn("bytes", S.stm32_image_problem(motus_image(size=S.MOTUS_FLASH + 4)))
        self.assertIn("stack", S.stm32_image_problem((0x12345678).to_bytes(4, "little") + motus_image()[4:]))
        self.assertIn("stack", S.stm32_image_problem((0x2000C004).to_bytes(4, "little") + motus_image()[4:]))  # past 48 KB
        bad_reset = motus_image()[:4] + (0x08000100).to_bytes(4, "little") + motus_image()[8:]
        self.assertIn("reset", S.stm32_image_problem(bad_reset))


class MotusReleaseCheck(unittest.TestCase):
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

    def write(self, data, version, domain=S.MOTUS_DOMAIN, key=None):
        img, sig = self.dir / "motus-firmware.bin", self.dir / "motus-firmware.bin.sig"
        img.write_bytes(data)
        sig.write_text(f"{version}:{S.sign_bytes(key or self.key, data, version, domain).hex()}\n", encoding="ascii")
        return img, sig

    def test_good_image_passes(self):
        img, sig = self.write(motus_image(), "0.15.0")
        self.assertEqual(I.verify_motus_image(img, sig, "v0.15.0"), "0.15.0")

    def test_refusals(self):
        cases = {
            "older release replayed": (motus_image(), "0.14.0", S.MOTUS_DOMAIN, None, "signed as 0.14.0"),
            "iris-domain signature": (motus_image(), "0.15.0", S.IRIS_DOMAIN, None, "BAD signature"),
            "retired controller domain": (motus_image(), "0.15.0", b"oafe-robin ", None, "BAD signature"),
            "retired bridge domain": (motus_image(), "0.15.0", b"oae-bridge ", None, "BAD signature"),
            "other key": (motus_image(), "0.15.0", S.MOTUS_DOMAIN, S.Ed25519PrivateKey.generate(), "BAD signature"),
            "too big for the flash": (motus_image(size=S.MOTUS_FLASH + 16), "0.15.0", S.MOTUS_DOMAIN, None, "not a Robin"),
        }
        for label, (data, ver, domain, key, msg) in cases.items():
            img, sig = self.write(data, ver, domain, key)
            with self.assertRaisesRegex(I.InstallError, msg, msg=label):
                I.verify_motus_image(img, sig, "v0.15.0")

    def test_full_image_needs_a_good_app_part(self):
        import motus_image as R
        app = bytearray(4096)
        app[0:8] = (0x2000C000).to_bytes(4, "little") + (0x08004301).to_bytes(4, "little")
        hdr = bytearray(64)
        hdr[0:12] = (R.MAGIC).to_bytes(4, "little") + (1).to_bytes(2, "little") + (3001).to_bytes(2, "little") + \
            (1).to_bytes(4, "little")
        hdr[12:18] = b"0.15.0"
        hdr[36:40] = b"\xff" * 4
        app[R.HEADER_OFFSET:R.HEADER_OFFSET + 64] = hdr
        app = R.patch(bytes(app))
        full = R.combine(motus_image(size=8192), app)
        img, sig = self.write(full, "0.15.0")
        self.assertEqual(I.verify_motus_image(img, sig, "v0.15.0", app_at=0x4000), "0.15.0")
        broken = bytearray(full)
        broken[0x4000 + 3000] ^= 1
        img, sig = self.write(bytes(broken), "0.15.0")
        with self.assertRaisesRegex(I.InstallError, "CRC"):
            I.verify_motus_image(img, sig, "v0.15.0", app_at=0x4000)

    def test_tampered_image_and_missing_sig(self):
        img, sig = self.write(motus_image(), "0.15.0")
        img.write_bytes(motus_image(fill=0x5B))
        with self.assertRaisesRegex(I.InstallError, "BAD signature"):
            I.verify_motus_image(img, sig, "v0.15.0")
        sig.unlink()
        with self.assertRaisesRegex(I.InstallError, "signature check"):
            I.verify_motus_image(img, sig, "v0.15.0")


class FakeResponse(io.BytesIO):
    def __enter__(self):
        return self

    def __exit__(self, *a):
        return False


class ReleaseCache(unittest.TestCase):
    """The cache is keyed by tag + SHA-256 and a file that no longer matches is downloaded again."""

    def test_stale_cache_redownloaded_and_bad_download_refused(self):
        good = motus_image()
        served = {"data": good}
        rel = {"tag_name": "v0.15.0", "assets": [{"name": "motus-firmware.bin", "browser_download_url": "https://x/motus",
                                                  "digest": "sha256:" + hashlib.sha256(good).hexdigest()}]}

        def urlopen(req, timeout=None, context=None):
            url = req.full_url if hasattr(req, "full_url") else req
            return FakeResponse(json.dumps(rel).encode() if "api.github.com" in url else served["data"])

        I.CACHE_DIR.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=I.CACHE_DIR) as tmp, \
                mock.patch.object(I, "CACHE_DIR", Path(tmp)), mock.patch.object(I.urllib.request, "urlopen", urlopen), \
                mock.patch.object(I, "OUT", I.Out()), contextlib.redirect_stdout(io.StringIO()):
            files, tag = I.fetch_release(["motus-firmware.bin"])
            path = files["motus-firmware.bin"]
            self.assertEqual(path.read_bytes(), good)
            self.assertIn(hashlib.sha256(good).hexdigest()[:16], str(path))
            path.write_bytes(b"swapped")  # a file changed in the cache
            files, _ = I.fetch_release(["motus-firmware.bin"])
            self.assertEqual(files["motus-firmware.bin"].read_bytes(), good)
            served["data"] = b"tampered on the way"
            with self.assertRaisesRegex(I.InstallError, "SHA-256"):
                I.fetch_release(["motus-firmware.bin"], fresh=True)


def iris_image(version="1.2.3", extra=b""):
    """A minimal Iris image: ESP header byte, filler, one version marker."""
    return b"\xe9" + bytes(4095) + f"OAC_IRIS_VERSION={version}\x00".encode() + extra


class SignWorkflowImages(unittest.TestCase):
    """tools/sign_release.py release: picks the right run, checks, scans, signs (gh mocked, no network)."""

    ASSETS = ["iris-firmware.bin", "motus-firmware.bin"]

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        self.key = S.Ed25519PrivateKey.generate()
        self.keyfile = self.dir / "key.pem"
        self.keyfile.write_bytes(self.key.private_bytes(S.serialization.Encoding.PEM, S.serialization.PrivateFormat.PKCS8,
                                                        S.serialization.NoEncryption()))
        pub = S.raw_public(self.key)
        self.patches = [mock.patch.object(S, "firmware_public", lambda: pub),
                        mock.patch.object(S, "source_version", lambda: "9.9.9")]  # the checkout is not at the tag
        for p in self.patches:
            p.start()

    def tearDown(self):
        for p in self.patches:
            p.stop()
        self.tmp.cleanup()

    def fill(self, folder, iris=None, motus=None, sums_extra=""):
        folder.mkdir(parents=True, exist_ok=True)
        files = {"iris-firmware.bin": iris or iris_image(), "motus-firmware.bin": motus or motus_image()}
        lines = []
        for name, data in files.items():
            (folder / name).write_bytes(data)
            lines.append(f"{hashlib.sha256(data).hexdigest()}  {name}")
        (folder / "SHA256SUMS").write_text("\n".join(lines) + "\n" + sums_extra)

    def sign(self, folder):
        with contextlib.redirect_stdout(io.StringIO()):
            return S.sign_folder(folder, "1.2.3", str(self.keyfile), self.ASSETS, patterns=[])

    def test_good_folder_is_signed_as_the_tag(self):
        f = self.dir / "ok"
        self.fill(f)
        out = self.sign(f)
        self.assertEqual(sorted(p.name for p in out), sorted(self.ASSETS + [a + ".sig" for a in self.ASSETS]))
        self.assertTrue((f / "motus-firmware.bin.sig").read_text().startswith("1.2.3:"))
        self.assertTrue((f / "iris-firmware.bin.sig").read_text().startswith("1.2.3:"))

    def test_refusals_sign_nothing(self):
        cases = {
            "tampered": dict(after=lambda f: (f / "motus-firmware.bin").write_bytes(motus_image(fill=1))),
            "extra asset listed": dict(sums_extra="00  other.bin\n"),
            "missing asset": dict(after=lambda f: (f / "motus-firmware.bin").unlink()),
            "leak": dict(motus=motus_image()[:-20] + b"/home/ann/oac/x.c\x00\x00"),
            "other version": dict(iris=iris_image("1.2.2")),
        }
        for name, c in cases.items():
            with self.subTest(name):
                f = self.dir / name.replace(" ", "_")
                self.fill(f, iris=c.get("iris"), motus=c.get("motus"), sums_extra=c.get("sums_extra", ""))
                if "after" in c:
                    c["after"](f)
                with self.assertRaises(SystemExit), contextlib.redirect_stdout(io.StringIO()):
                    self.sign(f)
                if name != "other version":  # every check before the first signature
                    self.assertEqual(list(f.glob("*.sig")), [])

    def test_iris_image_signed_under_the_retired_domain_is_refused(self):
        img = self.dir / "iris-firmware.bin"
        data = iris_image("1.2.3")
        img.write_bytes(data)
        sig_file = self.dir / "iris-firmware.bin.sig"
        sig_file.write_text(f"1.2.3:{S.sign_bytes(self.key, data, '1.2.3', S.IRIS_DOMAIN).hex()}\n", encoding="ascii")
        self.assertIn("good signature", S.sign_or_verify("verify", img, str(self.keyfile), "1.2.3"))  # positive control
        sig_file.write_text(f"1.2.3:{S.sign_bytes(self.key, data, '1.2.3', b'oae-bridge ').hex()}\n", encoding="ascii")
        with self.assertRaisesRegex(SystemExit, "does NOT verify"):
            S.sign_or_verify("verify", img, str(self.keyfile), "1.2.3")

    def test_matrix_build_only_and_combine_lines(self):
        text = "\n".join(["firmware/iris esp32s3cam iris-firmware.bin",
                          "firmware/motus robin_e3 motus-robin_e3-firmware.bin",
                          "firmware/loader robin_e3_loader -   # build only",
                          "=combine robin_e3_loader+robin_e3 motus-robin_e3-full.bin"])
        self.assertEqual(S.matrix_assets(text=text),
                         ["iris-firmware.bin", "motus-robin_e3-firmware.bin", "motus-robin_e3-full.bin"])
        # the repo's own list: Iris, the Robin E3 app for Iris and loader + app for the ST-Link
        self.assertEqual(S.matrix_assets(), ["iris-firmware.bin", "motus-robin_e3-firmware.bin", "motus-robin_e3-full.bin"])
        for name in S.matrix_assets()[1:]:
            self.assertEqual(S.asset_domain(name), S.MOTUS_DOMAIN)

    def test_run_must_be_built_from_the_tag_commit(self):
        runs = [
            {"databaseId": 1, "headSha": "aaa", "headBranch": "v1.2.3", "conclusion": "failure", "event": "push", "createdAt": "3"},
            {"databaseId": 2, "headSha": "bbb", "headBranch": "dev", "conclusion": "success", "event": "push", "createdAt": "4"},
            {"databaseId": 3, "headSha": "aaa", "headBranch": "v1.2.3", "conclusion": "success", "event": "push", "createdAt": "2"},
            {"databaseId": 4, "headSha": "aaa", "headBranch": "v1.2.3", "conclusion": "success", "event": "push", "createdAt": "1"},
            # a manual run on a branch at the same commit: custom images (no tag), never signed
            {"databaseId": 5, "headSha": "aaa", "headBranch": "dev", "conclusion": "success", "event": "workflow_dispatch",
             "createdAt": "5"},
        ]
        self.assertEqual(S.find_run("v1.2.3", "aaa", runs)["databaseId"], 3)
        with self.assertRaises(SystemExit):
            S.find_run("v1.2.3", "ccc", runs)
        manual = [{"databaseId": 6, "headSha": "ddd", "headBranch": "v1.2.4", "conclusion": "success",
                   "event": "workflow_dispatch", "createdAt": "6"}]
        with self.assertRaises(SystemExit) as e:
            S.find_run("v1.2.4", "ddd", manual)
        self.assertIn("by hand", str(e.exception.code))

    def release(self, tag, upload, on_branch=True, release_exists=False):
        """Runs S.release with git/gh faked; returns (commands run, printed text)."""
        calls = []
        version = tag[1:]

        def fake_run(cmd):
            calls.append(cmd)
            if cmd[:2] == ["git", "-C"] and cmd[3] == "show":  # the tag's own matrix
                self.assertEqual(cmd[4], "aaa:tools/release_matrix.txt")
                return "# tag's list\nfirmware/iris esp32s3cam iris-firmware.bin\nfirmware/motus robin_e3 motus-firmware.bin\n"
            if cmd[:2] == ["git", "-C"]:
                return "aaa\n"
            if cmd[:3] == ["gh", "run", "list"]:
                return json.dumps([{"databaseId": 7, "headSha": "aaa", "headBranch": tag, "conclusion": "success",
                                    "event": "push", "createdAt": "1"}])
            if cmd[:3] == ["gh", "run", "download"]:
                self.fill(Path(cmd[cmd.index("--dir") + 1]), iris=iris_image(version))
            return ""

        def fake_succeeds(cmd):
            calls.append(cmd)
            if "merge-base" in cmd:
                return on_branch
            return release_exists  # gh release view

        import leak_scan
        with mock.patch.object(S, "ROOT", self.dir), mock.patch.object(S, "run", fake_run), \
                mock.patch.object(S, "succeeds", fake_succeeds), \
                mock.patch.object(S, "release_repo", lambda: "owner/repo"), \
                mock.patch.object(leak_scan, "machine_patterns", lambda *a, **k: []), \
                contextlib.redirect_stdout(io.StringIO()) as out:
            S.release(tag, str(self.keyfile), upload=upload)
        return calls, out.getvalue()

    def test_release_downloads_signs_and_uploads_only_when_asked(self):
        calls, out = self.release("v1.2.3", upload=False)
        self.assertIn(["git", "-C", str(self.dir), "merge-base", "--is-ancestor", "aaa", "origin/main"], calls)
        self.assertIn(["gh", "run", "download", "7", "--name", S.ARTIFACT + "-stable", "--dir",
                       str(self.dir / "release" / "v1.2.3"), "--repo", "owner/repo"], calls)
        self.assertFalse(any(c[:3] == ["gh", "release", "upload"] for c in calls))
        self.assertIn("gh release upload v1.2.3 release/v1.2.3/iris-firmware.bin", out)
        calls, _ = self.release("v1.2.3", upload=True, release_exists=True)
        self.assertTrue(any(c[:3] == ["gh", "release", "upload"] for c in calls))
        self.assertFalse(any(c[:3] == ["gh", "release", "create"] for c in calls))

    def test_beta_comes_from_dev_and_becomes_a_draft_prerelease(self):
        calls, _ = self.release("v1.3.0-beta.2", upload=True)
        self.assertIn(["git", "-C", str(self.dir), "merge-base", "--is-ancestor", "aaa", "origin/dev"], calls)
        self.assertTrue(any(c[:3] == ["gh", "run", "download"] and S.ARTIFACT + "-beta" in c for c in calls))
        create = [c for c in calls if c[:3] == ["gh", "release", "create"]][0]
        self.assertIn("--prerelease", create)
        self.assertIn("--draft", create)
        self.assertTrue((self.dir / "release" / "v1.3.0-beta.2" / "motus-firmware.bin.sig").read_text()
                        .startswith("1.3.0-beta.2:"))
        self.assertIn("--generate-notes", create)  # no CHANGELOG section for a beta
        (self.dir / "CHANGELOG.md").write_text("# Changelog\n\n## [v1.3.0] - 2026-12-02\n\n- Thing\n\n## [v1.2.0]\n\n- Old\n")
        stable = [c for c in self.release("v1.3.0", upload=True)[0] if c[:3] == ["gh", "release", "create"]][0]
        self.assertNotIn("--prerelease", stable)
        self.assertEqual(stable[stable.index("--notes") + 1], "- Thing")

    def test_tag_not_on_its_branch_or_malformed_is_refused(self):
        with self.assertRaises(SystemExit):
            self.release("v1.2.3", upload=False, on_branch=False)
        for tag in ("1.2.3", "v1.2.3-rc.1", "v1.2.3-beta", "v1.2"):
            with self.subTest(tag), self.assertRaises(SystemExit):
                S.channel(tag)
        self.assertEqual(S.channel("v1.2.3-beta.10"), "beta")

    def test_matrix_file(self):
        m = self.dir / "m.txt"
        m.write_text("# comment\n\nfirmware/iris  esp32s3cam  iris-firmware.bin\n"
                     "firmware/motus robin_e3 motus-x-firmware.bin combined.bin  # loader + app\n")
        self.assertEqual(S.matrix_assets(m), ["iris-firmware.bin", "motus-x-firmware.bin"])
        self.assertTrue(S.matrix_assets())  # the real one parses
        self.assertRegex(S.release_repo(), r"^[\w.-]+/[\w.-]+$")  # gh --repo


if __name__ == "__main__":
    unittest.main()
