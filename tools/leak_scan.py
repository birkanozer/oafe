#!/usr/bin/env python3
"""Scans release images (and text assets) for data from the computer that built them (docs/releasing.md).

  python tools/leak_scan.py FILE...             exit 0: clean, 1: findings (each printed with its offset), 2: bad call
  python tools/leak_scan.py --repo              the same for every tracked text file (the gate runs it), see below

What counts as a leak:
  - absolute paths: Windows drive paths (C:\\..., D:/...), macOS and Linux home and temp folders (/Users/..., /home/...,
    /root/..., /Volumes/..., /tmp/..., /mnt/..., /media/..., /var/folders/...)
  - this machine: the user name (as a whole word), the host name, the home folder, the repo root
  - e-mail addresses
  - every string in a git-ignored local config present here (firmware/link/include/Configuration_bridge_local.hpp:
    WiFi names and passwords; firmware/drive/Configuration_local*.hpp) that is not also a committed default
  - each line of the git-ignored personal list .leak-scan-personal.txt in the repo root (or --personal FILE): names,
    places, network names, anything you never want in an image; '#' starts a comment
Public strings that are expected in an image (ALLOW: the repo name, the default access point) are blanked out first.

--repo scans every text file `git ls-files` lists (the repo is public): the personal list, the user name (a whole word),
this computer's home folder and repo path (also the main checkout's, when run in a git worktree; also as /c/Users/...),
the git-ignored local config strings, and home / modem LAN addresses (192.168.0.x, 192.168.1.x). Without a personal list
(CI, another computer) it checks the rest and says so. The exact exceptions are REPO_ALLOW (file, string).

tools/build_release.sh runs it on every image (locally and in .github/workflows/release.yml) and fails on a hit;
tools/sign_release.py runs it again before it signs anything.
"""
import argparse
import getpass
import os
import re
import socket
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PERSONAL = ".leak-scan-personal.txt"

# Expected public strings, blanked before the scan (case-insensitive): the GitHub repo the Link updates from and its
# Pages host (pages/loc.html), and the documented default access point name and password (CLAUDE.md D7). A repo
# rename changes the first entry (OAFE_RELEASE_REPO in firmware/link/include/Configuration_bridge.hpp).
ALLOW = (
    "birkanozer/oafe",
    "birkanozer.github.io",
    "OAFE-Link",
    "oafe12345",
    "OAFE-Bridge",  # the defaults up to v0.16 (the Link still recognises a stored old password)
    "oae12345",
)

# Account names every CI runner or container has: matched only inside the path rules, never as a bare word.
GENERIC_USERS = {"runner", "root", "user", "admin", "builder", "build", "ubuntu", "vagrant", "docker", "jenkins", "ci"}

# Exact rule hits that are chance bytes, not leaks (an exact entry, never a broad one: BACKLOG "Release pipeline").
CHANCE_HITS = {b"Z@N.Ld"}  # machine code in bridge-firmware.bin that reads as an e-mail (v0.21.1-beta.1)

_P = rb"[\x21-\x7e]"  # printable, no space
# A Windows path character: printable ASCII but the separators and reserved marks, or one well-formed UTF-8
# sequence (a user name like "Özer"), or high bytes next to a letter or digit (a cp1252/cp1254 name, Ö = 0xD6, as
# GCC on Windows may store __FILE__). Random image bytes rarely do either, so "U:/" plus junk is not a path.
_SEG = (rb"(?:[\x20-\x7e](?<![\\/:*?\"<>|])|[\xc2-\xdf][\x80-\xbf]|[\xe0-\xef][\x80-\xbf]{2}|[\xf0-\xf4][\x80-\xbf]{3}"
        rb"|[\x80-\xff]+(?=[A-Za-z0-9])|(?<=[A-Za-z0-9])[\x80-\xff])")
