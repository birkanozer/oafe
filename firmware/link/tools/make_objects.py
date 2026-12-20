"""Builds the object catalog, OAFE/CATALOG/objects.bin, from OpenNGC (stdlib only).

Source: OpenNGC by Mattia Verga (https://github.com/mattiaverga/OpenNGC), release v20260501: database_files/NGC.csv
(NGC and IC objects) and database_files/addendum.csv (Messier objects outside NGC/IC, Caldwell, Barnard and others).
Licence CC BY-SA 4.0: the data never goes into this repository or a release; each user's Link (or PC) builds the file.
Credit: "Object data: OpenNGC by Mattia Verga, CC BY-SA 4.0".

Run from the repo root (about 3.9 MB download the first time, cached in --cache):
    .venv/Scripts/python.exe firmware/link/tools/make_objects.py --cache <dir> --out <dir>/objects.bin
It also writes <out>.sha256 (sha256sum form). Put the file on the card from the phone page (Settings > SD card >
Objects: Upload) or with a card reader (OAFE/CATALOG/objects.bin). The Link builds the same file itself from the same
release files (firmware/link/src/core/Objects.cpp mirrors this script byte for byte, the format is described there:
change both together, then rerun this script with --fixture for the host test's fixture).
Format version 2 (since m22): 19 fixed bytes per record, with the minor axis and OpenNGC's SurfBr after the major axis
(raw values; the phone's Point filter derives a missing SurfBr itself). Version 1 files are still read, for search only.
"""
import argparse
import hashlib
import os
import struct
import sys
import urllib.request

RELEASE = "v20260501"
URLS = ["https://raw.githubusercontent.com/mattiaverga/OpenNGC/%s/database_files/NGC.csv" % RELEASE,
        "https://raw.githubusercontent.com/mattiaverga/OpenNGC/%s/database_files/addendum.csv" % RELEASE]
SOURCE = b"OpenNGC " + RELEASE.encode()
TYPES = ["Other", "*", "**", "*Ass", "OCl", "GCl", "Cl+N", "G", "GPair", "GTrpl", "GGroup", "PN", "HII", "DrkN", "EmN",
         "Neb", "RfN", "SNR", "Nova", "NonEx", "Dup"]
MAX_LINE = 640  # core/Tycho Lines::kMaxLine
FIXED = 19  # version 2 (version 1 had 15: no minor axis, no surface brightness)
ID_MAX = 23
NAMES_MAX = 255 - FIXED - 2
NO_MAG = 32767
HEAD = 40


def csv_field(line, index, cap):
    """Field `index` of a line (bytes, no LF), unquoted; None when the line has fewer fields or the field holds `cap`
    bytes or more (core/Objects csvField's buffer)."""
    if line.endswith(b"\r"):
        line = line[:-1]
    n, pos, k = len(line), 0, 0
    while True:
        out = bytearray()
        if pos < n and line[pos:pos + 1] == b'"':
            pos += 1
            while pos < n:
                c = line[pos:pos + 1]
                if c == b'"':
                    if line[pos + 1:pos + 2] == b'"':
                        out += b'"'
                        pos += 2
                        continue
                    pos += 1
                    break
                out += c
                pos += 1
            while pos < n and line[pos:pos + 1] != b";":
                pos += 1
        else:
            while pos < n and line[pos:pos + 1] != b";":
                out += line[pos:pos + 1]
                pos += 1
        if k == index:
            return bytes(out) if len(out) < cap else None
        if pos >= n:
            return None
        pos += 1
        k += 1


def sanitize(b):
    return bytes(c if 0x20 <= c <= 0x7E and c not in b'"\\' else 0x3F for c in b)


