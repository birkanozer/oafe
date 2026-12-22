"""Fails when a tracked file, or a tracked file's name, still holds a retired project name (OAFE, Link, Drive, bridge, robin
for a part: the m28 rename to OpenAstroCam, Iris and Motus). Output is `path:line: text`, one per hit (line 0 = the file name).

Left alone on purpose: plans/ and reports/ (history), docs/DECISIONS.md and the released part of CHANGELOG.md, the
old-folder lines of .gitignore (OLD_FOLDERS), this script and its test, the tests that assert a
retired value is refused (RETIRED_TESTS), binary files, and any line carrying `check_names: ok` (the rename line in
CLAUDE.md). It cannot judge the plain words "Link", "Drive", "bridge" and "robin": those are read through by a reviewer.
Run by tools/gate.sh."""
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

OLD = re.compile(
    r"(?i:oafe)|(?<![\w-])oae-|oae12345|OAESTAR1|OAETYCID|OAFH|OAE_(?:RELEASE_KEY|BRIDGE_\w+)"
    r"|firmware[/\\](?:link|drive|robin)(?!\w)|bridge-firmware|bridge-release-ed25519"
    r"|robin-(?:[\w<>*{}$%]+-)?(?:firmware|full)\b|robin-settings-|robin_image|/api/robin"
    r"|(?:Link|Bridge)-and-Phone-Guide|(?:Robin|Drive)-LCD-Guide"
    r"|driveOld|bridgeOfficial|\b(?:norobin|nodrive)\b|Bridge(?:Config|Board)|Configuration_bridge|Robin(?:Fw|Uart|Update|Clock)")
MARKER = "check_names: ok"
SKIP_FILES = {"docs/DECISIONS.md", "tools/check_names.py", "tools/tests/test_check_names.py"}
OLD_FOLDERS = {"firmware/robin/", "firmware/link/", "firmware/drive/"}  # .gitignore keeps them ignored
# Tests (and the script that makes their vectors) that hold a retired signature domain, magic, host or folder to prove it is refused.
RETIRED_TESTS = {"tools/tests/test_release_signing.py", "firmware/iris/tools/make_loader_test_sigs.py"} | {
    f"firmware/iris/test/test_core/test_{n}.cpp" for n in ("image_sig", "loader", "catalog", "tycho", "objects", "sd_check", "names")}


def hits(path, text):
    """[(line number, line)] of retired names in one file (line 0: its name); text None = binary, not read."""
    if path.startswith(("plans/", "reports/")) or path in SKIP_FILES or path in RETIRED_TESTS:
        return []
    found = [(0, "file name")] if OLD.search(path) else []
    for n, line in enumerate((text or "").splitlines(), 1):
        if path == "CHANGELOG.md" and line.startswith("## [v"):
            break  # everything below the first release heading is history
        if OLD.search(line) and MARKER not in line and line.strip() not in OLD_FOLDERS:
            found.append((n, line.strip()[:160]))
    return found


def main(root=None):
    root = Path(root or Path(__file__).resolve().parent.parent)
    try:
        names = subprocess.run(["git", "ls-files", "-z"], cwd=root, capture_output=True, check=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        print(f"check_names: cannot list the tracked files: {e}", file=sys.stderr)
        return 1
    files, per_folder, bad = [f for f in names.decode("utf-8").split("\0") if f], Counter(), set()
    for f in files:
        try:
            data = (root / f).read_bytes()
        except OSError:
            continue  # tracked but deleted in the working tree
        text = None if b"\0" in data[:8192] else data.decode("utf-8", errors="replace")
        for n, line in hits(f, text):
            print(f"{f}:{n}: {line}", file=sys.stderr)
            per_folder[f.split("/")[0]] += 1
            bad.add(f)
    if bad:
        by = ", ".join(f"{k} {v}" for k, v in sorted(per_folder.items()))
        print(f"check_names: {sum(per_folder.values())} retired names in {len(bad)} files ({by})", file=sys.stderr)
        return 1
    print(f"check_names: no retired names in {len(files)} tracked files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
