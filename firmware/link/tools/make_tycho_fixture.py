"""Writes firmware/link/test/test_core/tycho_fixture.inc: a few Tycho-2 records in the exact CDS I/259 column layout and what
firmware/link/tools/make_catalog.py makes of them, for core/Tycho's host test (the bridge's own catalog build must match the
script byte for byte).

The records are synthetic (made-up stars in the real format, chosen to hit the edge cases: the 'X' flag, a missing VT
or BT, too faint, the poles, the RA wrap, band and cell edges, ties in a tile), so no Tycho-2 data is in the repo.
Run from the repo root:  .venv/Scripts/python.exe firmware/link/tools/make_tycho_fixture.py
"""
import gzip
import hashlib
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_catalog  # noqa: E402


def put(buf, a, b, text):
    assert len(text) == b - a, (a, b, text)
    buf[a:b] = list(text)


def main_line(ra=None, dec=None, pmra=None, pmde=None, bt=None, vt=None, ora=None, ode=None, flag=" ", tyc=1, c3=1):
    b = [" "] * 206
    put(b, 0, 12, "%4d %5d %1d" % (tyc % 10000, tyc % 100000, c3))
    put(b, 13, 14, flag)
    if ra is not None:
        put(b, 15, 27, "%12.8f" % ra)
        put(b, 28, 40, "%12.8f" % dec)
    if pmra is not None:
        put(b, 41, 48, "%7.1f" % pmra)
    if pmde is not None:
        put(b, 49, 56, "%7.1f" % pmde)
    if bt is not None:
        put(b, 110, 116, "%6.3f" % bt)
    if vt is not None:
        put(b, 123, 129, "%6.3f" % vt)
    put(b, 152, 164, "%12.8f" % (ora if ora is not None else (ra or 0)))
    put(b, 165, 177, "%12.8f" % (ode if ode is not None else (dec or 0)))
    return "".join(b) + "\n"


def suppl_line(ra, dec, pmra=None, pmde=None, bt=None, vt=None, flag="H", tyc=9):
    b = [" "] * 122
    put(b, 0, 12, "%4d %5d %1d" % (tyc % 10000, tyc % 100000, 1))
    put(b, 13, 14, flag)
    put(b, 15, 27, "%12.8f" % ra)
    put(b, 28, 40, "%12.8f" % dec)
    if pmra is not None:
        put(b, 41, 48, "%7.1f" % pmra)
    if pmde is not None:
        put(b, 49, 56, "%7.1f" % pmde)
    if bt is not None:
        put(b, 83, 89, "%6.3f" % bt)
    if vt is not None:
        put(b, 96, 102, "%6.3f" % vt)
    return "".join(b) + "\n"