RULES = (
    ("windows path", re.compile(rb"(?<![A-Za-z0-9])[A-Za-z]:[\\/]" + _SEG + rb"{2,}[\\/]" + _SEG)),
    ("posix path", re.compile(rb"/(?:Users|home|root|Volumes|mnt|media|tmp|private/var|var/folders)/" + _P + rb"{2,}")),
    ("email", re.compile(rb"(?<![A-Za-z0-9._%+-])[A-Za-z0-9._%+-]{1,64}@[A-Za-z0-9-]{1,63}(?:\.[A-Za-z0-9-]{1,63})*"
                         rb"\.[A-Za-z]{2,24}(?![A-Za-z0-9-])")),
)


@dataclass
class Finding:
    offset: int
    rule: str
    text: str

    def __str__(self):
        return f"0x{self.offset:08X} [{self.rule}] {self.text}"


def _literal(label, s, word=False):
    """(label, compiled pattern) for a local string: case-insensitive, as UTF-8; word=True needs non-alnum around it."""
    pat = re.escape(s.encode("utf-8"))
    if word:
        pat = rb"(?<![A-Za-z0-9])" + pat + rb"(?![A-Za-z0-9])"
    return label, re.compile(pat, re.I)


def _path_forms(p):
    """A folder as it can appear in an image: with backslashes and with forward slashes."""
    p = str(p).rstrip("\\/")
    return {p, p.replace("\\", "/"), p.replace("/", "\\")}


def config_strings(root):
    """String literals of the git-ignored local configs present under root that are not committed defaults."""
    root = Path(root)
    local = [root / "firmware/link/include/Configuration_bridge_local.hpp"]
    local += sorted((root / "firmware/drive").glob("Configuration_local*.hpp"))
    committed = ""
    for f in [root / "firmware/link/include/Configuration_bridge.hpp",
              *sorted((root / "firmware/drive/Configuration_local_examples").glob("*.hpp"))]:
        if f.is_file():
            committed += f.read_text(encoding="utf-8", errors="replace")
    found = []
    for f in local:
        if not f.is_file():
            continue
        for line in f.read_text(encoding="utf-8", errors="replace").splitlines():
            line = line.split("//")[0]
            if line.lstrip().startswith("#include"):
                continue
            for s in re.findall(r'"((?:[^"\\]|\\.)*)"', line):
                if len(s) >= 4 and f'"{s}"' not in committed and s.lower() not in (a.lower() for a in ALLOW):
                    found.append((f.name, s))
    return found


def personal_strings(path):
    if not path or not Path(path).is_file():
        return []
    out = []
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        line = line.split("#")[0].strip()
        if len(line) >= 3:
            out.append(line)
    return out


def _local_users():
    users = {os.environ.get(k, "") for k in ("USER", "USERNAME", "LOGNAME")}
    try:
        users.add(getpass.getuser())
    except Exception:
        pass
    users.add(Path.home().name)
    return users


def machine_patterns(root=ROOT, personal=None, users=None, hosts=None, home=None):
    """The (label, pattern) list for this machine and repo. users/hosts/home default to the real ones (tests pass their own)."""
    if users is None:
        users = _local_users()
    if hosts is None:
        hosts = {os.environ.get(k, "") for k in ("COMPUTERNAME", "HOSTNAME")}
        try:
            hosts.add(socket.gethostname())
        except Exception:
            pass
    if home is None:
        home = Path.home()
    pats = []
    for u in sorted(u for u in users if u):
        if len(u) >= 3 and u.lower() not in GENERIC_USERS:
            pats.append(_literal("user name", u, word=True))
    for h in sorted(h for h in hosts if h):
        h = h.split(".")[0]
        if len(h) >= 3 and h.lower() != "localhost":
            pats.append(_literal("host name", h, word=True))
    for folder, label in ((home, "home folder"), (Path(root).resolve(), "repo root")):
        if folder and len(str(folder)) > 3:
            for form in _path_forms(folder):
                pats.append(_literal(label, form))
    for name, s in config_strings(root):
        pats.append(_literal(f"local config {name}", s))
    for s in personal_strings(personal if personal is not None else Path(root) / PERSONAL):
        pats.append(_literal("personal list", s))
    return pats


