#!/usr/bin/env python3
"""Signs release images: the bridge's (docs/architecture.md section 6 "Phone updates") and every other asset, such as
robin-robin_e3-firmware.bin (the app the bridge installs; the OAFE loader checks the signature again before it commits,
docs/loader-protocol.md) and robin-robin_e3-full.bin (loader + app, checked by tools/installer.py --release).

The bridge accepts a new image only with an Ed25519 signature over SHA-512("oae-bridge " + version + NUL +
SHA-512(file)), checked against the public key built into the firmware (oafe::kReleasePubKey in
firmware/common/oafe_loader/src/OafeReleaseKey.hpp); the version is the image's own marker (OAFE_BRIDGE_VERSION=..., from
firmware/link/src/core/Version.hpp), so an old image cannot pass as a new one (the bridge refuses images not newer than
itself). The private key never enters the repo: by default it lives in ~/.oae-keys/bridge-release-ed25519.pem (or
$OAFE_RELEASE_KEY; the older $OAE_RELEASE_KEY still works). The "oae-bridge " prefix and the ~/.oae-keys folder are kept
from before the OAFE rename: bridges in the field verify that exact prefix, and the key stays where it is.

  python tools/sign_release.py sign bridge-firmware.bin   writes bridge-firmware.bin.sig ("<version>:<128 hex>" +
                                                          newline), after checking the key matches the firmware's
                                                          public key and the image's version marker
  python tools/sign_release.py verify bridge-firmware.bin checks bridge-firmware.bin.sig against the firmware's key
  python tools/sign_release.py sign robin-robin_e3-firmware.bin  any other asset (no ESP header): signed over
                                                          SHA-512("oafe-robin " + version + NUL + SHA-512(file)) for
                                                          robin-*, "oafe-asset <name> " for other names; the version is
                                                          Version.hpp's (the release tag) or --version
  python tools/sign_release.py release vX.Y.Z [--upload]  the official release (docs/releasing.md): downloads the
                                                          images .github/workflows/release.yml built from the tag's
                                                          commit (gh), checks them against its SHA256SUMS and
                                                          tools/release_matrix.txt, re-runs tools/leak_scan.py, then
                                                          signs and verifies each as X.Y.Z in release/vX.Y.Z/;
                                                          --upload attaches them to the existing GitHub release
  python tools/sign_release.py publish vX.Y.Z             makes the release public (draft off) and copies docs/wiki
                                                          to the GitHub wiki (tools/sync_wiki.py)
  python tools/sign_release.py pubkey                     prints the public key (C array) and its SHA-256 fingerprint
  python tools/sign_release.py genkey                     creates a new key; refuses to overwrite one

Needs the `cryptography` package in the repo's .venv (the installer adds it; or `pip install cryptography` there).
Run it with the repo's Python: .venv/Scripts/python.exe tools/sign_release.py ...
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CONFIG = ROOT / "firmware" / "common" / "oafe_loader" / "src" / "OafeReleaseKey.hpp"  # the bridge and the loader build it in
DEFAULT_KEY = Path(os.environ.get("OAFE_RELEASE_KEY") or os.environ.get("OAE_RELEASE_KEY")
                   or Path.home() / ".oae-keys" / "bridge-release-ed25519.pem")

try:
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
except ImportError:
    sys.exit("sign_release: the 'cryptography' package is missing: run the installer (or pip install cryptography into the repo .venv)")


def raw_public(key):
    return key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)


def load_key(path):
    try:
        key = serialization.load_pem_private_key(Path(path).read_bytes(), password=None)
    except FileNotFoundError:
        sys.exit(f"sign_release: no key at {path}")
    if not isinstance(key, Ed25519PrivateKey):
        sys.exit(f"sign_release: {path} is not an Ed25519 key")
    return key


def firmware_public():
    """cfg::kReleasePubKey from OafeReleaseKey.hpp, as 32 bytes."""
    m = re.search(r"kReleasePubKey\[32\]\s*=\s*\{([^}]*)\}", CONFIG.read_text(encoding="utf-8"))
    if not m:
        sys.exit(f"sign_release: kReleasePubKey not found in {CONFIG}")
    b = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", m.group(1)))
    if len(b) != 32:
        sys.exit("sign_release: kReleasePubKey is not 32 bytes")
    return b


def c_array(pub):
    rows = [", ".join(f"0x{v:02x}" for v in pub[i:i + 16]) for i in (0, 16)]
    return "{" + ",\n ".join(rows) + "}"


def fingerprint(pub):
    return hashlib.sha256(pub).hexdigest()


BRIDGE_DOMAIN = b"oae-bridge "  # what bridges in the field verify: never change it
ROBIN_DOMAIN = b"oafe-robin "


def asset_domain(name):
    """The domain prefix of a non-bridge asset: a signature for one asset kind never passes for another."""
    name = Path(name).name
    if name.startswith("robin"):
        return ROBIN_DOMAIN
    if any(not (33 <= ord(c) < 127) for c in name):
        sys.exit(f"sign_release: asset name {name!r} must be printable ASCII without spaces")
    return b"oafe-asset " + name.encode("ascii") + b" "


def signed_message(version, data, domain=BRIDGE_DOMAIN):
    """What is signed (core/ImageSig signedMessage for the bridge): SHA-512(domain + version + NUL + SHA-512(data))."""
    return hashlib.sha512(domain + version.encode("ascii") + bytes(1) + hashlib.sha512(data).digest()).digest()


def sign_bytes(key, data, version, domain=BRIDGE_DOMAIN):
    return key.sign(signed_message(version, data, domain))


def verify_bytes(pub, data, sig, version, domain=BRIDGE_DOMAIN):
    try:
        Ed25519PublicKey.from_public_bytes(pub).verify(sig, signed_message(version, data, domain))
        return True
    except Exception:
        return False


ROBIN_FLASH = 256 * 1024  # STM32F103RC: the Robin E3 release image is written at 0x08000000
ROBIN_RAM_END = 0x2000C000  # its 48 KB SRAM ends here: the highest initial stack pointer. It must follow the board the
# signed image is for: another signed board (an F407 with 128 KB) needs its own value (robin_image.py RAM_END).


def stm32_image_problem(data, flash_size=ROBIN_FLASH):
    """Why data is not a plausible STM32 image for 0x08000000 (vector table, size), or None."""
    if not 1024 <= len(data) <= flash_size:
        return f"{len(data)} bytes, expected 1 KiB..{flash_size // 1024} KiB"
    sp, reset = int.from_bytes(data[0:4], "little"), int.from_bytes(data[4:8], "little")
    if not 0x20000000 < sp <= ROBIN_RAM_END:
        return f"initial stack pointer 0x{sp:08X} is not in RAM"
    if not (reset & 1 and 0x08000000 <= reset < 0x08000000 + flash_size):
        return f"reset vector 0x{reset:08X} is not a Thumb address in flash"
    return None


# A release version: X.Y.Z (stable, tag vX.Y.Z from main) or X.Y.Z-beta.N (beta, tag vX.Y.Z-beta.N from dev).
# At most 15 characters (VERSION_MAX): the devices sign over that many (firmware/common/oafe_loader OafeSig.cpp
# signedMessage, bridges in the field too) and the Robin image header holds 15, so a longer version is never signed.
VERSION_MAX = 15
VERSION = r"(?=[0-9a-z.\-]{5,15}(?![0-9a-z.\-]))[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}(?:-beta\.[0-9]{1,3})?"


def read_sig(path):
    """(version, signature bytes) from a .sig file ("<version>:<128 hex>"); raises ValueError / OSError."""
    ver, sig_hex = Path(path).read_text(encoding="ascii").strip().split(":")
    sig = bytes.fromhex(sig_hex)
    if len(sig) != 64 or not re.fullmatch(VERSION, ver):
        raise ValueError(f"{Path(path).name} is not <version>:<128 hex>")
    return ver, sig


VERSION_RE = re.compile(rb"OAFE_BRIDGE_VERSION=(" + VERSION.encode() + rb")\x00")


def image_version(data):
    """The version marker built into the image (net/Update.cpp); exactly one."""
    found = VERSION_RE.findall(data)
    if len(found) != 1:
        sys.exit(f"sign_release: {len(found)} version markers in the image (expected 1): not an OAFE Link build?")
    return found[0].decode("ascii")


def source_version():
    m = re.search(r'#define OAFE_BRIDGE_VERSION "([^"]+)"', (ROOT / "firmware" / "link" / "src" / "core" / "Version.hpp").read_text(encoding="utf-8"))
    return m.group(1) if m else None


def bridge(cmd, path, data, key_path, expect):
    """sign / verify a bridge image (ESP header, version marker inside). expect: the version the image must carry."""
    sig_path = Path(str(path) + ".sig")
    version = image_version(data)
    if cmd == "sign":
        key = load_key(key_path)
        if raw_public(key) != firmware_public():
            sys.exit("sign_release: this key does not match kReleasePubKey in OafeReleaseKey.hpp; bridges would refuse it")
        if version != expect:
            sys.exit(f"sign_release: the image says {version}, expected {expect}: rebuild first")
        sig = sign_bytes(key, data, version)
        assert verify_bytes(firmware_public(), data, sig, version)
        sig_path.write_text(f"{version}:{sig.hex()}\n", encoding="ascii", newline="\n")
        return f"{sig_path}: signed {len(data)} bytes as {version}, key {fingerprint(raw_public(key))[:16]}"
    try:
        sig_ver, sig_hex = sig_path.read_text(encoding="ascii").strip().split(":")
        sig = bytes.fromhex(sig_hex)
    except (FileNotFoundError, ValueError):
        sys.exit(f"sign_release: {sig_path} missing or not <version>:<hex>")
    if sig_ver != version or len(sig) != 64 or not verify_bytes(firmware_public(), data, sig, version):
        sys.exit(f"sign_release: {sig_path} does NOT verify against OafeReleaseKey.hpp's key and the image's version")
    if expect and version != expect:
        sys.exit(f"sign_release: {sig_path} is for version {version}, not {expect}")
    return f"{sig_path}: good signature for {len(data)} bytes, version {version}"


def asset(cmd, path, data, key_path, version):
    """sign / verify a non-bridge asset (no version marker inside: the version comes from Version.hpp or --version)."""
    sig_path = Path(str(path) + ".sig")
    domain = asset_domain(path)
    if domain == ROBIN_DOMAIN:
        problem = stm32_image_problem(data)
        if problem:
            sys.exit(f"sign_release: {path} does not look like an OAFE Drive image: {problem}")
    if cmd == "sign":
        version = version or source_version()
        if not version or not re.fullmatch(VERSION, version):
            sys.exit(f"sign_release: version {version!r} is not X.Y.Z or X.Y.Z-beta.N (give --version)")
        key = load_key(key_path)
        if raw_public(key) != firmware_public():
            sys.exit("sign_release: this key does not match kReleasePubKey in OafeReleaseKey.hpp; the installer would refuse it")
        sig = sign_bytes(key, data, version, domain)
        assert verify_bytes(firmware_public(), data, sig, version, domain)
        sig_path.write_text(f"{version}:{sig.hex()}\n", encoding="ascii", newline="\n")
        return (f"{sig_path}: signed {len(data)} bytes as {domain.decode().strip()} {version}, "
                f"key {fingerprint(raw_public(key))[:16]}")
    try:
        sig_version, sig = read_sig(sig_path)
    except (OSError, ValueError):
        sys.exit(f"sign_release: {sig_path} missing or not <version>:<hex>")
    if version and version != sig_version:
        sys.exit(f"sign_release: {sig_path} is for version {sig_version}, not {version}")
    if not verify_bytes(firmware_public(), data, sig, sig_version, domain):
        sys.exit(f"sign_release: {sig_path} does NOT verify against OafeReleaseKey.hpp's key")
    return f"{sig_path}: good signature for {len(data)} bytes, {domain.decode().strip()} {sig_version}"


def sign_or_verify(cmd, path, key_path, version=None):
    """One file. version: what a bridge image must carry (default Version.hpp's when signing) and what an asset is
    signed as or must be signed as."""
    data = Path(path).read_bytes()
    if data and data[0] == 0xE9:
        return bridge(cmd, path, data, key_path, version or (source_version() if cmd == "sign" else None))
    return asset(cmd, path, data, key_path, version)


# ════ release <tag>: sign the images the release workflow built (docs/releasing.md) ═══════════════════════════════════
MATRIX = ROOT / "tools" / "release_matrix.txt"
WORKFLOW = "release.yml"
ARTIFACT = "release-images"  # + "-stable" / "-beta": the upload names in .github/workflows/release.yml
SUMS = "SHA256SUMS"


def matrix_assets(path=MATRIX, text=None):
    """Asset names in tools/release_matrix.txt (or in its text), in order."""
    out = []
    for line in (Path(path).read_text(encoding="utf-8") if text is None else text).splitlines():
        cols = line.split("#")[0].split()
        if cols:
            if len(cols) < 3:
                sys.exit(f"sign_release: bad line in {path}: {line!r}")
            if cols[2] != "-":  # built for a later line (the OAFE loader for a =combine), not released
                out.append(cols[2])
    return out


def run(cmd):
    """stdout of a command (gh, git); exits with its error text when it fails."""
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8")
    except FileNotFoundError:
        sys.exit(f"sign_release: {cmd[0]} not found (GitHub CLI: https://cli.github.com, then `gh auth login`)")
    if p.returncode:
        sys.exit(f"sign_release: {' '.join(cmd)} failed: {(p.stderr or p.stdout).strip()}")
    return p.stdout


def release_repo():
    """owner/repo of the releases: OAFE_RELEASE_REPO in Configuration_bridge.hpp (what bridges download from)."""
    text = (ROOT / "firmware" / "link" / "include" / "Configuration_bridge.hpp").read_text(encoding="utf-8")
    m = re.search(r'#define OAFE_RELEASE_REPO "([^"/]+/[^"]+)"', text)
    if not m:
        sys.exit("sign_release: OAFE_RELEASE_REPO not found in Configuration_bridge.hpp")
    return m.group(1)


def tag_commit(tag):
    """The commit the local tag points to."""
    return run(["git", "-C", str(ROOT), "rev-parse", "--verify", f"refs/tags/{tag}^{{commit}}"]).strip()


def find_run(tag, sha, runs):
    """The newest successful release-workflow run started by the tag's push and built from its commit. A run from any
    other commit (an older tag) or a manual run (on a branch custom images, on the tag still not the push) never counts."""
    same = [r for r in runs if r.get("conclusion") == "success" and r.get("headSha") == sha]
    ok = [r for r in same if r.get("event") == "push"]
    if not ok and same:
        sys.exit(f"sign_release: the only successful {WORKFLOW} run for {tag} ({sha[:12]}) was started by hand "
                 f"({same[0].get('event')}), not by the tag's push: only a push run is signed. Re-run the tag's push run "
                 f"in GitHub (or delete and push the tag again), then sign")
    if not ok:
        sys.exit(f"sign_release: no successful {WORKFLOW} run for {tag} ({sha[:12]}): push the tag and wait for the "
                 f"workflow (gh run list --workflow {WORKFLOW})")
    ok.sort(key=lambda r: (r.get("headBranch") == tag, r.get("createdAt", "")), reverse=True)
    return ok[0]


def check_sums(folder, assets):
    """Every matrix asset is in the folder, nothing else is listed, and each matches SHA256SUMS. This proves the
    download is what the workflow uploaded, nothing more: the list comes in the same artifact."""
    folder = Path(folder)
    try:
        lines = (folder / SUMS).read_text(encoding="ascii").splitlines()
    except (OSError, ValueError):
        sys.exit(f"sign_release: {folder / SUMS} missing or unreadable")
    sums = {}
    for line in lines:
        if line.strip():
            digest, _, name = line.strip().partition("  ")
            sums[name.strip()] = digest.lower()
    if sorted(sums) != sorted(assets):
        sys.exit(f"sign_release: {SUMS} lists {sorted(sums)}, tools/release_matrix.txt says {sorted(assets)}")
    for name in assets:
        f = folder / name
        if not f.is_file() or hashlib.sha256(f.read_bytes()).hexdigest() != sums[name]:
            sys.exit(f"sign_release: {name} is missing or does not match {SUMS}: not signed")


def sign_folder(folder, version, key_path, assets, patterns=None):
    """check_sums and the leak scan first, then sign and verify every asset as version: nothing is signed unless every
    check passes. Returns the files to attach (images and their .sig)."""
    import leak_scan
    folder = Path(folder)
    check_sums(folder, assets)
    files = [folder / a for a in assets]
    if leak_scan.scan_files(files + [folder / SUMS], leak_scan.machine_patterns() if patterns is None else patterns):
        sys.exit("sign_release: tools/leak_scan.py found local data in the images: not signed (docs/releasing.md)")
    for f in files:
        f.with_name(f.name + ".sig").unlink(missing_ok=True)
    for f in files:
        print(sign_or_verify("sign", f, key_path, version))
    for f in files:
        print(sign_or_verify("verify", f, key_path, version))
    return files + [f.with_name(f.name + ".sig") for f in files]


def channel(tag):
    """'stable' for vX.Y.Z (from main), 'beta' for vX.Y.Z-beta.N (from dev); exits on anything else."""
    m = re.fullmatch(r"v(" + VERSION + r")", tag or "")
    if not m:
        sys.exit(f"sign_release: {tag!r} is not a release tag (vX.Y.Z or vX.Y.Z-beta.N)")
    return "beta" if "-beta." in tag else "stable"


CHANNEL_BRANCH = {"stable": "main", "beta": "dev"}


def succeeds(cmd):
    """True when a command (git, gh) exits 0; its output is dropped."""
    try:
        return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8").returncode == 0
    except FileNotFoundError:
        sys.exit(f"sign_release: {cmd[0]} not found")


def release_notes(tag):
    """The CHANGELOG.md section of the tag, or None (then GitHub writes notes from the commits)."""
    try:
        text = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    except OSError:
        return None
    m = re.search(r"^## \[" + re.escape(tag) + r"\][^\n]*\n(.*?)(?=^## \[|\Z)", text, re.S | re.M)
    return m.group(1).strip() if m else None


def release(tag, key_path, upload):
    """Downloads the release workflow's images for the tag, checks them, signs them; with upload, creates the GitHub
    release when it does not exist (a draft; a pre-release for a beta tag) and attaches them."""
    kind = channel(tag)
    sha = tag_commit(tag)
    branch = CHANNEL_BRANCH[kind]
    if not succeeds(["git", "-C", str(ROOT), "merge-base", "--is-ancestor", sha, f"origin/{branch}"]):
        sys.exit(f"sign_release: {tag} ({sha[:12]}) is not on origin/{branch}: {kind} tags come from {branch} "
                 f"(git fetch origin, docs/releasing.md)")
    repo = ["--repo", release_repo()]
    runs = json.loads(run(["gh", "run", "list", "--workflow", WORKFLOW, "--limit", "100", "--json",
                           "databaseId,headSha,headBranch,conclusion,event,createdAt", *repo]))
    found = find_run(tag, sha, runs)
    folder = ROOT / "release" / tag
    if folder.exists():
        shutil.rmtree(folder)
    folder.mkdir(parents=True)
    print(f"{kind} {tag}: run {found['databaseId']} ({found.get('event')}, {sha[:12]}) -> {folder.relative_to(ROOT)}")
    run(["gh", "run", "download", str(found["databaseId"]), "--name", f"{ARTIFACT}-{kind}", "--dir", str(folder), *repo])
    # upload-artifact keeps the `build-<tag>/` folder of release.yml's glob path: lift its files up.
    nested = folder / f"build-{tag}"
    if nested.is_dir():
        for f in nested.iterdir():
            f.rename(folder / f.name)
        nested.rmdir()
    # The tag's own matrix: the checkout may be newer (an asset added or renamed since).
    assets = matrix_assets(text=run(["git", "-C", str(ROOT), "show", f"{sha}:tools/release_matrix.txt"]))
    files = sign_folder(folder, tag[1:], key_path, assets)
    cmd = ["gh", "release", "upload", tag, *[f.relative_to(ROOT).as_posix() for f in files], "--clobber", *repo]
    if not upload:
        print("\nSigned. Attach them (or run this again with --upload):\n  " + " ".join(cmd))
        return
    if not succeeds(["gh", "release", "view", tag, "--json", "tagName", *repo]):
        notes = release_notes(tag)
        create = ["gh", "release", "create", tag, "--verify-tag", "--draft", "--title", tag, *repo]
        create += ["--notes", notes] if notes else ["--generate-notes"]
        if kind == "beta":
            create.append("--prerelease")
        run(create)
        print(f"created the draft {'pre-release' if kind == 'beta' else 'release'} {tag}")
    run(cmd)
    print(f"attached {len(files)} files to the GitHub release {tag}; read it, then: tools/sign_release.py publish {tag}")


def publish(tag):
    """Takes the draft off the tag's GitHub release, checks it is public, then updates the wiki from docs/wiki."""
    repo = ["--repo", release_repo()]
    run(["gh", "release", "edit", tag, "--draft=false", *repo])
    info = json.loads(run(["gh", "release", "view", tag, "--json", "isDraft,isPrerelease,assets", *repo]))
    if info["isDraft"]:
        sys.exit(f"sign_release: {tag} is still a draft")
    print(f"published {tag} ({'pre-release' if info['isPrerelease'] else 'release'}, {len(info['assets'])} assets)")
    subprocess.run([sys.executable, str(ROOT / "tools" / "sync_wiki.py")], check=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["sign", "verify", "release", "publish", "pubkey", "genkey"])
    ap.add_argument("file", nargs="?", help="image to sign or verify; release: the tag (vX.Y.Z or vX.Y.Z-beta.N)")
    ap.add_argument("--key", default=str(DEFAULT_KEY), help=f"private key (default {DEFAULT_KEY})")
    ap.add_argument("--version", help="the version to sign as or expect (default when signing: Version.hpp's)")
    ap.add_argument("--upload", action="store_true", help="release: attach the signed files to the GitHub release")
    a = ap.parse_args()

    if a.cmd == "publish":
        if not a.file:
            sys.exit("sign_release: publish needs the tag")
        publish(a.file)
        return
    if a.cmd == "genkey":
        path = Path(a.key)
        if path.exists():
            sys.exit(f"sign_release: {path} exists; not overwritten")
        path.parent.mkdir(parents=True, exist_ok=True)
        key = Ed25519PrivateKey.generate()
        pem = key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as f:
            f.write(pem)
        pub = raw_public(key)
        print(f"key written to {path} (keep it out of the repo, back it up offline)")
        print(f"kReleasePubKey[32] = {c_array(pub)};")
        print(f"fingerprint (SHA-256 of the public key): {fingerprint(pub)}")
        return

    if a.cmd == "pubkey":
        pub = raw_public(load_key(a.key))
        print(f"kReleasePubKey[32] = {c_array(pub)};")
        print(f"fingerprint (SHA-256 of the public key): {fingerprint(pub)}")
        print("matches OafeReleaseKey.hpp" if pub == firmware_public() else "DOES NOT match OafeReleaseKey.hpp")
        return

    if a.cmd == "release":
        return release(a.file, a.key, a.upload)

    if not a.file:
        sys.exit("sign_release: name the image file")
    print(sign_or_verify(a.cmd, a.file, a.key, a.version))


if __name__ == "__main__":
    main()