def decimal(s, decimals):
    """'[-]digits[.digits]' scaled by 10**decimals, the first dropped digit rounding half up; None when invalid."""
    neg = s.startswith(b"-")
    if neg:
        s = s[1:]
    v, digits, frac, rnd = 0, 0, -1, 0  # at most 9 digits once scaled (core/Objects: 32-bit long)
    for c in s:
        if c == 0x2E and frac < 0:
            frac = 0
            continue
        if not 0x30 <= c <= 0x39:
            return None
        if frac >= decimals:
            if frac == decimals:
                rnd = 1 if c >= 0x35 else 0
            frac += 1
            continue
        digits += 1
        if digits > 9:
            return None
        v = v * 10 + c - 0x30
        if frac >= 0:
            frac += 1
    pad = decimals - (0 if frac < 0 else min(frac, decimals))
    if digits == 0 or digits + pad > 9:
        return None
    v *= 10 ** pad
    v += rnd
    return -v if neg else v


def sexagesimal(s, decimals, sign):
    neg = False
    if sign and s[:1] in (b"+", b"-"):
        neg = s[:1] == b"-"
        s = s[1:]
    parts = s.split(b":")
    if len(parts) != 3:
        return None
    d, m, sec = parts
    if not (1 <= len(d) <= 3 and 1 <= len(m) <= 2) or not (d + m).isdigit() or not d.isascii() or sec[:1] == b"-":
        return None
    sv = decimal(sec, decimals)
    if sv is None:
        return None
    unit = 10 ** decimals
    if int(m) >= 60 or sv >= 60 * unit:
        return None
    v = (int(d) * 3600 + int(m) * 60) * unit + sv
    return -v if neg else v


def display(name):
    i = 0
    while i < len(name) and chr(name[i]).isascii() and chr(name[i]).isalpha():
        i += 1
    if i == 0 or i >= len(name) or not 0x30 <= name[i] <= 0x39:
        return name
    j = i
    while j < len(name) and 0x30 <= name[j] <= 0x39:
        j += 1
    z = i
    while z + 1 < j and name[z] == 0x30:
        z += 1
    return name[:i] + b" " + name[z:j] + name[j:]


def parse_row(line):
    """One CSV line (bytes, no LF, cut at MAX_LINE) -> (ra, dec, mag, size, minor, surf, type, m, id, names) or None."""
    name, typ, ra, dec = (csv_field(line, i, cap) for i, cap in enumerate((48, 16, 24, 24)))
    if None in (name, typ, ra, dec) or name in (b"Name", b"") or typ == b"NonEx":
        return None
    r = sexagesimal(ra, 2, False)
    d = sexagesimal(dec, 1, True)
    if r is None or r >= 8640000 or d is None or not -3240000 <= d <= 3240000:
        return None
    ident = display(sanitize(name))
    if len(ident) > ID_MAX:
        return None
    t = TYPES.index(typ.decode("latin-1")) if typ.decode("latin-1") in TYPES[1:] else 0
    size, minor, surf = 0, 0, NO_MAG
    f = csv_field(line, 5, 24)
    v = decimal(f, 1) if f is not None else None
    if v is not None and 0 < v <= 65535:
        size = v
    f = csv_field(line, 6, 24)
    v = decimal(f, 1) if f is not None else None
    if v is not None and 0 < v <= 65535:
        minor = v
    f = csv_field(line, 13, 24)
    v = decimal(f, 2) if f is not None else None
    if v is not None and -32767 < v < NO_MAG:
        surf = v
    mag = NO_MAG
    for col in (9, 8):
        f = csv_field(line, col, 24)
        v = decimal(f, 2) if f is not None else None
        if v is not None and -32767 < v < NO_MAG:
            mag = v
            break
    m = 0
    f = csv_field(line, 23, 24)
    if typ != b"Dup" and f is not None and f[:1] != b"-":
        v = decimal(f, 0)
        if v is not None and 0 < v <= 110:
            m = v
    names = csv_field(line, 28, 400)
    names = sanitize(names) if names is not None else b""
    mx = NAMES_MAX - len(ident)
    if len(names) > mx:
        k = mx
        while k > 0 and names[k:k + 1] != b",":
            k -= 1
        names = names[:k if k > 0 else mx]
    return r, d, mag, size, minor, surf, t, m, ident, names


def pack(row):
    r, d, mag, size, minor, surf, t, m, ident, names = row
    body = struct.pack("<IihHHhBB", r, d, mag, size, minor, surf, t, m) + ident + b"\0" + names
    return bytes([len(body) + 1]) + body