def _blank_allowed(data):
    data = bytearray(data)
    for a in ALLOW:
        for m in re.finditer(re.escape(a.encode()), data, re.I):
            data[m.start():m.end()] = bytes(m.end() - m.start())
    return bytes(data)


def _context(data, start, end):
    """The printable run around a hit, cut to ~100 characters."""
    a, b = start, end
    while a > 0 and start - a < 60 and 0x20 <= data[a - 1] < 0x7F:
        a -= 1
    while b < len(data) and b - end < 60 and 0x20 <= data[b] < 0x7F:
        b += 1
    return data[a:b].decode("latin-1")


def scan(data, patterns):
    """Findings in data (bytes) for the fixed RULES plus patterns, sorted by offset, one per spot. Paths (the RULES, the
    home folder, the repo root) are matched on the raw data, so an allowed string inside a path (~/oafe is the
    installer's default folder) cannot hide it; names and strings are matched with the ALLOW strings blanked."""
    blanked = _blank_allowed(data)
    hits = {}
    for label, rx in list(patterns) + list(RULES):  # the specific label wins a shared spot
        raw = label in PATH_LABELS or (label, rx) in RULES
        src = data if raw else blanked
        for m in rx.finditer(src):
            if raw and m.group() in CHANCE_HITS:
                continue
            hits.setdefault(m.start(), Finding(m.start(), label, _context(src, m.start(), m.end())))
    return [hits[k] for k in sorted(hits)]


PATH_LABELS = {"home folder", "repo root"}


def scan_files(files, patterns, out=print):
    """Scans each file; prints findings; returns the number of findings."""
    total = 0
    for f in files:
        found = scan(Path(f).read_bytes(), patterns)
        for x in found[:50]:
            out(f"{f}: {x}")
        if len(found) > 50:
            out(f"{f}: ... {len(found) - 50} more")
        total += len(found)
    return total


# --repo: the tracked files (docs/releasing.md "Leak protection"). Exact (file, string) exceptions, never patterns: the
# string is blanked in that file before the scan. Add an entry only for a generic value that is not a leak.
REPO_ALLOW = (
    ("firmware/drive/unit_tests/test_core/meade/test_MeadeExtra.cpp", "192.168." "1.10"),  # upstream's test value (WL status)
)  # this file and its tests split their LAN address literals ("192.168." + ...) instead of listing entries here
LAN_RULE = ("LAN address", re.compile(r"(?<!\d)192\.168\.[01]\.\d{1,3}(?!\d)"))


def _word_str(s):
    return re.compile(r"(?<!\w)" + re.escape(s) + r"(?!\w)", re.I)  # a Unicode word: a name followed by a letter is another word


def _lit_str(s, end=False):
    """Literal, case-insensitive; end=True: not followed by a word character (C:/Users/ann is not C:/Users/anna)."""
    return re.compile(re.escape(s) + (r"(?!\w)" if end else ""), re.I)


def _repo_path_forms(p):
    forms = _path_forms(p)
    m = re.match(r"^([A-Za-z]):[\\/](.*)$", str(p).rstrip("\\/"))
    if m:  # Git Bash / MSYS: /d/Dev/...
        forms.add("/" + m.group(1).lower() + "/" + m.group(2).replace("\\", "/"))
    return forms


