#!/usr/bin/env python3
"""Signs release images: the bridge's (docs/architecture.md section 6 "Phone updates") and every other asset, such as
robin-firmware.bin (checked by tools/installer.py --release before it flashes).

The bridge accepts a new image only with an Ed25519 signature over SHA-512("oae-bridge " + version + NUL +
SHA-512(file)), checked against the public key built into the firmware (cfg::kReleasePubKey in
firmware/esp32/include/BridgeConfig.hpp); the version is the image's own marker (OAFE_BRIDGE_VERSION=..., from
firmware/esp32/src/core/Version.hpp), so an old image cannot pass as a new one (the bridge refuses images not newer than
itself). The private key never enters the repo: by default it lives in ~/.oae-keys/bridge-release-ed25519.pem (or
$OAFE_RELEASE_KEY; the older $OAE_RELEASE_KEY still works). The "oae-bridge " prefix and the ~/.oae-keys folder are kept
from before the OAFE rename: bridges in the field verify that exact prefix, and the key stays where it is.

  python tools/sign_release.py sign bridge-firmware.bin   writes bridge-firmware.bin.sig ("<version>:<128 hex>" +
                                                          newline), after checking the key matches the firmware's
                                                          public key and the image's version marker
  python tools/sign_release.py verify bridge-firmware.bin checks bridge-firmware.bin.sig against the firmware's key
  python tools/sign_release.py sign robin-firmware.bin    any other asset (no ESP header): signed over
                                                          SHA-512("oafe-robin " + version + NUL + SHA-512(file)) for
                                                          robin-*, "oafe-asset <name> " for other names; the version is
                                                          Version.hpp's (the release tag) or --version
  python tools/sign_release.py pubkey                     prints the public key (C array) and its SHA-256 fingerprint
  python tools/sign_release.py genkey                     creates a new key; refuses to overwrite one

Needs the `cryptography` package; PlatformIO's esptool ships one (.pio-core/packages/tool-esptoolpy/_contrib).
Run it with the repo's Python: .venv/Scripts/python.exe tools/sign_release.py ...
"""
import argparse
import hashlib
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CONFIG = ROOT / "firmware" / "esp32" / "include" / "BridgeConfig.hpp"
DEFAULT_KEY = Path(os.environ.get("OAFE_RELEASE_KEY") or os.environ.get("OAE_RELEASE_KEY")
                   or Path.home() / ".oae-keys" / "bridge-release-ed25519.pem")

try:
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
except ImportError:
    sys.path.insert(0, str(ROOT / ".pio-core" / "packages" / "tool-esptoolpy" / "_contrib"))
    try:
        from cryptography.hazmat.primitives import serialization
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
    except ImportError:
        sys.exit("sign_release: the 'cryptography' package is missing (expected in PlatformIO's tool-esptoolpy/_contrib)")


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
    """cfg::kReleasePubKey from BridgeConfig.hpp, as 32 bytes."""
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


def stm32_image_problem(data, flash_size=ROBIN_FLASH):
    """Why data is not a plausible STM32 image for 0x08000000 (vector table, size), or None."""
    if not 1024 <= len(data) <= flash_size:
        return f"{len(data)} bytes, expected 1 KiB..{flash_size // 1024} KiB"
    sp, reset = int.from_bytes(data[0:4], "little"), int.from_bytes(data[4:8], "little")
    if not 0x20000000 < sp <= 0x20020000:
        return f"initial stack pointer 0x{sp:08X} is not in RAM"
    if not (reset & 1 and 0x08000000 <= reset < 0x08000000 + flash_size):
        return f"reset vector 0x{reset:08X} is not a Thumb address in flash"
    return None


def read_sig(path):
    """(version, signature bytes) from a .sig file ("<version>:<128 hex>"); raises ValueError / OSError."""
    ver, sig_hex = Path(path).read_text(encoding="ascii").strip().split(":")
    sig = bytes.fromhex(sig_hex)
    if len(sig) != 64 or not re.fullmatch(r"[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}", ver):
        raise ValueError(f"{Path(path).name} is not <version>:<128 hex>")
    return ver, sig


VERSION_RE = re.compile(rb"OAFE_BRIDGE_VERSION=([0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3})\x00")


