#!/usr/bin/env python3
"""Prints the test key and the release signatures test/test_core/test_loader.cpp uses: the images of its makeImage()
(bytes (i * 7 + seed) & 0xFF, vectors, the OACH header at 0x200 with the image CRC), signed as tools/sign_release.py
signs a controller image (domain "oac-motus ", the header's version) with a TEST key from a fixed seed (bytes 0..31),
never the release key. Also prints the signatures of test/test_core/test_image_sig.cpp's 300-byte image, and each
signature again under the retired domains ("oae-bridge ", "oafe-robin ") for the tests that must refuse them. Run with
the repo's Python: .venv/Scripts/python.exe firmware/iris/tools/make_loader_test_sigs.py
"""
import hashlib
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
from cryptography.hazmat.primitives import serialization  # noqa: E402
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey  # noqa: E402

APP = 0x08004000
HDR = 0x200


def make_image(length, version="0.16.0", board=3001, seed=1, base=APP):
    img = bytearray(((i * 7 + seed) & 0xFF) for i in range(length))
    struct.pack_into("<II", img, 0, 0x2000C000, base + 0x301)
    hdr = bytearray(64)
    struct.pack_into("<IHHI", hdr, 0, 0x4843414F, 1, board, 1)
    hdr[12:12 + len(version)] = version.encode()
    struct.pack_into("<III", hdr, 28, length, 0, 0xFFFFFFFF)
    img[HDR:HDR + 64] = hdr
    masked = bytearray(img)
    masked[HDR + 32:HDR + 40] = b"\xff" * 8
    struct.pack_into("<I", img, HDR + 32, zlib.crc32(bytes(masked)))
    return bytes(img)


def message(domain, img, version):
    return hashlib.sha512(domain + version.encode() + b"\0" + hashlib.sha512(img).digest()).digest()


def sign(key, img, version, domain=b"oac-motus "):
    return key.sign(message(domain, img, version))


def c_array(b):
    return "{" + ", ".join(f"0x{x:02x}" for x in b) + "}"


key = Ed25519PrivateKey.from_private_bytes(bytes(range(32)))
pub = key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
print(f"const uint8_t kTestPub[32] = {c_array(pub)};")
for name, length in (("kSigBig", 183640), ("kSigSmall", 10752)):
    print(f"const uint8_t {name}[64] = {c_array(sign(key, make_image(length, seed=9), '0.16.0'))};")
print(f"const uint8_t kSigSmallOldDomain[64] = "
      f"{c_array(sign(key, make_image(10752, seed=9), '0.16.0', b'oafe-robin '))};  // the retired domain")

# test_image_sig.cpp: 0xE9, then (i * 7 + 3) & 0xff for i = 1..299, version 0.13.0, Iris's domain
test_img = bytes([0xE9] + [(i * 7 + 3) & 0xFF for i in range(1, 300)])
print("kTestSigHex      ", sign(key, test_img, "0.13.0", b"oac-iris ").hex())
print("signed message   ", message(b"oac-iris ", test_img, "0.13.0").hex())
print("kOldDomainSigHex ", sign(key, test_img, "0.13.0", b"oae-bridge ").hex())
print("old signed msg   ", message(b"oae-bridge ", test_img, "0.13.0").hex())