def _main_checkout(root):
    """The main checkout when root is a git worktree of it (its local configs and personal list live there), else None."""
    try:
        r = subprocess.run(["git", "-C", str(root), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                           capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError):
        return None
    common = Path(r.stdout.strip())
    return common.parent.resolve() if common.name == ".git" and common.parent.resolve() != Path(root).resolve() else None


def repo_patterns(root=ROOT, personal=None, users=None, home=None):
    """((label, pattern) list, personal list found?) for the tracked-file scan; users/home default to the real ones."""
    roots = [Path(root).resolve()]
    main = _main_checkout(root)
    if main:
        roots.append(main)
    users = _local_users() if users is None else users
    home = Path.home() if home is None else home
    pats = [("user name", _word_str(u)) for u in sorted(u for u in users if u)
            if len(u) >= 3 and u.lower() not in GENERIC_USERS]
    folders = [(r, "repo root") for r in roots]
    if len(str(home)) > 3 and home.name.lower() not in GENERIC_USERS:  # not the CI runner's /home/runner
        folders.append((home, "home folder"))
    for folder, label in folders:
        pats += [(label, _lit_str(f, end=True)) for f in sorted(_repo_path_forms(folder))]
    for r in roots:
        pats += [(f"local config {name}", _lit_str(s)) for name, s in config_strings(r)]
    plist = [Path(personal)] if personal else [r / PERSONAL for r in roots]
    found = next((p for p in plist if p.is_file()), None)
    if found:
        pats += [("personal list", _lit_str(s)) for s in personal_strings(found)]
    return pats + [LAN_RULE], found is not None


def repo_files(root):
    r = subprocess.run(["git", "-C", str(root), "ls-files", "-z"], capture_output=True, check=True)
    return [f for f in r.stdout.decode("utf-8").split("\0") if f]


def scan_repo(root, patterns, files=None, allow=REPO_ALLOW, out=print):
    """Scans the tracked text files (binary ones are skipped); prints file:line: [rule] text; returns the finding count."""
    root = Path(root)
    total = 0
    for f in repo_files(root) if files is None else files:
        p = root / f
        if not p.is_file():
            continue
        data = p.read_bytes()
        if b"\0" in data[:8192]:
            continue
        orig = data.decode("utf-8", errors="replace")
        text = orig
        for name, s in allow:
            if name == Path(f).as_posix():
                text = text.replace(s, " " * len(s))
        lines = orig.split("\n")
        seen = set()
        for label, rx in patterns:
            for m in rx.finditer(text):
                n = text.count("\n", 0, m.start())
                if (n, label) not in seen:
                    seen.add((n, label))
                    out(f"{f}:{n + 1}: [{label}] {lines[n].strip()[:120]}")
                    total += 1
    return total


def main_repo(a):
    pats, found = repo_patterns(a.root, a.personal)
    if not found:
        print(f"leak_scan: personal list not found ({a.personal or PERSONAL}); checked the other rules only")
    n = scan_repo(a.root, pats)
    if n:
        print(f"leak_scan: {n} finding(s) in tracked files: no personal details in a public repo (CLAUDE.md)", file=sys.stderr)
        return 1
    print("leak_scan: tracked files clean")
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="*", help="images or text assets to scan")
    ap.add_argument("--repo", action="store_true", help="scan the tracked files of --root instead of FILE...")
    ap.add_argument("--root", default=str(ROOT), help="repo root whose local configs and path are searched for")
    ap.add_argument("--personal", help=f"personal strings, one per line (default <root>/{PERSONAL})")
    a = ap.parse_args(argv)
    if a.repo:
        if a.files:
            print("leak_scan: --repo takes no FILE arguments", file=sys.stderr)
            return 2
        return main_repo(a)
    if not a.files:
        ap.error("give FILE... or --repo")
    missing = [f for f in a.files if not Path(f).is_file()]
    if missing:
        print(f"leak_scan: no such file: {', '.join(missing)}", file=sys.stderr)
        return 2
    n = scan_files(a.files, machine_patterns(a.root, a.personal))
    if n:
        print(f"leak_scan: {n} finding(s): not a releasable image (docs/releasing.md)", file=sys.stderr)
        return 1
    print(f"leak_scan: clean ({len(a.files)} file(s))")
    return 0


if __name__ == "__main__":
    sys.exit(main())