def image_version(data):
    """The version marker built into the image (net/Update.cpp); exactly one."""
    found = VERSION_RE.findall(data)
    if len(found) != 1:
        sys.exit(f"sign_release: {len(found)} version markers in the image (expected 1): not a bridge build?")
    return found[0].decode("ascii")


def source_version():
    m = re.search(r'#define OAFE_BRIDGE_VERSION "([^"]+)"', (ROOT / "firmware" / "esp32" / "src" / "core" / "Version.hpp").read_text(encoding="utf-8"))
    return m.group(1) if m else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["sign", "verify", "pubkey", "genkey"])
    ap.add_argument("file", nargs="?", help="image to sign or verify")
    ap.add_argument("--key", default=str(DEFAULT_KEY), help=f"private key (default {DEFAULT_KEY})")
    ap.add_argument("--version", help="non-bridge assets: the version to sign or expect (default Version.hpp's)")
    a = ap.parse_args()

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
        print("matches BridgeConfig.hpp" if pub == firmware_public() else "DOES NOT match BridgeConfig.hpp")
        return

    if not a.file:
        sys.exit("sign_release: name the image file")
    data = Path(a.file).read_bytes()
    sig_path = Path(a.file + ".sig")
    if not data or data[0] != 0xE9:
        return asset(a, data, sig_path)

    version = image_version(data)
    if a.cmd == "sign":
        key = load_key(a.key)
        if raw_public(key) != firmware_public():
            sys.exit("sign_release: this key does not match kReleasePubKey in BridgeConfig.hpp; bridges would refuse it")
        if version != source_version():
            sys.exit(f"sign_release: the image says {version}, Version.hpp says {source_version()}: rebuild first")
        sig = sign_bytes(key, data, version)
        assert verify_bytes(firmware_public(), data, sig, version)
        sig_path.write_text(f"{version}:{sig.hex()}\n", encoding="ascii", newline="\n")
        print(f"{sig_path}: signed {len(data)} bytes as {version}, key {fingerprint(raw_public(key))[:16]}")
        return

    try:
        sig_ver, sig_hex = sig_path.read_text(encoding="ascii").strip().split(":")
        sig = bytes.fromhex(sig_hex)
    except (FileNotFoundError, ValueError):
        sys.exit(f"sign_release: {sig_path} missing or not <version>:<hex>")
    if sig_ver != version or len(sig) != 64 or not verify_bytes(firmware_public(), data, sig, version):
        sys.exit(f"sign_release: {sig_path} does NOT verify against BridgeConfig.hpp's key and the image's version")
    print(f"{sig_path}: good signature for {len(data)} bytes, version {version}")


def asset(a, data, sig_path):
    """sign / verify for a non-bridge asset (no version marker inside: the version comes from Version.hpp or --version)."""
    domain = asset_domain(a.file)
    if domain == ROBIN_DOMAIN:
        problem = stm32_image_problem(data)
        if problem:
            sys.exit(f"sign_release: {a.file} does not look like a Robin image: {problem}")
    if a.cmd == "sign":
        version = a.version or source_version()
        if not version or not re.fullmatch(r"[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}", version):
            sys.exit(f"sign_release: version {version!r} is not x.y.z (give --version)")
        key = load_key(a.key)
        if raw_public(key) != firmware_public():
            sys.exit("sign_release: this key does not match kReleasePubKey in BridgeConfig.hpp; the installer would refuse it")
        sig = sign_bytes(key, data, version, domain)
        assert verify_bytes(firmware_public(), data, sig, version, domain)
        sig_path.write_text(f"{version}:{sig.hex()}\n", encoding="ascii", newline="\n")
        print(f"{sig_path}: signed {len(data)} bytes as {domain.decode().strip()} {version}, key {fingerprint(raw_public(key))[:16]}")
        return
    try:
        version, sig = read_sig(sig_path)
    except (OSError, ValueError):
        sys.exit(f"sign_release: {sig_path} missing or not <version>:<hex>")
    if a.version and a.version != version:
        sys.exit(f"sign_release: {sig_path} is for version {version}, not {a.version}")
    if not verify_bytes(firmware_public(), data, sig, version, domain):
        sys.exit(f"sign_release: {sig_path} does NOT verify against BridgeConfig.hpp's key")
    print(f"{sig_path}: good signature for {len(data)} bytes, {domain.decode().strip()} {version}")


if __name__ == "__main__":
    main()
