# Star Catalog

Plate solving, Solve and sync here and the automatic alignment (Adjust > Align) need a star catalog on the Link's
microSD card: **`OAFE/CATALOG/stars.bin`** (about 16 MB, 2.0 million stars, Tycho-2 down to magnitude VT 12). Everything
else works without it. Two more files on the card are optional: **`stars.ids`** gives every star of Point's star
chart its Tycho number, and **`objects.bin`** adds about 14,000 galaxies, nebulae and clusters to Point's search
([below](#object-catalog-objectsbin)).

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
`stars.bin` and `stars.ids` as the PC script. Expect roughly 10 to 20 minutes (an estimate, not yet timed on the board).

- It pauses while the mount moves or a session or plate solve runs and carries on later from the last finished file,
  also after a restart (tap **Build** again: it skips the finished files).
- **Cancel the build** deletes what it downloaded (the banner's Stop does the same, after a confirm, while the build downloads; not while it writes `stars.bin`).
- The Link never starts it by itself: while the card has no catalog and the hotspot has internet, the page shows a
  "Star catalog missing" banner with a **Build** button.

![Building the catalog](images/web-06-settings-15-sd-build.png)

### 2. Make it on a PC, upload from the phone

```
.venv/Scripts/python.exe firmware/link/tools/make_catalog.py --cache <download folder> --out <folder>/stars.bin
```

(macOS / Linux: `.venv/bin/python`.) It downloads about 170 MB once into the cache folder and also writes
`stars.bin.sha256` and `stars.ids` beside it. Then on the phone: Settings > SD card > **Catalog file (stars.bin,
stars.ids or objects.bin)**, pick `stars.bin`, **Upload to the card**, then `stars.ids` the same way. It goes in 64 KB
pieces; STOP keeps working; the old file stays until the new one is complete. The page tells the files apart by their
first bytes (`OAESTAR1`, `OAETYCID`).

### 3. Card reader

Copy `stars.bin` to the card as `OAFE/CATALOG/stars.bin` (and `stars.ids` as `OAFE/CATALOG/stars.ids`).

## Tycho IDs (`stars.ids`)

About 8 MB: one Tycho-2 number per star of `stars.bin`, in the same order. Point's star chart shows it for a tapped star
(`TYC 4766-2450-1`); plate solving never reads it. A `stars.bin` built before v0.21 works as before but has no
`stars.ids`: build the catalog again on the Link, or make both on a PC and upload them. Any new `stars.bin` removes the
old `stars.ids`, so the two always belong together.

About 450 bright stars also show their IAU proper names (Vega, Alnilam); that short list ships with the firmware.

## Object catalog (`objects.bin`)

Galaxies, nebulae and clusters with their common names (NGC, IC and Messier, 14,023 objects, about 390 KB) from
**OpenNGC**, for Point's search ("from the card"). Like the star catalog it is never shipped: your Link or PC builds it.

- On the Link: Settings > SD card > **Build from OpenNGC** (a joined hotspot with internet, about 4 MB of mobile data).
- On a PC: `.venv/Scripts/python.exe firmware/link/tools/make_objects.py --cache <download folder> --out
  <folder>/objects.bin`, then upload it like `stars.bin` (it starts with `OAFEOBJ1`) or copy it to
  `OAFE/CATALOG/objects.bin`.

Both read the same pinned OpenNGC release (v20260501), so both give the same file.

**Format 2 (from v0.22.0-beta.11).** Each record also holds the object's minor axis and OpenNGC's surface brightness (`SurfBr`),
about 390 KB in all. Point's **Only what this optics can show**, its **Tonight** and **Next 5 nights** lists and the
wide star chart's object marks need it: the phone downloads the file once per page load (about 1 s; later visits get
"not modified") and works the rest out itself. A catalog built by an older Link still searches, but the page asks
for **Build from OpenNGC** (or an upload) again; nothing else is lost, and one rebuild is all it takes.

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
- `stars.ids` is Tycho-2 data too: the same licence and credit.

The object catalog: OpenNGC by Mattia Verga and contributors (`https://github.com/mattiaverga/OpenNGC`), CC BY-SA 4.0.
`objects.bin` is an adaptation of it, built on your own Link or PC and not shipped by this project. The star names: the
IAU Working Group on Star Names (WGSN) list; the names are facts, the list's file is released under Creative Commons
Attribution. Both credits are also in Settings > SD card and `THIRD_PARTY_NOTICES.md`.
