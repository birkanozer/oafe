"""Builds the plate solver's star catalog, OAC/CATALOG/stars.bin, from Tycho-2 (stdlib only).

Source: the Tycho-2 Catalogue (Hog et al. 2000, A&A 355, L27), CDS catalogue I/259: tyc2.dat.00..19.gz (main
catalogue, 2 539 913 stars) and suppl_1.dat.gz (17 588 bright Hipparcos / Tycho-1 stars missing from the main part).
Licence CC-BY-NC-3.0 IGO: free for non-commercial use with credit; the data never goes into this repository.
Acknowledgement: "This research has made use of the VizieR catalogue access tool, CDS, Strasbourg, France" and the
Tycho-2 reference above.

Run from the repo root (about 170 MB download the first time, cached in --cache):
    .venv/Scripts/python.exe firmware/iris/tools/make_catalog.py --cache <dir> --out <dir>/stars.bin [--mag 12]
It also writes <out>.sha256 (sha256sum form: "<64 hex>  stars.bin") and stars.ids beside it (the Tycho IDs, below).
Put the file on the card from the phone page (Settings > SD card > Star catalog: Upload) or with a card reader
(OAC/CATALOG/stars.bin), stars.ids after it the same way (OAC/CATALOG/stars.ids). The phone page builds the same files
itself (app/catwork.js mirrors this script byte for byte: change both together, then rerun
firmware/iris/tools/make_tycho_fixture.py). The project never ships the data.

File layout (little-endian; the reader is firmware/iris/src/core/Solve.cpp, keep both in step):
    header, 64 bytes: "OACSTAR1", u32 version 1, u32 stars, u32 bands, u32 tiles, f32 band height (deg),
                      f32 faintest magnitude, char[32] source
    bands x {u32 first tile, u32 RA cells}: band b covers Dec -90 + b*h .. -90 + (b+1)*h, split into equal RA cells
    (tiles + 1) x u32: the first star of each tile (the last entry = stars)
    stars x 8 bytes: u16 RA offset in the cell and u16 Dec offset in the band (0..65535 of the cell's width / the
                     band's height), i16 VT magnitude (mmag), i16 BT-VT (mmag, -32768 = unknown; files made before
                     m29 hold -32767 for it, the reader takes both)
Tiles are stored band by band, RA cell by cell; stars within a tile brightest first (ties: the Tycho ID decides, so
stars.ids has one order). Positions are ICRS (= J2000 equinox) at epoch --epoch (proper motion applied; Tycho-2 stars
without a mean position keep their observed one).

stars.ids (the phone's star chart names a star "TYC 1234-5678-1"; the solver never reads it), little-endian:
    header, 16 bytes: "OACTYCID", u32 version 1, u32 stars (= stars.bin's count)
    stars x u32: the Tycho ID of the stars.bin record at the same index, packed TYC1 << 17 | TYC2 << 3 | TYC3
                 (TYC1 1..9537 and TYC2 1..12121 fit 14 bits each, TYC3 1..4 fits 3: 31 bits; 0 = none)
"""
import argparse
import gzip
import hashlib
import math
import os
import struct
import sys
import urllib.request

MIRRORS = [
    "https://vizier.cfa.harvard.edu/ftp/cats/I/259/",  # CfA VizieR mirror (worked 2026-11-30)
    "https://cdsarc.cds.unistra.fr/ftp/I/259/",       # CDS primary (did not resolve 2026-11-30)
]
FILES = ["tyc2.dat.%02d.gz" % i for i in range(20)] + ["suppl_1.dat.gz"]
BAND = 2.0  # degrees


def fetch(cache):
    os.makedirs(cache, exist_ok=True)
    for name in FILES:
        path = os.path.join(cache, name)
        if os.path.exists(path):
            continue
        for base in MIRRORS:
            try:
                print("download", base + name, file=sys.stderr)
                with urllib.request.urlopen(base + name, timeout=120) as r, open(path + ".part", "wb") as f:
                    while True:
                        b = r.read(1 << 20)
                        if not b:
                            break
                        f.write(b)
                os.replace(path + ".part", path)
                break
            except OSError as e:
                print("  failed:", e, file=sys.stderr)
        else:
            sys.exit("could not download " + name)


def num(s):
    s = s.strip()
    return float(s) if s else None


def tycid(line):
    """TYC1 << 17 | TYC2 << 3 | TYC3 from bytes 1-12 of a tyc2.dat or suppl_1.dat line; 0 when out of range."""
    t1, t2, t3 = num(line[0:4]), num(line[5:10]), num(line[11:12])
    if t1 is None or t2 is None or t3 is None:
        return 0
    t1, t2, t3 = int(t1), int(t2), int(t3)
    return t1 << 17 | t2 << 3 | t3 if 0 < t1 < 16384 and 0 < t2 < 16384 and 0 < t3 < 8 else 0


