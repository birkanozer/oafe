"""Writes app/icon-180.png: a dim red ring and dot on black (stdlib only).

Run from the repo root: .venv/Scripts/python.exe firmware/esp32/tools/make_icon.py
"""
import struct
import zlib

RED = (187, 51, 51)
SS = 3  # supersampling per axis, for smooth edges


def coverage(x, y, n):
    """Fraction of red (0..1) at pixel (x, y) of an n x n icon: ring plus centre dot."""
    c = n / 2
    hit = 0
    for j in range(SS):
        for i in range(SS):
            dx = x + (i + 0.5) / SS - c
            dy = y + (j + 0.5) / SS - c
            r = (dx * dx + dy * dy) ** 0.5 / n
            if 0.30 <= r <= 0.38 or r <= 0.09:
                hit += 1
    return hit / (SS * SS)


def png(n):
    rows = []
    for y in range(n):
        row = bytearray([0])
        for x in range(n):
            k = coverage(x, y, n)
            row += bytes(round(v * k) for v in RED)
        rows.append(bytes(row))

    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


for size in (180,):
    with open(f"app/icon-{size}.png", "wb") as f:
        f.write(png(size))
