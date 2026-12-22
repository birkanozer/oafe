"""tools/check_names.py: retired names in tracked files and file names, and what is left alone on purpose."""
import contextlib
import io
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import check_names  # noqa: E402


def run(files):
    """Tracks `files` ({path: text}) in a scratch repo; returns (exit code, stderr lines)."""
    with tempfile.TemporaryDirectory() as t:
        root = Path(t)
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        for name, text in files.items():
            p = root / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(text if isinstance(text, bytes) else text.encode())
            subprocess.run(["git", "add", name], cwd=root, check=True)
        err = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
            code = check_names.main(root)
        return code, err.getvalue().splitlines()


class CheckNames(unittest.TestCase):
    def test_every_retired_name_is_found_with_path_and_line(self):
        retired = ["OAFE", "oafe", "Oafe", "~/.oae-keys/x", "oae-bridge ", "oae-loc", "oae12345", "OAESTAR1", "OAETYCID",
                   "OAFH", "$OAE_RELEASE_KEY", "OAE_BRIDGE_VERSION", "firmware/link/", "firmware/drive", "firmware/robin",
                   "bridge-firmware.bin", "robin-robin_e3-firmware.bin", "robin-<env>-full.bin", "robin-*-firmware.bin",
                   "Link-and-Phone-Guide", "Bridge-and-Phone-Guide", "Robin-LCD-Guide", "Drive-LCD-Guide",
                   "robin-%s-firmware.bin", "robin-firmware.bin", "robin-full.bin", "firmware\\link\\x", "tools/robin_image.py",
                   "/api/robin/update", "bridge-release-ed25519.pem", "robin-settings-2026.json", "BridgeConfig.hpp",
                   "BridgeBoard", "Configuration_bridge.hpp", "RobinFw", "RobinUart", "RobinUpdate", "RobinClock"]
        for name in retired:
            code, out = run({"docs/a.md": f"fine\nsee {name} here\n"})
            self.assertEqual(code, 1, name)
            self.assertTrue(out[0].startswith("docs/a.md:2: see "), (name, out))

    def test_current_names_and_real_uses_pass(self):
        ok = ("OAC OAC_RELEASE_KEY ~/.oac-keys/release-ed25519.pem firmware/iris firmware/motus firmware/robin_e3 "
              "motus-robin_e3-firmware.bin iris-firmware.bin Iris-and-Phone-Guide Motus-LCD-Guide "
              "OAE the mount, OAE_nnnn.jpg, pins_OAE_V1, robin_e3, robin_nano_v3, Robin_nano_v3.bin, Robin E3, MKS_ROBIN_E3, "
              "wiring-robin-e3.png, firmware/robin_e3, ST-Link, a web link, the drive, #set-home-at-the-oae-marks")
        self.assertEqual(run({"docs/a.md": ok + "\n", "firmware/motus/pins_OAE_V1.hpp": "x\n"}), (0, []))

    def test_file_names_are_checked_too(self):
        code, out = run({"docs/wiki/Robin-LCD-Guide.md": "clean\n", "tools/oafe_console.py": "clean\n"})
        self.assertEqual(code, 1)
        self.assertEqual(sorted(l.split(":")[0] for l in out if ": file name" in l),
                         ["docs/wiki/Robin-LCD-Guide.md", "tools/oafe_console.py"])

    def test_changelog_is_checked_above_the_first_release_only(self):
        text = "# Changelog\n\n## Unreleased\n\n- no oafe here please\n\n## [v0.1.0] - 2026-01-01\n\n- oafe is history\n"
        code, out = run({"CHANGELOG.md": text})
        self.assertEqual((code, [l.split(": ")[0] for l in out if l.startswith("CHANGELOG")]), (1, ["CHANGELOG.md:5"]))
        self.assertEqual(run({"CHANGELOG.md": text.replace("no oafe here please", "ok")}), (0, []))

    def test_left_alone_on_purpose(self):
        old = "oafe oae-bridge firmware/link\n"
        files = {"plans/m1/design.md": old, "plans/archive/x/plan.md": old, "docs/DECISIONS.md": old, "reports/r/summary.md": old,
                 ".gitignore": "firmware/link/\nfirmware/drive/\nfirmware/robin/\n",
                 "tools/check_names.py": old, "tools/tests/test_check_names.py": old,
                 "firmware/iris/test/test_core/test_image_sig.cpp": old, "firmware/iris/tools/make_loader_test_sigs.py": old, "tools/tests/test_release_signing.py": old,
                 "CLAUDE.md": "rename line: was oafe <!-- check_names: ok -->\n", "bin/data.bin": b"\x00oafe\x00"}
        self.assertEqual(run(files), (0, []))
        code, out = run({"CLAUDE.md": "rename line: was oafe\n"})
        self.assertEqual(code, 1)
        for name, text in ((".gitignore", "# was firmware/link/ once\n"), ("docs/test_image_sig.cpp", old),  # not the listed path
                           ("firmware/iris/test/test_core/test_origin_check.cpp", old)):
            self.assertEqual(run({name: text})[0], 1, name)

    def test_summary_counts_by_top_folder(self):
        code, out = run({"app/a.js": "oafe\noafe\n", "docs/b.md": "oafe\n"})
        self.assertEqual(code, 1)
        self.assertIn("check_names: 3 retired names in 2 files (app 2, docs 1)", out)


if __name__ == "__main__":
    unittest.main()
