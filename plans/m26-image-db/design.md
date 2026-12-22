# m26-image-db: design

Status: approved (user, 2026-12-22), starts after m28; the rulings of 2026-12-20 and the m28 names are folded in (2026-12-22). User rulings of 2026-12-19/20 are marked (user). This design's own
calls are marked (ruling). Open questions only the user can answer are at the end. `plan.md` is the build plan.

## Intent

A shared image database (user 2026-12-19). Users contribute Iris stacks to a separate public repo, `openastrocam-images`. The
Pages compare page browses them by rig and opens them in the m16 viewer. m17's benchmark views then compare a user's
images with other people's, and m21's standard sky tests compare across rigs. Users can still compare their own files
without sharing anything (m16/m17, unchanged).

## Goals

1. **The image repo** `github.com/birkanozer/openastrocam-images` (private at first, public later: user; created only with
   the user's OK at m26 start). It holds the licence (CC BY-NC 4.0), the contributor licence (CLA), the attribution rule and the
   contribution guide.
2. **One contribution** is a stack FITS, its JPEG and a small manifest (~5 MB), with no single frames (user). It comes
   in by GitHub PR only (user).
3. **One schema and one checker** live in `pages/contrib.js` (pure, node-tested): the required, optional and forbidden
   values, the ranges and the consistency rules. The compare page runs it before the download. The image repo's CI runs
   the same file from a pinned openastrocam commit. A change to the list is a change in one place (the user may revise it).
4. **The export** on the compare page writes the three files: FITS cards on an allow-list, the latitude rounded to 5°,
   no longitude or GPS, the JPEG without its metadata, and a neutral file name.
5. **The CI in the image repo** checks every PR (presence, range, consistency, the CLA acceptance) and builds the
   gallery index on every merge. It recomputes the measures itself and never trusts submitted numbers.
6. **The gallery** on the compare page fetches that index, matches by rig, shows the ready attribution line under every
   photo and opens an image in the m16 viewer (`addImage`). m17's benchmark views use the same records.
7. Five languages, the wiki, CONTRIBUTING in the image repo. Phone-first: every view judged on one 375x812 screen.

## Non-goals

- No e-mail contributions (user). No upload from the page: the page downloads the files and the user opens the PR on
  GitHub. There is no account, server or token on Pages.
- No single frames, no dark masters, no session texts. m21's `bench result:` line and its `am=` never leave the card.
- No proof that an Iris wrote the values (user ruling 8). The checks are presence, range and consistency, plus the
  maintainer's review of every PR.
- No Git LFS and no release assets for now. Plain git is used until the size limit below is near.
- No images, records or index in this repo or a release (CLAUDE.md: no non-commercial data here). The page fetches
  them at runtime.

## Constraints and facts (from the code and GitHub's docs)

- **What Iris writes** (`core/Fits.cpp:75-200`): light stacks are float32 1280x948 with a two-block header, ~4.86 MB
  (`hw/Session.cpp:131`). The cards: `EXPTIME`, `GAIN`, `DATE-OBS` (full UTC seconds), `OBJECT` (only with a target),
  `OBJCTRA`/`OBJCTDEC`, `SITELAT`/`SITELONG` (by the location setting), `BAYERPAT`, `IMAGETYP`, `OACMODE`,
  `OACTEMP` (`t<C>` or `notemp`), `OACBIAS`, `OACDIE`, `STACKCNT`, `TELESCOP`, `APTDIA` (absent for a finder preset),
  `FOCALLEN`, `PIXSCALE`, a free-text `COMMENT optics:` (the user's optics note), `TELFOCAL`, `EYEPFL`/`EYEPAFOV`
  (absent at prime focus), `BARLOW`, `CAMLENS` (afocal only), `CAMPOS`, the m18 sky cards (`SKYMAG` absent on
  `SKYERR` `nodark`/`fewstars`/`noscale`; a lower bound with the `floor` flag), `SKYALT` (exact mode) or `SKYALTB`,
  `INSTRUME`, `SWCREATE` (`OAC Iris <version>`), and `HISTORY` processing cards. Stacks carry no `CCD-TEMP`. m18's
  optics and sky cards exist from **v0.22.0-beta.9**. m21 adds `BENCHVER` to test runs.
- **File names** on the card carry the full UTC time (`<target>_..._<yyyymmddhhmmss>`, decision 2026-12-07).
- **The JPEG** carries a GPS IFD, a UserComment with the FITS keys (site included) and an ImageDescription with the
  pointing (`core/Exif.cpp`). `pages/exif.js` only parses. Removing APP1 is new code, but small.
- **Longitude leak** (m18 design): the time, the pointing, the altitude and the latitude together give the longitude
  back. Dropping `OBJCTRA` does not help, because the image can be plate-solved. At m21's field `NPS1` the altitude is
  the latitude ±1°.
- **Matching code exists:** `pages/record.js` (`recordOf`, `match`, the latitude band `round(lat/5)*5`, `altBand` from
  `SKYALT`/`SKYALTB`) and `pages/bench.js` (`loadIndex`, `clean`: needs `meth`, `rig`, `cond`, `set`). Today
  `compare.js:487` reads `INDEX = "bench/index.json"` (an empty array), and `pages/sw.js` caches it.
- **m21 brings** `measureFile` (moved out of `compare.worker.js`), `toZenith(mag, alt)` (airmass correction, k = 0.25)
  and the bench version in `record.js`. m26 builds on them, so **m26 starts after m21 merges**.
- **The m17 privacy rules today:** the compare page never reads a file's own site (m17 ruling 3, `labels.js` header,
  CLAUDE.md 2026-12-19 line). The export has to read `SITELAT` once to round it: a change to those three (below).
- **GitHub limits** (docs.github.com, read 2026-12-20): Git warns above 50 MiB and blocks files above 100 MiB. A file
  added in the browser may be at most 25 MiB. A repo should ideally stay under 1 GB, and under 5 GB is strongly
  recommended. A Pages site may be at most 1 GB, with a soft limit of 100 GB of bandwidth a month and a 10 min deploy
  timeout.
- **Cross-origin:** `raw.githubusercontent.com` sends `Access-Control-Allow-Origin: *` and `cache-control: max-age=300`
  (checked with curl 2026-12-20). `birkanozer.github.io/openastrocam-images/` is the **same origin** as the Pages site
  (`birkanozer.github.io/openastrocam/`), so the index needs no CORS. The service worker's scope (`/openastrocam/`) does not cover
  `/openastrocam-images/`, so the index is not cached offline.
- **CLA bots:** CLA Assistant Lite (`contributor-assistant/github-action`), which keeps the signatures in a JSON file in
  the repo, was **archived on 2026-03-23** and is no longer maintained (its README). The hosted CLA Assistant
  (cla-assistant.io) was not read: where it keeps the acceptances is unverified.

## Design

### The image repo (`openastrocam-images`)

```
README.md          what it is, how to browse (the Pages gallery), how to contribute (link to CONTRIBUTING)
LICENSE            CC BY-NC 4.0 legal code (official text, unchanged)
ATTRIBUTION.md     the attribution rule and the ready line (below)
CONTRIBUTING.md    the steps (export on the compare page, upload on GitHub, the PR), the required values, the CLA
CLA.md             the contributor licence, "Version: 1" on its first line (settled without a lawyer, see "Legal texts")
.github/pull_request_template.md   the CLA sentence and checklist
.github/workflows/validate.yml     every PR (below)
.github/workflows/index.yml        on merge: builds index.json, deploys it to the repo's Pages
tools/validate.mjs, tools/build_index.mjs   thin wrappers: file IO plus calls into openastrocam's pages/contrib.js
images/<name>.fits, <name>.jpg, <name>.json  one contribution = three files with one base name (flat folder)
```

- **Name** (ruling): `<login>_<target>_<exp>x<gain>_n<count>_<yyyymmdd>_<hash4>`, where the date is UTC and
  `hash4` is the first 4 hex digits of the FITS's SHA-256. It is unique, and it never carries a time or the card's
  name. The export builds it.
- **A flat `images/` folder** (ruling): the export downloads three loose files, and dropping them onto the upload
  page of `images/` needs no folder step. Unverified (t03 checks it): whether the browser upload can create a
  subfolder, and GitHub's listing cap for large folders (it affects browsing only). Monthly folders come later if needed.

### One contribution

- **FITS:** the stack as Iris wrote it, with its data bytes unchanged. The header is rewritten from an
  **allow-list** (ruling): `SIMPLE BITPIX NAXIS NAXIS1 NAXIS2 EXPTIME GAIN DATE-OBS OBJECT OBJCTRA OBJCTDEC BAYERPAT
  ROWORDER IMAGETYP OACVTS XBINNING YBINNING OACMODE OACTEMP OACBIAS OACDIE STACKCNT TELESCOP APTDIA FOCALLEN XPIXSZ
  YPIXSZ PIXSCALE TELFOCAL EYEPFL EYEPAFOV BARLOW CAMLENS CAMPOS SKYMAG SKYZP SKYNSTAR SKYRMS SKYALTB SKYFLAG SKYERR
  SKYMETH INSTRUME SWCREATE BENCHVER END`. Every other card is dropped: `SITELAT`, `SITELONG`, `SKYALT`, any
  `COMMENT` (the optics note is free text), `HISTORY` and foreign keys. `DATE-OBS` is cut to the date
  (`YYYY-MM-DD`, UTC). A typed target (below) is written as its card. The header is padded to whole 2880-byte
  blocks.
- **JPEG:** Iris's stack JPEG, with every APPn segment except APP0 (JFIF) removed, and every COM segment. That drops
  EXIF, GPS, UserComment, ImageDescription and any XMP. The scan data is unchanged, with no re-encode.
- **Manifest `<name>.json`** (`oac-contrib 1`): `{ format, github, credit, cla: "1", consent: true, licence:
  "CC BY-NC 4.0", latBand, typed: { target? }, note?, files: { fits: { sha256, bytes }, jpg: { sha256, bytes
  } } }`. The credit name, the consent and the CLA version have no place in the FITS, so they live here. Each
  contribution records the CLA version it accepted (user).

### Required, optional, forbidden (user list; `contrib.js` `RULES`, one table)

| Value | Where | Rule (ruling where Iris may not write it) |
|---|---|---|
| Iris version | `SWCREATE` | `OAC Iris <semver>`, at least the first release with t00's cards |
| Exposure | `EXPTIME` | 0 < s <= 26.8 |
| Gain | `GAIN` | integer 1..8 |
| Frame count | `STACKCNT` | 1..999, `BITPIX -32`, `IMAGETYP LIGHT`: a stack, never a frame file (a 1-frame session's stack is allowed) |
| Telescope focal length | `TELFOCAL` | 30..5000 mm (every optics range is what Iris accepts, `core/Optics`; the finder starts at 30) |
| Aperture | `APTDIA` | 20..1000 mm, at the finder too (Iris writes the finder preset's own aperture, t00) |
| Eyepiece | `EYEPFL` | 2..60 mm when `CAMPOS = eyepiece`; `0` (none) at `prime` (t00) |
| Barlow | `BARLOW` | 0.2..6 (1 = none) |
| Camera | `INSTRUME` | 1..40 printable characters |
| Camera lens | `CAMLENS` | 1..100 mm when afocal (`eyepiece`); `0` (none) at `prime` (t00) |
| Camera position | `CAMPOS` | `eyepiece`, `finder` or `prime` |
| Sensor temperature | `OACTEMP` | `t<C>` (-25..60) or `notemp`, accepted as "temperature: none"; it drops out of temperature filters |
| SQM | `SKYMAG` + `SKYMETH` | 14..23 with `oac-sky 1`; the `floor` flag is allowed (a bound). No `SKYMAG` (`SKYERR`) is accepted as "SQM not measured": in setup and exposure comparisons, out of SQM filters |
| Latitude | manifest `latBand` | a multiple of 5 in -90..90; rounded by the export from `SITELAT`, else picked from a list (location `Off` writes no latitude) |
| Target | `OBJECT` | `nights::targetOk` characters, at most 40; a session with no target carries `FIELD` (t00); the form may still ask for a name |
| Capture time | `DATE-OBS` | UTC date only, `YYYY-MM-DD`; a value with a time is refused |
| Licence consent | manifest | `consent: true`, `cla` = the current version, `github` = the PR author, `credit` 1..60 characters |
| Optional: standard test | `BENCHVER` | `oac-bench <n>`; m21 test results compare only within one version |
| Optional: note | manifest `note` | at most 200 characters, no URL, e-mail or decimal coordinate pattern |
| Measures | (none) | always recomputed by the CI with `measureFile`, never taken from the contributor (ruling; the user's "optional measure record" comes for free) |
| Forbidden | anywhere | a card outside the allow-list, any key or value that `labels.js` hides (`SITELAT`, `SITELONG`, `SKYALT`, `GPS`, the foreign site keys), a JPEG APPn/COM segment, a manifest key outside the schema |

**Consistency** (ruling): `FOCALLEN` matches `opticsDerivePreset`'s rule from `TELFOCAL`, `EYEPFL`, `BARLOW` and
`CAMLENS` within 1 %. `PIXSCALE` matches 206.265 x `XPIXSZ` / `FOCALLEN` within 1 % (`XPIXSZ` is per stored pixel, so
it already holds the binning); both cards are required. `NAXIS1 x NAXIS2` is 1280x948 and the JPEG's SOF says the same.
The file size equals the header plus the padded data. Both SHA-256 values and sizes match the manifest. The name matches the cards. Size caps: FITS
6 MB, JPEG 4 MB (Iris's colour JPEG is `kW x kH` = 1280x948, `hw/Session.cpp:2169`; at most 3.6 MB raw), manifest 4 KB.

### Privacy: date and altitude (user, 2026-12-20)

- The shared copy keeps the capture **date only** and the 10° altitude band (`SKYALTB`; from `SKYALT` when the file has
  only that), and drops `SKYALT`. Without a time the longitude cannot be worked out, however many files one
  contributor shares. Moon and twilight stay as `SKYFLAG`. Files on the card and on the user's device never change.
- **Zenith correction** (user ruling 7, m21 amendment) happens in the CI, from the band's middle (`SKYALTB + 5`) with
  m21's `toZenith`, never from an exact altitude. It fills m21's zenith fields of the record. At `NPS1` the band says
  less than the 5° latitude band already does.
- **The export reads `SITELAT` once** (only in `contrib.js`) to round it. The exact value is never shown, stored or
  passed on. This changes m17 ruling 3's "never read" for the export only: the CLAUDE.md 2026-12-19 line and the
  `labels.js` header change with it (plan t06).

### CLA and the licences (user rulings 5, 6)

- **CLA (inbound):** the contributor grants the maintainer a perpetual, worldwide, royalty-free, irrevocable,
  non-exclusive, sublicensable licence to use, modify, publish and relicense the photo. They confirm that they took it
  and that it shows no person or private place. `CLA.md` holds the text and `Version: 1`. The texts were settled without a lawyer (user, 2026-12-22; "Legal texts" below). A real name is
  personal data: the CLA says it is published and that the credit can be changed to the GitHub handle on request.
- **How acceptance is recorded** (ruling): a CLA check in the repo's own CI, not a bot. Every contribution's manifest
  carries `consent: true`, the CLA version and `github`. `validate.yml` refuses the PR unless `github` equals the PR
  author (read from the event, not from the PR) and the version is current. The merged PR and its commit are the
  per-contributor, per-version record. A new CLA version is a new number, and older contributions keep theirs. This
  avoids the archived Lite action. The hosted CLA Assistant and a fork of the Lite action are the alternatives.
- **Takedown and credit change:** the owner removes or edits files by an owner PR (the ruleset's bypass; `validate`
  refuses such edits from others). Git history keeps the old files: a hard removal needs a history rewrite, which
  the owner does only when a photo holds something private (PRIVACY.md in the image repo).
- **Licences in the repo:** `LICENSE` (CC BY-NC 4.0) covers `images/` only. `tools/` and the workflows are GPL-3.0-or-later
  like openastrocam (`LICENSE-CODE`), and the README says which licence covers which part.
- **Outbound:** CC BY-NC 4.0. ATTRIBUTION.md gives the line: `Photo: <credit> / OpenAstroCam Images
  (github.com/birkanozer/openastrocam-images), CC BY-NC 4.0`, with `, modified` when changed. The gallery shows the ready line
  under every photo, with a Copy button.

### CI in the image repo (ruling)

- **`validate.yml`** runs on `pull_request_target`, so it uses the base branch's workflow and scripts. A fork PR cannot
  change what checks it. It checks out the base at the trusted ref. It fetches the PR head as **data** into a separate
  folder (`git fetch origin pull/<n>/head`, `persist-credentials: false`) and never runs anything from it. It checks out
  openastrocam's `pages/` at the pinned `OAC_REF` (a commit SHA in the workflow; bumping it is a reviewed PR).
  `permissions: contents: read`. No secrets exist in the repo.
- **What it refuses:** a PR that adds anything other than exactly three files `images/<name>.{fits,jpg,json}`, one that
  modifies or deletes a file, and one whose manifest or files fail `checkContribution`. The error list goes to the job
  log and summary in plain words.
- **The ruleset on `main`** (user step): PRs only, the `validate` check required, no force push, and the owner merges
  each PR after looking at the JPEG (the photo-content check no script makes).
- **`index.yml`** runs on push to `main` and by hand. It reads the live `index.json` (the Pages URL) and reuses the
  entries whose FITS SHA-256 is unchanged, **only when the live index's `oac` equals the current `OAC_REF`**; after a
  ref bump (a new `measure.js`, m21's `k` swapped after the sky nights) it measures everything again. It measures in
  node (`fits.js`, `measureFile`, `recordOf` with `typed.lat` = the manifest's `latBand`, so the record's
  `cond.latBand` is set; the typed target and aperture are already cards), adds the zenith fields and writes `index.json`. It deploys it to the repo's Pages (the site holds only `index.json`, a few
  KB to a few MB). The images stay in git and are served from `raw.githubusercontent.com/<owner>/openastrocam-images/<commit>/
  images/...`, pinned to a commit.

### Index (`oac-index 1`)

```
{ "format": "oac-index 1", "made": "2026-12-20T10:00Z", "oac": "<OAC_REF>",
  "entries": [ { "name", "record": { <recordOf's record: meth, label, kind, cls, rig, cond, set, meas, typed>,
                 "bench": "oac-bench 1" | null, <m21's zenith fields> },
                 "credit", "line": "<the ready attribution line>", "cla": "1",
                 "fits": "<raw URL>", "jpg": "<raw URL>", "bytes": 5100000, "sha256": "..." } ] }
```

- An entry is about 0.8 KB. **Caps** (ruling): the CI fails above 4 MB (about 5000 entries), and the page refuses a body
  over 4 MB (it reads the text first and checks its length). Sharding by camera is the upgrade, when it passes 2 MB.
- `bench.js loadIndex` takes the new shape. Each `entry.record` goes through `clean()`, and the URLs must start with
  the raw prefix of `openastrocam-images`. `pages/bench/index.json` is deleted, and `sw.js` drops it from its lists (cache
  name bumped).
- **Capacity:** about 5 MB a contribution, so the repo reaches 1 GB (the recommended size) at about 180 contributions
  and 5 GB at about 900. Each file is far under the 25 MiB browser upload limit. Before 800 MB the user decides the next
  step (LFS, release assets, or keeping only the JPEG of old entries).

### Compare page: Share (export)

- A **Share** button on a FITS panel opens a sheet. It pairs the JPEG among the open panels (same `DATE-OBS`, `OBJECT`
  and `STACKCNT`; otherwise an "Add the JPEG" picker).
- The sheet shows the required values as a checklist (value, or what is missing and how to fix it on Iris). It asks
  only for the typed values: the target, the aperture at the finder, and the latitude band when there is no `SITELAT`.
  Then come the credit name, the GitHub login (both kept in `localStorage` `oac-contrib-*` after the first share, on
  this device only), the CLA link with its version and the consent checkbox, and the optional note.
- **Download 3 files** runs `checkContribution` on the export's own output and downloads the three files. Then it
  shows four steps: open `github.com/birkanozer/openastrocam-images/upload/main/images`, drop the three files, "Propose
  changes", "Create pull request".
- Bytes: from the panel's file handle (`p.file`) or the kept copy (IndexedDB). The page never uploads anything itself.

### Compare page: Gallery and the benchmark pool

- A **Gallery** button sits beside Open files and works with no image open. It fetches the index once per page load.
- **Match by rig** (user ruling 7): the image shown (or m17's rig form when none is open) gives the rig. The filters
  are the latitude band ±5, camera, telescope (aperture, focal length), eyepiece, Barlow, temperature ±5 °C and sky ±0.5
  mag/arcsec² (m17's `match` view 2 with its tolerances). Each chip turns off to widen the match. The sky and the limit
  use the zenith fields when both sides have them.
- A **standard test** entry (`bench` set) matches only entries with the same bench version, and test results are
  compared only within it (user ruling 7). An ordinary image never matches a test.
- **Open** fetches the FITS (raw URL, CORS `*`) into `addImage` and switches to Images. The caps and the Keep switch
  apply as to any file. The panel's label line ends with the credit.
- m17's Benchmark views take the index entries as their pool (today's empty `pool`).

```
375 px ───────────────────────────────
[Open files] [Gallery]           ⋯
Gallery · 14 match your rig
[lat 40 ±5 ✓][OV5640 ✓][102/1300 ✓]
[25 mm ✓][Barlow x1 ✓][t10 ±5 ✓][SQM ±0.5 ✓]
┌──────┐ M27 · 20 s x2 · 30 fr
│thumb │ SQM 20.6 · 2027-01-12
└──────┘ Photo: <credit> / OpenAstroCam Images
         (github.com/birkanozer/openastrocam-
         images), CC BY-NC 4.0  [Copy]
         [Open]
┌──────┐ BENCH-NPS1 · sky test 1 ...
...                       (scrolls)
───────────────────────────────────────
```

The Share sheet's first 812 px: a summary line ("12 of 13 values ready"), only the failing or typed rows (the passing
rows folded under "Show all"), the credit, the login, the consent box with the CLA link, and Download docked at the
bottom. The note sits under a fold. A sheet with nothing to type fits without scrolling.

## Safety and privacy

- The page sends nothing: the user downloads and uploads. The export's output passes the same checker as the CI.
- Untrusted input everywhere: a contributed FITS, JPEG or manifest in the CI, and the index and every fetched file on
  the page. The parsers are bounds-checked (`fits.js` already is). The index's texts are escaped (`bench.js`'s rule),
  and URLs must have the raw prefix.
- No site value leaves the browser: an allow-list, the rounded latitude, the date, the band, the JPEG without its
  metadata, and a neutral name.
- No move and no Motus change; Iris only writes more complete cards (t00).

## Tests

- **`tools/tests/test_pages_contrib.py`** (node, the house pattern), on synthetic FITS and JPEG built in the test.
  Real m18 stacks come only after the sky night. It covers: the allow-list drop (`SITELAT`, `SITELONG`, `SKYALT`,
  `COMMENT optics:`, `HISTORY`, `OBSGEO-B`, a site value inside `OBJECT`); `DATE-OBS` to the date; the latitude band
  (41.3 -> 40, -2.4 -> 0, 87.6 -> 90); data bytes unchanged; JPEG APP1/APP13/COM removed and scan data unchanged; each
  required value missing and out of range (prime with `EYEPFL` 0, finder without `APTDIA`, `notemp`, `floor`,
  no `SKYMAG`, a `DATE-OBS` with a time); the `FOCALLEN` consistency; a SHA mismatch; extra manifest keys; the note patterns; the name.
- **Index:** `loadIndex` on the new shape, on an over-cap body, on a bad URL, and on an entry failing `clean()`. A
  bench entry matches only the same version. The zenith fields come from the band middle.
- **Image repo:** `tools/validate.mjs` against fixture PR folders (one good, one per refusal). `build_index.mjs` reuses
  an unchanged SHA.
- **Page check** (Playwright, 375x812, a local index fixture): Share on a synthetic stack, the gallery list, chips, Open.

## Docs

- In the image repo: README, CONTRIBUTING (steps with the compare page, the table above in words, the CLA, the
  refusals), ATTRIBUTION.md.
- Wiki: `Compare-Images.md` gets Gallery and Share sections, with screenshots at 375x812. `Contributing.md` gets one
  line pointing to the image repo. `Images-and-Sessions.md` replaces "a future image database" with the link. Five
  languages in `pages/lang/*.js`, where Turkish says "kundak" and "mag".
- CHANGELOG. BACKLOG m26 is rewritten to this design (drop the e-mail, CC BY 4.0 and the 2 d estimate). CLAUDE.md gets
  a decision line and the 2026-12-19 compare line is amended. The `labels.js` header changes too.

## Order and estimate

After m21 merges. t01 `contrib.js` ∥ t02 the repo files (after the user's OK) → t03 the repo CI ∥ t04 Share → t05
Gallery and pool → t06 docs → review. **About 4.5 h elapsed** of agent work, plus ~1 h gate and release. User steps are
listed separately in `plan.md`.

**Against m21/m22:** m21 changes `pages/measure.js`, `record.js` and `compare.worker.js`. m22 changes `pages/reach.js`
and `pages/lang/tr.js`. m26 changes `record.js`/`bench.js` (index shape, bench version and zenith use in matching),
`compare.*`, `sw.js` and `lang/*`. It starts after m21, so it rebases only on lang files.

## Rulings (for the user to check)

1. One schema and checker (`pages/contrib.js`), run by the page and by the image repo's CI from a pinned openastrocam commit.
2. FITS cards on an allow-list; `COMMENT` and `HISTORY` dropped; data unchanged.
3. JPEG: APPn (except JFIF) and COM removed, no re-encode.
4. Date only (user), the 10° altitude band kept, `SKYALT` dropped; zenith correction in the CI from the band middle.
5. The export reads `SITELAT` once to round it; the exact value is never shown or kept.
6. Measures always recomputed by the CI (`measureFile`); submitted numbers are never used.
7. CLA acceptance in the repo's own CI (manifest + PR author), not a bot (the Lite action is archived).
8. `validate.yml` on `pull_request_target`, with the PR's files as data only; the owner merges each PR by hand.
9. Index on the image repo's Pages (same origin), images from raw URLs pinned to a commit; caps 4 MB, shard later.
10. A flat `images/` folder, three files a contribution with a neutral unique name.
11. Finder images carry their preset's aperture; prime focus writes 0 for eyepiece and lens; `notemp`, `floor` and a
    missing `SKYMAG` are accepted (user).
12. Standard tests compare only within one bench version, and never with ordinary images.

## Settled (user, 2026-12-22)

- The CLA acceptance is recorded by the repo's own CI check, not by the hosted CLA Assistant.
- Plain git to start with; the next step (LFS, release assets) is decided near 800 MB.

## Private first (user, 2026-12-21), and what it blocks

- `raw.githubusercontent.com` serves a private repo's files only with a token, and the page has none: no Gallery and no
  Open while the repo is private.
- GitHub Pages and rulesets on a private repo need a paid plan; the account's plan was not readable with the current
  token.
- An outsider cannot fork or open a PR on a private repo, so the fork checks of t07 need a public repo too.
- What works while private: the files of t02, the checker and index scripts with their fixtures (t03, run in Actions),
  Share (t04), and the Gallery against a local index fixture (t05). So t07 waits for the repo to go public.
- **The user says when it goes public** (user, 2026-12-22); nobody changes the visibility before that. The empty
  private repo was created on 2026-12-22.

## Left to the builder

- The sheet and list layouts, the chip order and the thumbnail size (`loading=lazy`, no CORS needed for `<img>`).
- The JPEG pairing rule's details, and the error words.
- The index build's cache details and its job summary.

## Legal texts (user, 2026-12-22: no lawyer available, settle it)

Settled from the primary texts (GitHub terms D.3-D.8, CC BY-NC 4.0, GDPR art. 7 and 17, the KVKK pages); not legal advice.
- The CLA stays beside CC BY-NC 4.0 (GitHub terms D.6 allow it), in plain words, with a no-warranty and a liability point.
- Acceptance: the box in the Share sheet, recorded in the manifest, plus the pull request from the same GitHub account.
- No real name is needed: the credit can be a pen name. A name or photo is removed on request, without a reason, answered
  within 30 days; the history is rewritten only for private content. CC BY-NC itself cannot be taken back (its 2(a)(1)).
- PRIVACY.md is a page of its own, apart from the consent. Private requests come through GitHub's private vulnerability
  reporting, so no e-mail address is published.

## User rulings, 2026-12-20 (folded into the text above)

1. A stack without `SKYMAG` (no master dark, too few stars) is accepted as "SQM not measured": it joins setup and
   exposure comparisons and drops out of SQM filters.
2. Iris writes every required value it can (new task t00, Iris and phone page, before t01):
   - prime focus writes `EYEPFL = 0` and `CAMLENS = 0` ("none"), so the checker sees prime focus, not a missing card;
   - the finder preset gets an aperture field, asked at setup like the camera lens, and Iris writes `APTDIA` for it;
   - a session with no target writes `OBJECT = 'FIELD'` (the solved centre is already in `OBJCTRA`/`OBJCTDEC`); the
     share form may still ask for a name.
   The checker rules in the table above follow: `EYEPFL`/`CAMLENS` 0 at prime, `APTDIA` required at the finder too.
3. Location `Off` writes no latitude at all (option B); the share form asks for the 5° band. Off keeps its meaning.
4. `notemp` is accepted as "temperature: none"; it drops out of temperature filters.
5. The gallery copy keeps the capture **date only** (`DATE-OBS` as `YYYY-MM-DD`, no time), and keeps the 10° altitude
   band (`SKYALTB`) for the zenith correction; `SKYALT` is dropped. Without a time the longitude cannot be worked out,
   however many files one contributor shares. Moon and twilight stay as `SKYFLAG`. The checker refuses a `DATE-OBS`
   with a time. Files on the card and on the user's device are never changed; only the shared copy is.
