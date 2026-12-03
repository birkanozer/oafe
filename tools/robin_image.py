#!/usr/bin/env python3
"""OAFE controller images (docs/loader-protocol.md "Image header"): the 64-byte OAFH header at 0x200 of an app image,
its length and CRC, and the combined loader + app image for the first ST-Link install. Mirrors
firmware/common/oafe_loader/src/OafeImage.cpp (the shared test vector in tools/tests/test_robin_image.py and the
bridge's test_loader.cpp pins both to one rule).

  python tools/robin_image.py patch firmware.bin           pad to 4 bytes, write length and CRC (scripts/oafe_image.py
                                                           runs it after every robin_e3 link)
  python tools/robin_image.py info firmware.bin            print the header
  python tools/robin_image.py check firmware.bin [--board 3001]   the bridge's checks (header, length, vectors, CRC)
  python tools/robin_image.py combine loader.bin app.bin out.bin  loader at 0x08000000, app at 0x08004000, the gap
                                                           0xFF: the one image an ST-Link writes for the first install
"""
import argparse
import re
import struct
import sys
import zlib
from pathlib import Path

HEADER_OFFSET = 0x200
HEADER_SIZE = 64
MAGIC = 0x4846414F  # "OAFH"
HEADER_VERSION = 1
FLAG_OFFICIAL = 1
CRC_AT = HEADER_OFFSET + 32
COMMIT_AT = HEADER_OFFSET + 36
ERASED = 0xFFFFFFFF
COMMITTED = 0x00000000
PENDING = 0xFFFF0000
MIN_IMAGE = HEADER_OFFSET + HEADER_SIZE
FLASH_BASE = 0x08000000

# Boards that run the OAFE loader: board id -> (app base, app area bytes, loader slot bytes). The app area stops below
# the top 2 KB page (kept for STM32duino's EEPROM emulation, docs/loader-protocol.md): firmware/loader kLayout, ldscript_oafe_app.ld and
# the bridge's RobinFw kBoards use the same numbers.
EEPROM_PAGE = 2048
BOARDS = {3001: (0x08004000, 256 * 1024 - 0x4000 - EEPROM_PAGE, 0x4000)}  # MKS Robin E3 v1.1 (STM32F103RC)
# The end of each board's SRAM, the highest initial stack pointer (firmware/common/oafe_loader OafeImage.cpp ramEnd).
RAM_END = {3001: 0x2000C000}  # 48 KB


class ImageError(Exception):
    pass


def image_crc(data):
    """zlib CRC-32 with the header's CRC and commit fields counted as 0xFF bytes."""
    b = bytearray(data)
    if len(b) >= COMMIT_AT + 4:
        b[CRC_AT:COMMIT_AT + 4] = b"\xff" * 8
    return zlib.crc32(bytes(b)) & 0xFFFFFFFF


def parse_header(data):
    """The header fields as a dict, or None (no magic, unknown header version, bad version text)."""
    if len(data) < MIN_IMAGE:
        return None
    magic, hver, board, flags = struct.unpack_from("<IHHI", data, HEADER_OFFSET)
    if magic != MAGIC or hver != HEADER_VERSION:
        return None
    raw = bytes(data[HEADER_OFFSET + 12:HEADER_OFFSET + 28])
    text = raw.split(b"\0", 1)[0]
    if not text or raw[len(text):].strip(b"\0") or any(c < 0x21 or c > 0x7E for c in text):
        return None
    length, crc, commit, variant = struct.unpack_from("<IIIH", data, HEADER_OFFSET + 28)
    return {"board": board, "flags": flags, "official": bool(flags & FLAG_OFFICIAL), "version": text.decode("ascii"),
            "length": length, "crc": crc, "commit": commit, "variant": variant}


def patch(data):
    """The image with length and CRC filled in (padded with 0xFF to a multiple of 4). Raises ImageError."""
    b = bytearray(data)
    b.extend(b"\xff" * (-len(b) % 4))
    if parse_header(b) is None:
        raise ImageError("no OAFH header at 0x200 (an env without the loader, or a stale build?)")
    struct.pack_into("<II", b, HEADER_OFFSET + 28, len(b), 0)
    struct.pack_into("<I", b, CRC_AT, image_crc(b))
    return bytes(b)


def patch_file(path):
    data = patch(Path(path).read_bytes())
    Path(path).write_bytes(data)
    return parse_header(data)