def stars(cache, epoch):
    """(ra, dec, vt, bt, tyc) per star, degrees and magnitudes."""
    for i in range(20):
        with gzip.open(os.path.join(cache, "tyc2.dat.%02d.gz" % i), "rt", encoding="ascii") as f:
            for line in f:
                bt, vt = num(line[110:116]), num(line[123:129])
                ra, dec = num(line[15:27]), num(line[28:40])
                if ra is None:  # 'X': no mean position, observed one (epoch ~1991)
                    ra, dec, pa, pd, ep = num(line[152:164]), num(line[165:177]), 0, 0, epoch
                else:
                    pa, pd, ep = num(line[41:48]) or 0, num(line[49:56]) or 0, 2000.0
                yield move(ra, dec, pa, pd, epoch - ep) + (vt, bt, tycid(line))
    with gzip.open(os.path.join(cache, "suppl_1.dat.gz"), "rt", encoding="ascii") as f:
        for line in f:
            ra, dec = num(line[15:27]), num(line[28:40])
            pa, pd = num(line[41:48]) or 0, num(line[49:56]) or 0
            yield move(ra, dec, pa, pd, epoch - 1991.25) + (num(line[96:102]), num(line[83:89]), tycid(line))


def move(ra, dec, pm_ra, pm_dec, years):
    """Linear proper motion (mas/yr, RA one times cos dec); fine for decades away from the poles' last degree."""
    dec2 = dec + pm_dec * years / 3.6e6
    c = math.cos(math.radians(dec))
    ra2 = ra + (pm_ra * years / 3.6e6 / c if c > 1e-6 else 0)
    return ra2 % 360.0, max(-90.0, min(90.0, dec2))


def layout():
    """[(first tile, RA cells)] per band."""
    bands, first = [], 0
    for b in range(int(round(180 / BAND))):
        d0, d1 = -90 + b * BAND, -90 + (b + 1) * BAND
        edge = min(abs(d0), abs(d1)) if d0 * d1 > 0 else 0.0
        n = max(1, math.ceil(360 * math.cos(math.radians(edge)) / BAND))
        bands.append((first, n))
        first += n
    return bands, first


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--cache", required=True, help="download folder (kept for reruns)")
    ap.add_argument("--out", required=True, help="stars.bin to write")
    ap.add_argument("--mag", type=float, default=12.0, help="faintest VT kept (default 12.0)")
    ap.add_argument("--epoch", type=float, default=2027.0, help="epoch of the positions (default 2027.0)")
    a = ap.parse_args()
    fetch(a.cache)
    bands, ntiles = layout()
    tiles = [[] for _ in range(ntiles)]
    kept = 0
    for ra, dec, vt, bt, tyc in stars(a.cache, a.epoch):
        mag = vt if vt is not None else bt
        if mag is None or mag > a.mag:
            continue
        b = min(len(bands) - 1, int((dec + 90) / BAND))
        first, n = bands[b]
        w = 360.0 / n
        r = min(n - 1, int(ra / w))
        x = min(65535, max(0, round((ra - r * w) / w * 65535)))
        y = min(65535, max(0, round((dec - (-90 + b * BAND)) / BAND * 65535)))
        col = max(-32767, min(32767, round((bt - vt) * 1000))) if bt is not None and vt is not None else -32768
        tiles[first + r].append((round(mag * 1000), x, y, col, tyc))
        kept += 1
    with open(a.out, "wb") as f:
        f.write(struct.pack("<8sIIIIff32s", b"OACSTAR1", 1, kept, len(bands), ntiles, BAND, a.mag,
                            b"Tycho-2 (Hog+ 2000), CDS I/259"))
        for first, n in bands:
            f.write(struct.pack("<II", first, n))
        at = 0
        for t in tiles:
            f.write(struct.pack("<I", at))
            at += len(t)
        f.write(struct.pack("<I", at))
        for t in tiles:
            t.sort()
            f.write(b"".join(struct.pack("<HHhh", x, y, m, c) for m, x, y, c, _ in t))
    ids = os.path.join(os.path.dirname(os.path.abspath(a.out)), "stars.ids")
    with open(ids, "wb") as f:
        f.write(struct.pack("<8sII", b"OACTYCID", 1, kept))
        for t in tiles:
            f.write(b"".join(struct.pack("<I", tyc) for _, _, _, _, tyc in t))
    h = hashlib.sha256()
    with open(a.out, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    with open(a.out + ".sha256", "w", newline="\n") as f:
        f.write("%s  %s\n" % (h.hexdigest(), os.path.basename(a.out)))
    print("%s: %d stars to VT %.1f, %d tiles, %d bytes, sha256 %s; %s: %d bytes" % (
        a.out, kept, a.mag, ntiles, os.path.getsize(a.out), h.hexdigest(), ids, os.path.getsize(ids)))


if __name__ == "__main__":
    main()