def build(texts):
    """objects.bin from the CSV files' bytes, in order."""
    recs = []
    for text in texts:
        for line in text.split(b"\n"):
            row = parse_row(line[:MAX_LINE])
            if row is not None:
                recs.append(pack(row))
    body = b"".join(recs)
    return struct.pack("<8sIII20s", b"OAFEOBJ1", 2, len(recs), HEAD + len(body), SOURCE) + body


def fetch(cache):
    os.makedirs(cache, exist_ok=True)
    texts = []
    for url in URLS:
        path = os.path.join(cache, RELEASE + "_" + url.rsplit("/", 1)[1])
        if not os.path.exists(path):
            print("download", url, file=sys.stderr)
            with urllib.request.urlopen(url, timeout=120) as r, open(path + ".part", "wb") as f:
                f.write(r.read())
            os.replace(path + ".part", path)
        texts.append(open(path, "rb").read())
    return texts


# ---- --fixture: firmware/link/test/test_core/objects_fixture.inc (made-up rows in OpenNGC's layout, no real data) ----
def row(name, typ, ra, dec, majax="", bmag="", vmag="", m="", common="", notes="", minax="", surfbr=""):
    f = ([name, typ, ra, dec, "Xyz", majax, minax, "", bmag, vmag] + [""] * 3 + [surfbr] + [""] * 9 +
         [m, "", "", "", "", common, "", notes, "1"])
    return ";".join(f)


# Every value is made up (no OpenNGC row, position or magnitude is copied).
FIXTURE = [
    "Name;Type;RA;Dec;Const;MajAx;MinAx;PosAng;B-Mag;V-Mag;J-Mag;H-Mag;K-Mag;SurfBr;Hubble;Pax;Pm-RA;Pm-Dec;RadVel;"
    "Redshift;Cstar U-Mag;Cstar B-Mag;Cstar V-Mag;M;NGC;IC;Cstar Names;Identifiers;Common names;NED notes;"
    "OpenNGC notes;Sources",
    row("NGC0007", "G", "00:01:02.34", "+01:02:03.4", "1.25", "12.30", "11.80", common="Test Galaxy",
        minax="0.80", surfbr="22.46"),
    row("NGC0042", "Cl+N", "05:12:34.56", "-04:11:22.3", "70.00", "5.10", "5.20", "042", "Great Test Nebula,Test Nebula",
        minax="60.00", surfbr="-3.20"),
    row("NGC0043", "OCl", "05:13:00.00", "-00:27:13.6", "", "", "", "", "Test Nebula Cluster"),  # Dec -0 deg
    row("IC0005", "PN", "23:59:59.99", "+89:59:59.9", "", "13.10", ""),  # B only, at the pole, RA just below 24 h
    row("IC0006", "NonEx", "01:00:00.00", "+10:00:00.0"),  # dropped
    row("IC0007", "G", "", ""),  # no position: dropped
    row("IC0008", "G", "24:00:00.00", "+10:00:00.0"),  # RA out of range: dropped
    row("IC0009", "G", "10:00:00.00", "+91:00:00.0"),  # Dec out of range: dropped
    row("NGC0050", "Dup", "13:20:00.00", "+50:00:00.0", m="010"),  # a Dup keeps no Messier number
    row("NGC0051", "G", "13:20:00.00", "+50:00:00.0", "20.00", "8.30", "7.86", "010", "Test Wheel Galaxy",
        minax="x", surfbr="23.455"),  # junk MinAx: none; SurfBr rounds
    row("NGC0052A", "G", "12:00:00.123", "-30:00:00", "", "", "14.567"),  # rounding, a suffix, Dec without decimals
    row("IC0080 NED01", "G", "01:20:00.00", "+20:00:00.0"),
    row("M040", "**", "12:00:00.0", "+57:00:00", m="040", common="Test Double"),
    row("Mel022", "OCl", "03:30:00.0", "+20:00:00", "120.00", "", "1.20", "045", "Test Cluster,Seven Test Sisters"),
    '"NGC0060";"G";"02:00:00.00";"+02:00:00.0";Xyz;;;;;;;;;;;;;;;;;;;;;;;;"Quoted; Name,Say ""Hi""";;"a; note";1',
    row("NGC0061", "Weird", "02:10:00.00", "+02:10:00.0", "abc", "x", "-0.50", "xyz", "Odd \x7f\\Name"),
    "NGC0062;G;02:20:00.00;+02:20:00.0",  # a short row: no more fields
    row("NGC0063", "G", "02:30:00.00", "+02:30:00.0", common="A" * 120 + "," + "B" * 120 + ",Cut"),  # names cut
    row("NGC0064", "G", "2:3:4.5", "+2:3:4"),  # one-digit parts
    row("NGC0065", "G", "02:60:00.00", "+02:00:00.0"),  # minutes out of range: dropped
    row("ABCDEFGHIJKLMNOPQRSTUVWXYZ1", "G", "03:00:00.00", "+03:00:00.0"),  # id too long: dropped
    "NGC0066;G;03:10:00.00;+03:10:00.0\r",  # CR before the LF
    row("NGC0067", "G", "03:20:00.00", "+03:20:00.0", common="x" * 400),  # too long for its buffer: no names
    row("NGC0068", "G", "03:30:00.00", "+03:30:00.0", common="x" * 600),  # past the line cut: no names either
    row("IC0099", "G", "10:00:42949673", "+10:00:00.0"),  # seconds past 32 bits once scaled: dropped, never wrapped
    row("IC0098", "G", "10:10:00.00", "+10:00:00.0", "9999999", "99999999", "99999999",
        minax="9999999", surfbr="99999999"),  # no size, no magnitude, no minor axis, no surface brightness
    row("LONGIDENTIFIERABCDEFGHI", "G", "04:00:00.00", "+04:00:00.0", common="N" * 220),  # the longest record: 254 bytes
]