def vectors_ok(data, app_base, length, ram_end):
    sp, reset = struct.unpack_from("<II", data, 0)
    pc = reset & ~1
    return 0x20000000 < sp <= ram_end and bool(reset & 1) and app_base + MIN_IMAGE <= pc < app_base + length


def check(data, board=None):
    """Why `data` is not an app image the loader would take (as the bridge checks it), or None."""
    h = parse_header(data)
    if h is None:
        return "no OAFH header at 0x200"
    if board is not None and h["board"] != board:
        return f"built for board {h['board']}, not {board}"
    if h["board"] not in BOARDS:
        return f"board {h['board']} has no OAFE loader"
    base, app_max, _ = BOARDS[h["board"]]
    if h["length"] > app_max:
        return f"{h['length']} bytes, the app area holds {app_max}"
    if h["length"] != len(data) or h["length"] % 4 or h["length"] < MIN_IMAGE:
        return f"header length {h['length']} does not match the file ({len(data)} bytes)"
    if not vectors_ok(data, base, h["length"], RAM_END[h["board"]]):
        return f"vectors do not point into the app at 0x{base:08X} (a loader + app image, or an old image for 0x08000000)"
    if image_crc(data) != h["crc"]:
        return "CRC mismatch"
    return None


# The loader's id, 8 bytes right after its 16 core vectors (firmware/loader/src/main.cpp kLoaderId): what the robin_e3
# upload reads over the ST-Link before it writes the app alone behind the loader (firmware/drive/scripts/oafe_image.py).
LOADER_ID = b"OAFELDR1"
LOADER_ID_AT = FLASH_BASE + 0x40


def loader_id_from_mdw(text, at=LOADER_ID_AT):
    """The 8 bytes at `at` from OpenOCD's `mdw <at> 2` output ("0x08000040: 4546414f 3152444c"), or None when the
    output holds no such line. OpenOCD prints each word as a number: the bytes in flash are little-endian."""
    m = re.search(r"0x%08x:\s+([0-9a-f]{8})\s+([0-9a-f]{8})" % at, text, re.I)
    if not m:
        return None
    return int(m.group(1), 16).to_bytes(4, "little") + int(m.group(2), 16).to_bytes(4, "little")


def combine(loader, app):
    """loader + 0xFF up to the app base + app: written at 0x08000000 by ST-Link. The app's commit marker stays as built:
    the loader checks its CRC at the first boot and commits it."""
    problem = check(app)
    if problem:
        raise ImageError(f"app image: {problem}")
    board = parse_header(app)["board"]
    base, _, slot = BOARDS[board]
    if not 64 <= len(loader) <= slot:
        raise ImageError(f"loader is {len(loader)} bytes, its slot holds {slot}")
    sp, reset = struct.unpack_from("<II", loader, 0)
    if not (0x20000000 < sp <= RAM_END[board] and reset & 1 and FLASH_BASE <= (reset & ~1) < FLASH_BASE + len(loader)):
        raise ImageError("loader vectors do not point into the loader at 0x08000000")
    return bytes(loader) + b"\xff" * (slot - len(loader)) + bytes(app)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["patch", "info", "check", "combine"])
    ap.add_argument("files", nargs="+")
    ap.add_argument("--board", type=int)
    a = ap.parse_args()
    try:
        if a.cmd == "patch":
            h = patch_file(a.files[0])
            print(f"{a.files[0]}: {h['length']} bytes, {h['version']}, board {h['board']}, CRC {h['crc']:08X}")
        elif a.cmd == "info":
            h = parse_header(Path(a.files[0]).read_bytes())
            print(h if h else "no OAFH header")
        elif a.cmd == "check":
            problem = check(Path(a.files[0]).read_bytes(), a.board)
            if problem:
                sys.exit(f"robin_image: {problem}")
            print(f"{a.files[0]}: ok")
        else:
            if len(a.files) != 3:
                sys.exit("robin_image: combine <loader.bin> <app.bin> <out.bin>")
            out = combine(Path(a.files[0]).read_bytes(), Path(a.files[1]).read_bytes())
            Path(a.files[2]).write_bytes(out)
            print(f"{a.files[2]}: {len(out)} bytes (loader + app), write at 0x{FLASH_BASE:08X}")
    except (ImageError, OSError) as e:
        sys.exit(f"robin_image: {e}")


if __name__ == "__main__":
    main()
