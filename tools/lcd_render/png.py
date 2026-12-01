"""PBM (128x64, from lcd_render) -> 4x PNG with the stock Ender-3 LCD's colours, crisp pixels, stdlib only.

  png.py <pbm dir> <png dir>      every lcd-*.pbm -> lcd-*.png
"""
import struct
import sys
import zlib
from pathlib import Path

SCALE = 4
BG = (0x1E, 0x3C, 0xD8)  # backlight blue
FG = (0xE8, 0xF0, 0xFF)  # lit pixel
PNG_SIGNATURE = bytes([0x89]) + b"PNG\r\n" + bytes([0x1A]) + b"\n"


def read_pbm(path):
    tok = path.read_text().split()
    assert tok[0] == "P1", path
    w, h = int(tok[1]), int(tok[2])
    bits = "".join(tok[3:])
    return w, h, [[bits[y * w + x] == "1" for x in range(w)] for y in range(h)]


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def write_png(path, w, h, px):
    # 1-bit palette PNG, each LCD pixel a SCALE x SCALE block.
    W, H = w * SCALE, h * SCALE
    rows = bytearray()
    for y in range(H):
        bits = [1 if px[y // SCALE][x // SCALE] else 0 for x in range(W)]
        rows.append(0)  # filter: none
        for i in range(0, W, 8):
            b = 0
            for k in range(8):
                b = (b << 1) | bits[i + k]
            rows.append(b)
    data = PNG_SIGNATURE
    data += chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 1, 3, 0, 0, 0))
    data += chunk(b"PLTE", bytes(BG + FG))
    data += chunk(b"IDAT", zlib.compress(bytes(rows), 9))
    data += chunk(b"IEND", b"")
    path.write_bytes(data)


def main():
    src, dst = Path(sys.argv[1]), Path(sys.argv[2])
    dst.mkdir(parents=True, exist_ok=True)
    n = 0
    for p in sorted(src.glob("lcd-*.pbm")):
        w, h, px = read_pbm(p)
        write_png(dst / (p.stem + ".png"), w, h, px)
        n += 1
    print("%d PNGs in %s" % (n, dst))


main()
