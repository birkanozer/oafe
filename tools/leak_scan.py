#!/usr/bin/env python3
"""Scans release images (and text assets) for data from the computer that built them (docs/releasing.md).

  python tools/leak_scan.py FILE...             exit 0: clean, 1: findings (each printed with its offset), 2: bad call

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

tools/build_release.sh runs it on every image (locally and in .github/workflows/release.yml) and fails on a hit;
tools/sign_release.py runs it again before it signs anything.
"""
import argparse
import getpass
import os
import re
import socket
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
_SEG = rb"[^\x00-\x1f\x7f\\/:*?\"<>|]"  # a Windows path character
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


def machine_patterns(root=ROOT, personal=None, users=None, hosts=None, home=None):
    """The (label, pattern) list for this machine and repo. users/hosts/home default to the real ones (tests pass their own)."""
    if users is None:
        users = {os.environ.get(k, "") for k in ("USER", "USERNAME", "LOGNAME")}
        try:
            users.add(getpass.getuser())
        except Exception:
            pass
        users.add(Path.home().name)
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


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+", help="images or text assets to scan")
    ap.add_argument("--root", default=str(ROOT), help="repo root whose local configs and path are searched for")
    ap.add_argument("--personal", help=f"personal strings, one per line (default <root>/{PERSONAL})")
    a = ap.parse_args(argv)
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
