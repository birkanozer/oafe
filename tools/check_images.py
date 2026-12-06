"""Fails when a committed PNG is damaged (e.g. a line-ending conversion stripped the CR from its signature), or when the
wiki's images and its links disagree.

Walks every tracked *.png (as checked out in the working tree): signature, chunk CRCs, IEND and the image data must inflate.
Then the wiki: every image link in docs/wiki/*.md (`](images/x.png)`) names a tracked file in docs/wiki/images/, and every
tracked file there is linked by some page (a shot nobody shows is left over from a rename). Run by tools/gate.sh."""
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

SIG = b"\x89PNG\r\n\x1a\n"


def problem(data: bytes) -> str:
    if data[:8] != SIG:
        return "bad signature"
    i, idat = 8, bytearray()
    while i + 12 <= len(data):
        (n,) = struct.unpack(">I", data[i : i + 4])
        kind, body = data[i + 4 : i + 8], data[i + 8 : i + 8 + n]
        if len(body) != n or i + 12 + n > len(data):
            return "truncated"
        if zlib.crc32(kind + body) != struct.unpack(">I", data[i + 8 + n : i + 12 + n])[0]:
            return f"bad CRC in {kind.decode('latin-1')}"
        if kind == b"IDAT":
            idat += body
        if kind == b"IEND":
            try:
                zlib.decompress(bytes(idat))
            except zlib.error as e:
                return f"image data: {e}"
            return ""
        i += 12 + n
    return "no IEND"


WIKI = "docs/wiki/"
LINK = re.compile(r"""(?:\]\(|src=["'])images/([^)"'\s]+)""")


def wiki_problems(root: Path, tracked: list) -> list:
    images = {f[len(WIKI + "images/"):] for f in tracked if f.startswith(WIKI + "images/")}
    linked, bad = set(), []
    for page in sorted((root / WIKI).rglob("*.md")):
        for n, line in enumerate(page.read_text(encoding="utf-8").splitlines(), 1):
            for name in LINK.findall(line):
                linked.add(name)
                if name not in images:
                    bad.append(f"{page.relative_to(root).as_posix()}:{n}: broken image link images/{name}")
    bad += [f"{WIKI}images/{name}: not linked from any wiki page" for name in sorted(images - linked)]
    return bad


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    try:
        out = subprocess.run(["git", "ls-files", "-z"], cwd=root, capture_output=True, check=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        print(f"check_images: cannot list the tracked files: {e}", file=sys.stderr)
        return 1
    files = [f for f in out.decode("utf-8").split("\0") if f.lower().endswith(".png")]
    bad = []
    for f in files:
        try:
            p = problem((root / f).read_bytes())
        except OSError as e:
            p = f"cannot read: {e.strerror}"
        if p:
            bad.append((f, p))
    for f, p in bad:
        print(f"check_images: {f}: {p}", file=sys.stderr)
    print(f"check_images: {len(files)} PNGs, {len(bad)} damaged")
    tracked = [f for f in out.decode("utf-8").split("\0") if f]
    wiki = wiki_problems(root, tracked)
    for w in wiki:
        print(f"check_images: {w}", file=sys.stderr)
    print(f"check_images: wiki images and links, {len(wiki)} problems")
    return 1 if bad or wiki else 0


if __name__ == "__main__":
    sys.exit(main())