MAIN = [
    main_line(83.82208333, -5.39111111, 1.5, -0.6, 6.92, 6.81, tyc=1, c3=2),  # a full tie with the next row but TYC3: the ID orders
    main_line(83.82208333, -5.39111111, 1.5, -0.6, 6.92, 6.81, tyc=31),     # and with TYC1 31, listed before TYC 1-1-1
    main_line(83.82208333, -5.39111111, 1.5, -0.6, 6.92, 6.81, tyc=1),      # Orion-ish, plain
    main_line(83.82208333, -5.39111111, 1.5, -0.6, 7.40, 6.81, tyc=2),      # same tile, same mag: x/y/col decide
    main_line(83.90000000, -5.20000000, None, None, 10.5, 9.95, tyc=3),     # no proper motion
    main_line(84.10000000, -5.80000000, 3.0, 2.0, 12.9, 12.40, tyc=4),     # fainter than VT 12: dropped
    main_line(84.20000000, -5.10000000, 3.0, 2.0, 11.80, None, tyc=5),     # no VT: BT decides
    main_line(84.30000000, -5.00000000, 3.0, 2.0, None, 11.20, tyc=6),     # no BT: colour unknown
    main_line(84.40000000, -5.00000000, 3.0, 2.0, None, None, tyc=7),      # no magnitude at all: dropped
    main_line(None, None, None, None, 9.1, 8.7, 120.5, 33.25, flag="X", tyc=8),  # no mean position
    main_line(359.99999000, 10.0, 950.0, -10.0, 8.0, 7.5, tyc=10),          # RA wraps past 360
    main_line(0.00001000, -10.0, -950.0, 10.0, 8.0, 7.5, tyc=11),           # and back below 0
    main_line(45.0, 89.99, 120.0, 30.0, 5.5, 5.0, tyc=12),                  # north pole cap, Dec clamps
    main_line(200.0, -89.995, 40.0, -50.0, 6.5, 6.0, tyc=13),               # south pole
    main_line(10.0, 0.0, 0.0, 0.0, 3.0, 2.5, tyc=14),                       # on a band edge
    main_line(10.0, -0.00000001, 0.0, 0.0, 3.0, 2.5, tyc=15),               # just below it
    main_line(2.0, 20.0, 0.0, 0.0, 4.0, 4.0, tyc=16),                       # on a cell edge
    main_line(250.5, 45.5, -5.5, 8.5, 1.20, -0.5, tyc=17),                  # bright, negative VT
    main_line(250.5, 45.5, -5.5, 8.5, 12.0, 12.0, tyc=18),                  # exactly VT 12: kept
    main_line(250.6, 45.6, 0.0, 0.0, 13.0, 12.001, tyc=19),                 # just over: dropped
]
SUPPL = [
    suppl_line(101.28715533, -16.71611586, -546.0, -1223.1, 0.0, -1.088, tyc=20),  # bright, big proper motion
    suppl_line(279.23473479, 38.78368896, 200.9, 286.2, 0.0, 0.0, tyc=21),
    suppl_line(300.0, -30.0, None, None, None, 4.0, tyc=22),                       # no BT
    suppl_line(310.0, -31.0, 1.0, 1.0, 5.0, None, flag="T", tyc=23),               # no VT
]


def cstr(lines):
    return "\n".join('    "%s\\n"' % l.rstrip("\n") for l in lines)


def fnv(data):
    h = 0xCBF29CE484222325
    for x in data:
        h = ((h ^ x) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def main():
    with tempfile.TemporaryDirectory() as d:
        for i in range(20):
            with gzip.open(os.path.join(d, "tyc2.dat.%02d.gz" % i), "wt", encoding="ascii") as f:
                f.write("".join(MAIN) if i == 7 else "")
        with gzip.open(os.path.join(d, "suppl_1.dat.gz"), "wt", encoding="ascii") as f:
            f.write("".join(SUPPL))
        out = os.path.join(d, "stars.bin")
        sys.argv = ["make_catalog.py", "--cache", d, "--out", out]
        make_catalog.main()
        data = open(out, "rb").read()
        ids = open(os.path.join(d, "stars.ids"), "rb").read()
    stars = int.from_bytes(data[12:16], "little")
    head = data[:64]
    body = data[-8 * stars:]
    inc = os.path.join(HERE, "..", "test", "test_core", "tycho_fixture.inc")
    with open(inc, "w", newline="\n") as f:
        f.write("// Generated by firmware/link/tools/make_tycho_fixture.py: synthetic Tycho-2 records and make_catalog.py's output.\n")
        f.write("static const char *const kFixtureMain =\n%s;\n" % cstr(MAIN))
        f.write("static const char *const kFixtureSuppl =\n%s;\n" % cstr(SUPPL))
        f.write("static const unsigned long kFixtureSize = %d;\n" % len(data))
        f.write("static const unsigned long kFixtureStars = %d;\n" % stars)
        f.write("static const unsigned long long kFixtureFnv = 0x%016XULL;\n" % fnv(data))
        f.write("static const char kFixtureHead[] = \"%s\";\n" % head.hex())
        f.write("static const char kFixtureBody[] = \"%s\";\n" % body.hex())
        f.write("static const char kFixtureSha[] = \"%s\";\n" % hashlib.sha256(data).hexdigest())
        f.write("static const char kFixtureIds[] = \"%s\";\n" % ids.hex())  # stars.ids, whole
    print("wrote", os.path.normpath(inc), len(data), "bytes,", stars, "stars")


if __name__ == "__main__":
    main()
