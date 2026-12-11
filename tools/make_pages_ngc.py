"""Builds pages/ngc.json, the reduced OpenNGC table of the GitHub Pages calculator (stdlib only).

Source: OpenNGC by Mattia Verga (https://github.com/mattiaverga/OpenNGC), the release firmware/link/tools/make_objects.py
pins (database_files/NGC.csv and addendum.csv, checked against the sha256 below). Licence CC BY-SA 4.0: the table is an
adaptation under the same licence, credited on the page. It is built by .github/workflows/pages.yml for the Pages site
only: never committed (git-ignored) or attached to a release.

Rows: the objects firmware/link/tools/reach_estimate.py's load() keeps (its parsing, groups and derived surface
brightness), each [name, Messier number, common name, group, RA deg, Dec deg, major axis arcmin, mag, mag/arcsec2]
(missing values null; group as in pages/reach.js).

    python3 tools/make_pages_ngc.py --cache <download dir> --out pages/ngc.json
"""
import argparse
import hashlib
import json
import os
import sys
import urllib.request

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "firmware", "link", "tools"))
import make_objects  # noqa: E402  (RELEASE, URLS, display)
import reach_estimate  # noqa: E402  (load, GROUPS)

SHA256 = {"NGC.csv": "840fe0c9ee1332e551b2e722a0e92726cd7b157914a3d2177602832aadd3aa9e",
          "addendum.csv": "1d8f0914e643ada325a5a94d88d8fefad6a4937a2f77cc34f21483af22b11983"}
assert make_objects.RELEASE == "v20260501", "new OpenNGC release: update SHA256"


def fetch(cache):
    """The release's two files in cache/<release>/, downloaded once; exits when a hash does not match."""
    d = os.path.join(cache, make_objects.RELEASE)
    os.makedirs(d, exist_ok=True)
    for url in make_objects.URLS:
        fn = url.rsplit("/", 1)[1]
        path = os.path.join(d, fn)
        if not os.path.exists(path):
            print("download", url, file=sys.stderr)
            with urllib.request.urlopen(url, timeout=120) as r:
                data = r.read()
            with open(path + ".part", "wb") as f:
                f.write(data)
            os.replace(path + ".part", path)
        h = hashlib.sha256(open(path, "rb").read()).hexdigest()
        if h != SHA256[fn]:
            sys.exit("%s: sha256 %s, expected %s (delete it to download again)" % (path, h, SHA256[fn]))
    return d


def rows(objs):
    groups = list(reach_estimate.GROUPS)  # values unrounded: the page then matches reach_estimate.py on the CSV exactly
    return [[make_objects.display(o["name"].encode()).decode(), o["m"], o["common"], groups.index(o["group"]),
             o["ra"], o["dec"], o["a"], o["mag"], o["sb"]] for o in objs]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", required=True, help="download folder (kept for reruns)")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    out = rows(reach_estimate.load(fetch(a.cache)))
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"source": "OpenNGC " + make_objects.RELEASE, "licence": "CC BY-SA 4.0", "rows": out}, f,
                  ensure_ascii=False, separators=(",", ":"))
    print("%s: %d objects, %d bytes" % (a.out, len(out), os.path.getsize(a.out)))


if __name__ == "__main__":
    main()
