# 0003 — Object catalog from OpenNGC; star names: IAU proper names and Tycho IDs

Status: decided by the user 2026-12-06.

- T1 and T2 are built in round v0.21 (not cut).
- Objects come from OpenNGC, built on the Link into `objects.bin` (never in the repo or a release).
- The star chart covers the camera field around the target, stars to magnitude 11, at most 300 stars.
- A tapped star shows its IAU WGSN proper name when it has one (about 450 bright stars, matched by position) and its
  Tycho ID ("TYC 1234-5678-1") always; a star with neither (not possible once IDs exist) falls back to "Star, mag 8.5".
- Tycho-2 stays: OpenNGC has no field stars, and plate solving, Align, Centre on target, Keep centred and the polar
  run match against `stars.bin`.

## Controller rulings (binding unless unsafe)

- **Tycho IDs go in a sidecar file, `stars.ids`**, one fixed-size record per `stars.bin` record in the same order
  (TYC1, TYC2, TYC3), written by the same build (`core/Tycho` and `tools/make_catalog.py`, kept byte-identical, fixture
  regenerated). `stars.bin` and its format stay unchanged, so the solver is untouched and an existing card keeps
  solving; without `stars.ids` the chart shows the proper name or "Star, mag 8.5" and Settings › SD card offers a
  rebuild to add the IDs. Upload accepts the sidecar like the catalog (`.part`, size check against `stars.bin`'s count).
  Size: about 2.5 million records x 6 bytes, ~15 MB (verify).
- IAU proper names: a small table (name, RA, DEC, Vmag) shipped in the page or built with the objects; verify the
  WGSN list's terms before shipping it (names are facts; the list's own licence decides whether it may ship in the
  page or must be downloaded like OpenNGC).
