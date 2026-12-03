# Star Catalog

Plate solving, polar alignment by solving and the "Solve & Sync" step of Easy start need a star catalog on the Link's
microSD card: **`OAFE/CATALOG/stars.bin`** (about 16 MB, 2.0 million stars, Tycho-2 down to magnitude VT 12). Everything
else works without it.

**This project never ships the catalog.** It is built from the original Tycho-2 data, which is CC BY-NC 3.0 IGO
(free for non-commercial use with credit), on your own Link or PC.

Settings > SD card > **Star catalog** shows what is on the card ([Link and Phone Guide](Link-and-Phone-Guide#settings--sd-card)).

## Three ways to get it there

### 1. Build it on the Link

1. Save a phone hotspot that has **mobile data** (Settings > Network) and let the Link join it (with Own WiFi On it joins while no
   phone is on its own WiFi, and your phone can rejoin `OAFE-Link` after; with Auto it joins at once and its access
   point goes down, so put the phone on the same hotspot).
2. Settings > SD card > **Build from Tycho-2**.

The Link downloads the original Tycho-2 files from CDS (`tyc2.dat.00..19.gz` and `suppl_1.dat.gz`, about 160 MB of
mobile data; the CfA VizieR mirror if CDS fails), unpacks and converts them one at a time and writes the same
`stars.bin` as the PC script. Expect roughly 10 to 20 minutes (an estimate, not yet timed on the board).

- It pauses while the mount moves or a session or plate solve runs and carries on later from the last finished file,
  also after a restart (tap **Build** again: it skips the finished files).
- **Cancel the build** deletes what it downloaded.
- The Link never starts it by itself: while the card has no catalog and the hotspot has internet, the page shows a
  "Star catalog missing" banner with a **Build** button.

![Building the catalog](images/web-settings-sd-build.png)

### 2. Make it on a PC, upload from the phone

```
.venv/Scripts/python.exe firmware/link/tools/make_catalog.py --cache <download folder> --out <folder>/stars.bin
```

(macOS / Linux: `.venv/bin/python`.) It downloads about 170 MB once into the cache folder and also writes
`stars.bin.sha256`. Then on the phone: Settings > SD card > **Catalog file (stars.bin)**, pick it, **Upload to the
card**. It goes in 64 KB pieces; STOP keeps working; the old catalog stays until the new one is complete. The page
checks the file starts with `OAESTAR1` before sending.

### 3. Card reader

Copy `stars.bin` to the card as `OAFE/CATALOG/stars.bin`.

## What the solver needs

- About 8 or more catalog stars in the frame. Tycho-2 has only 14 to 17 stars down to VT 12 in a ~1° field near the
  galactic poles: pick a field with brighter stars (or the Milky Way) and a longer exposure there.
- The pixel scale of the optics preset in use, to start its search ([Camera and Imaging](Camera-and-Imaging#telescope-and-optics)).
- The mount's position: it searches 5° around it by default.

## Licence and credit

The catalog is data, not code, and not under this project's licence.

- Source: the Tycho-2 Catalogue (Høg et al. 2000, A&A 355, L27), CDS catalogue I/259, based on observations made with
  the ESA Hipparcos satellite.
- Read from `https://cdsarc.cds.unistra.fr/ftp/I/259/` or the CfA VizieR mirror
  `https://vizier.cfa.harvard.edu/ftp/cats/I/259/`.
- Licence CC BY-NC 3.0 IGO: non-commercial use with credit. Never commit it to a repository or attach it to a release.
- Acknowledgement: this uses the VizieR catalogue access tool, CDS, Strasbourg, France.