def cstr(lines):
    def esc(s):
        return "".join("\\%03o" % ord(c) if ord(c) < 0x20 or ord(c) > 0x7E else "\\" + c if c in '"\\' else c
                       for c in s)
    return "\n".join('    "%s\\n"' % esc(l) for l in lines)


def fnv(data):
    h = 0xCBF29CE484222325
    for x in data:
        h = ((h ^ x) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def write_fixture():
    text = ("\n".join(FIXTURE) + "\n").encode("latin-1")
    data = build([text])
    inc = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "test", "test_core", "objects_fixture.inc")
    with open(inc, "w", newline="\n") as f:
        f.write("// Generated by firmware/link/tools/make_objects.py --fixture: made-up OpenNGC-style rows and the script's"
                " output.\n")
        f.write("static const char *const kObjFixture =\n%s;\n" % cstr(FIXTURE))
        f.write("static const unsigned long kObjFixtureSize = %d;\n" % len(data))
        f.write("static const unsigned long kObjFixtureCount = %d;\n" % struct.unpack_from("<I", data, 12)[0])
        f.write("static const unsigned long long kObjFixtureFnv = 0x%016XULL;\n" % fnv(data))
        f.write("static const char kObjFixtureHex[] = \"%s\";\n" % data.hex())
    print("wrote", os.path.normpath(inc), len(data), "bytes")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--cache", help="download folder (kept for reruns)")
    ap.add_argument("--out", help="objects.bin to write")
    ap.add_argument("--fixture", action="store_true", help="write the host test's fixture instead")
    a = ap.parse_args()
    if a.fixture:
        return write_fixture()
    if not a.cache or not a.out:
        ap.error("--cache and --out are needed")
    data = build(fetch(a.cache))
    with open(a.out, "wb") as f:
        f.write(data)
    h = hashlib.sha256(data).hexdigest()
    with open(a.out + ".sha256", "w", newline="\n") as f:
        f.write("%s  %s\n" % (h, os.path.basename(a.out)))
    print("%s: %d objects, %d bytes, sha256 %s" % (a.out, struct.unpack_from("<I", data, 12)[0], len(data), h))


if __name__ == "__main__":
    main()
