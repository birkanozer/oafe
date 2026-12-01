#!/usr/bin/env python3
"""Prints the test key and the release signatures test/test_core/test_loader.cpp uses: the images of its makeImage()
(bytes (i * 7 + seed) & 0xFF, vectors, the OAFH header at 0x200 with the image CRC), signed as tools/sign_release.py
signs a controller image (domain "oafe-robin ", the header's version) with a TEST key from a fixed seed (bytes 0..31),
never the release key. Run with the repo's Python: .venv/Scripts/python.exe firmware/esp32/tools/make_loader_test_sigs.py
"""
import hashlib
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / ".pio-core" / "packages" / "tool-esptoolpy" / "_contrib"))
from cryptography.hazmat.primitives import serialization  # noqa: E402
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey  # noqa: E402

APP = 0x08004000
HDR = 0x200


def make_image(length, version="0.16.0", board=3001, seed=1, base=APP):
    img = bytearray(((i * 7 + seed) & 0xFF) for i in range(length))
    struct.pack_into("<II", img, 0, 0x2000C000, base + 0x301)
    hdr = bytearray(64)
    struct.pack_into("<IHHI", hdr, 0, 0x4846414F, 1, board, 1)
    hdr[12:12 + len(version)] = version.encode()
    struct.pack_into("<III", hdr, 28, length, 0, 0xFFFFFFFF)
    img[HDR:HDR + 64] = hdr
    masked = bytearray(img)
    masked[HDR + 32:HDR + 40] = b"\xff" * 8
    struct.pack_into("<I", img, HDR + 32, zlib.crc32(bytes(masked)))
    return bytes(img)


def sign(key, img, version):
    msg = hashlib.sha512(b"oafe-robin " + version.encode() + b"\0" + hashlib.sha512(img).digest()).digest()
    return key.sign(msg)


def c_array(b):
    return "{" + ", ".join(f"0x{x:02x}" for x in b) + "}"


key = Ed25519PrivateKey.from_private_bytes(bytes(range(32)))
pub = key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
print(f"const uint8_t kTestPub[32] = {c_array(pub)};")
for name, length in (("kSigBig", 183640), ("kSigSmall", 10752)):
    print(f"const uint8_t {name}[64] = {c_array(sign(key, make_image(length, seed=9), '0.16.0'))};")
