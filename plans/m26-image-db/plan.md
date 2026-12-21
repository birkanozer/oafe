# m26 image database: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** contributions to the public repo `birkanozer/openastrocam-images` come by GitHub PR. Each is a stack FITS, its JPEG
and a manifest, exported from the compare page with no site data, checked by one shared checker in the page and in the
repo's CI. The compare page's Gallery browses them by rig, shows the attribution line and opens them in the viewer.
m17's benchmark views use them.

**Architecture:** `pages/contrib.js` (pure: rules table, FITS allow-list rewrite, JPEG strip, manifest, name,
`checkContribution`, attribution line) is used by the compare page's Share sheet and, from a pinned openastrocam commit, by the
image repo's `validate.yml` (`pull_request_target`, PR files as data) and `index.yml` (on merge: measures with
`measureFile`, writes `index.json` to the image repo's Pages). The page fetches `birkanozer.github.io/openastrocam-images/
index.json` (same origin) and the files from `raw.githubusercontent.com` (CORS `*`).

**Tech Stack:** Pages ES modules (`pages/`), node-driven Python unittests (`tools/tests`), GitHub Actions in the image
repo (node, no secrets), five `pages/lang/*.js`.

**Spec:** `plans/m26-image-db/design.md` (Rulings 1-12, the user rulings and the open questions; approval pending).

Branch `feature/m26-image-db` off `dev` **after m28 merges** (names, card keys; m21's `measureFile` and
`toZenith` are already in), worktree `.claude/worktrees/m26-image-db`. One commit per task in this repo; the image repo gets its own
commits on its `main` (first commit) and then by PR like any contributor.

- Sizes: S ≈ 1 h, M ≈ 1.5-2 h, L ≈ 2-3 h of agent work. Elapsed: t01 ∥ t02 ~1.2 h; t03 ∥ t04 ~1.2 h; t05 ~1.2 h;
  t06 ~0.3 h; review and one fix round ~0.5 h. **About 4.5 h elapsed, plus ~1 h gate and release.** User steps (below)
  are not counted.
- Order: U1 → t00 → (t01 ∥ t02) → (t03 ∥ t04) → t05 → t06 → review → gate, squash to `dev`, beta tag and release → t07.
  - t03 pins `OAC_REF` to t01's commit on the feature branch; after the squash to `dev` it re-pins to the `dev`
    commit (one PR in the image repo).
- Single owners: `pages/compare.js`, `compare.html`, `pages/lang/*.js`: t04, then t05. `pages/record.js`,
  `pages/bench.js`, `pages/sw.js`: t05 only. `CHANGELOG.md`, `CLAUDE.md`, `docs/wiki/*`, BACKLOG, `labels.js` header:
  t06 only. The image repo: t02, then t03.

## Steps that need the user

- **U1 (before t01):** the OK to create the repo `birkanozer/openastrocam-images`, private at first (`gh repo create --private`),
  and the answers to the design's open questions.
- **U2 (after t02, before the first outside PR):** a lawyer reads `CLA.md`, `ATTRIBUTION.md`, the credit-name text,
  the acceptance mechanism (manifest + PR author) and the takedown rule.
  Until then the README says "not open for contributions yet" and only the owner's seed PR is merged.
- **U3 (t03):** turn on Pages (Settings › Pages › Source: GitHub Actions) and the `main` ruleset (PRs only, the
  `validate` check required, no force push). The user gave the OK for both with `gh api`
  (2026-12-20). On a private repo both need a paid plan: without one, do them when the repo goes public.
- **U4 (t07):** the repo goes public (design, "Private first"), then the seed contribution (a real stack after the sky night, or a marked synthetic one, deleted later), one
  PR from a second, non-collaborator GitHub account (the web-upload fork, `pull_request_target` on a fork, the author
  check: the owner's own PR bypasses all three), and merging every PR after looking at its JPEG.

## Global Constraints

- Read `CLAUDE.md` first. No Motus change; Iris changes only in t00. No personal details in either repo beyond the GitHub owner name: test
  fixtures use neutral credits (`Test Contributor`) and a made-up login (`example-user`).
- No images, records or index in this repo or a release (non-commercial data rule). `pages/bench/index.json` is
  deleted; fixtures for tests are synthetic and built in the test.
- Everything a contributor sends is untrusted: bounds-checked parsers, escaped text, URLs with the raw prefix only.
- The page never uploads; it downloads three files. The exact latitude is read once in `contrib.js` to round it and never
  shown, stored or passed on.
- The image repo's workflows run no code from a PR, hold no secrets, and pin every action and `OAC_REF` by SHA.
- Text keys in all five `pages/lang/*.js`. Turkish: "kundak" for mount, "mag" for magnitude.
- Every new view is judged on one 375x812 screen.
- Never modify `.venv`.

## Review Focus

1. No site value survives the export: `SITELAT`, `SITELONG`, `SKYALT`, `OBSGEO-*`, a site string inside `OBJECT` or a
   `COMMENT`, EXIF GPS, UserComment, ImageDescription, XMP, the card's file name, a time in `DATE-OBS`. Test in t01.
2. The FITS data bytes and the JPEG scan data are unchanged by the export. Test in t01.
3. A fork PR cannot change what checks it: `pull_request_target`, base scripts, PR files fetched as data, no secret, a
   PR touching anything but three new `images/` files refused, the PR author taken from the event. Review in t03.
4. The CI never trusts submitted numbers: measures, the zenith fields and the record come from the FITS. Test in t03.
5. The index on the page: over 4 MB refused, a URL outside the raw prefix refused, an entry failing `clean()` dropped,
   every text escaped. Test in t05.
6. A standard test entry matches only the same bench version. Test in t05.

---

### t00 Iris writes every required value (S, sonnet/high; first)

**Files:** `core/Fits`, `core/Exif`, `core/Optics`, the finder preset in the phone page's optics form (five languages),
their tests; `pages/labels.js` / `record.js` where they read the cards.

- [ ] Prime focus writes `EYEPFL = 0` and `CAMLENS = 0`, and every reader (Pages, phone page) treats 0 as "none".
- [ ] The finder preset gets an aperture field, asked at setup like the camera lens; written as `APTDIA`.
- [ ] A session with no target writes `OBJECT = 'FIELD'`; readers keep treating it as "no target" (no gallery match by name).
- [ ] Location `Off` still writes no latitude (a test pins it). Focused tests pass; both images build.

### t01 `pages/contrib.js` and its tests (M, opus/high; parallel with t02)

**Files:** create `pages/contrib.js`, create `tools/tests/test_pages_contrib.py`.

**Produces (contract; t03, t04 build on it):**
- `RULES`: one table of `{ key, where: "card" | "manifest", need: "always" | (cards) => bool, check }` with the design's
  required, optional and forbidden rows. `ALLOW`: the card allow-list. `CLA_VERSION = "1"`,
  `MIN_LINK` = the first release with t00, `RAW = "https://raw.githubusercontent.com/birkanozer/openastrocam-images/"`.
- `latBandOf(lat)` = `round(lat / 5) * 5` (the same as `record.js`).
- `exportFits(buf, { typed }) -> { buf, cards }`: allow-list rewrite, `DATE-OBS` to the date, `SKYALT` -> `SKYALTB`
  when only `SKYALT` exists, the typed `OBJECT`, data copied unchanged. `latFrom(buf)` -> the band or null (the
  only `SITELAT` read).
- `stripJpeg(buf) -> buf`: keeps SOI, APP0, DQT, SOFn, DHT, DRI, SOS and the scan; drops APP1-15 and COM; refuses a
  malformed stream.
- `nameOf(cards, login, sha) -> string`, `manifestOf(...)`, `async sha256(buf)` (WebCrypto; node 20 has it).
- `checkContribution({ fits, jpg, json }, { author }) -> { ok, errors: [{ key, code }] }` (the codes the page and the CI
  translate or print).
- `attribution(credit, modified = false)` -> the ready line.

- [ ] Step 1: failing tests (Review Focus 1 and 2, every row of the table missing and out of range, the consistency
  rules, the name, the note patterns, a manifest with an extra key, an author mismatch); synthetic FITS (two-block
  header with every Iris card, `COMMENT optics:`, `HISTORY`) and JPEG (APP0, APP1 with a GPS IFD, COM, a tiny scan)
  built in the test.
- [ ] Step 2: implement; rows per the design's table.
- [ ] `test_pages_contrib.py` and the existing `tools/tests` pass; commit `feat(pages): contribution export and checker`.

### t02 The image repo's files (S, sonnet/medium; after U1, parallel with t01)

**Files (in `openastrocam-images`):** `README.md`, `LICENSE` (the official CC BY-NC 4.0 legal code, fetched from
creativecommons.org unchanged, for `images/`), `LICENSE-CODE` (GPL-3.0-or-later, for `tools/` and the workflows), `ATTRIBUTION.md`, `CONTRIBUTING.md`, `CLA.md` (`Version: 1`; the grant of user ruling
5, the "my own photo, no person or private place" statement, the credit-name note; marked "draft, lawyer check
pending"), `.github/pull_request_template.md`, `images/.gitkeep`.

- [ ] Create the repo only after U1's OK; write the files; README says "not open for contributions yet" until U2.
- [ ] Commit to `main` (the only direct commit; everything later by PR).

### t03 The image repo's CI (M, opus/high; after t01 and t02, parallel with t04)

**Files (in `openastrocam-images`):** `.github/workflows/validate.yml`, `.github/workflows/index.yml`, `tools/validate.mjs`,
`tools/build_index.mjs`, `tools/test/` (fixture folders built by a script from t01's test helpers, a runner).

- [ ] `validate.yml`: `pull_request_target`; checkout base (`persist-credentials: false`); openastrocam `pages/` at `OAC_REF`;
  `git fetch origin pull/<n>/head` into `pr/` as data; `validate.mjs` checks the changed-file list (exactly three new
  `images/<name>.*`), sizes, then `checkContribution` with `author` = `github.event.pull_request.user.login`; errors in
  the job summary. `permissions: contents: read`. Actions pinned by SHA.
- [ ] `index.yml`: push to `main` + `workflow_dispatch`; read the live index; per FITS reuse by SHA, else `parseFits`,
  `measureFile`, `recordOf` with `typed.lat` = the manifest's `latBand`, the zenith fields from the band middle
  (`toZenith`), the bench version; reuse only when the live index's `oac` equals `OAC_REF`, else remeasure all;
  entries sorted newest first; fail over 4 MB; `upload-pages-artifact` + `deploy-pages` with only `index.json`.
- [ ] Fixture runs: one good contribution, one per refusal (an extra file, a modified file, a wrong author, a stale CLA
  version, a site card); `build_index.mjs` twice reuses the unchanged entry, and remeasures it after an `oac` change;
  an entry's `record.cond.latBand` equals its manifest's band.
- [ ] Check on GitHub (writes the result into the design): whether the browser upload can make a subfolder, and the
  folder listing cap.
- [ ] U3 with the user; the workflows land by a PR the owner merges through the ruleset's owner bypass (`validate`
  refuses every non-`images/` PR; no exception in the workflow).

### t04 Compare page: Share (M, opus/high; after t01, parallel with t03)

**Files:** `pages/compare.js`, `pages/compare.html`, `pages/pages.css`, `pages/lang/*.js` (five).

- [ ] The Share button on a FITS panel; the sheet: the checklist from `RULES`, the JPEG pairing (else "Add the JPEG"),
  the typed fields, credit and login (`localStorage` `oac-contrib-credit`, `oac-contrib-login`), the CLA link and
  version, consent, note.
- [ ] Download: bytes from `p.file` or the kept copy; `exportFits`, `stripJpeg`, `manifestOf`, `checkContribution` on the
  output; three downloads; the four upload steps with the link `github.com/birkanozer/openastrocam-images/upload/main/images`.
- [ ] Five languages; Playwright at 375x812 on a synthetic stack (the sheet fits, scrolls, the button stays reachable);
  the downloaded files pass `checkContribution` in node. Commit `feat(pages): share a stack with the image database`.

### t05 Compare page: Gallery and the benchmark pool (M, opus/high; after t04)

**Files:** `pages/compare.js`, `pages/compare.html`, `pages/pages.css`, `pages/bench.js` (`loadIndex` new shape and
caps), `pages/record.js` (the bench version and the zenith fields in `match`), `pages/sw.js` (drop `bench/index.json`,
bump the cache name), delete `pages/bench/index.json`, `pages/lang/*.js`, the existing bench/record tests.

- [ ] `INDEX` = `https://birkanozer.github.io/openastrocam-images/index.json`; `loadIndex` reads the text, refuses over 4 MB,
  checks the format, cleans each `entry.record`, checks both URLs start with `RAW`.
- [ ] Gallery button (works with no image open); the rig from the shown image or m17's rig form; chips with m17's
  tolerances (view 2 rules); the list (lazy thumbnail from the JPEG URL, the line, Copy, Open); Open fetches the FITS
  into `addImage` and switches to Images; the panel label ends with the credit.
- [ ] `match`: a bench record matches only the same bench version; sky and limit use the zenith fields when both have
  them. The Benchmark views take the index records as `pool`.
- [ ] Tests (Review Focus 5, 6); Playwright at 375x812 with a local index fixture (list, chips, Open, Copy). Commit
  `feat(pages): image database gallery`.

### t06 Docs (S, sonnet/medium; after t05)

**Files:** `docs/wiki/Compare-Images.md` (Gallery, Share, screenshots at 375x812), `docs/wiki/Contributing.md` (one
line to the image repo), `docs/wiki/Images-and-Sessions.md` ("a future image database" -> the link), `pages/labels.js`
header (the export's one `SITELAT` read), `CLAUDE.md` (an m26 decision line; the 2026-12-19 compare line amended: the
export rounds the latitude and the page never uploads), `CHANGELOG.md`, BACKLOG m26 rewritten to the design (PR only,
CC BY-NC 4.0, the CLA, this estimate).

- [ ] Edit, commit `docs: image database`.

### After t06

One final review (opus/high) against the Review Focus, one fix round, `bash tools/gate.sh`, squash to `dev`, beta tag
and release (release per milestone). Then re-pin `OAC_REF` in the image repo to the `dev` commit.

### t07 End to end (with the user)

- [ ] U4: the seed contribution through the page's Share, the GitHub upload and the PR; `validate` green; the owner
  merges; `index.yml` deploys; the Gallery on a phone (Safari and Chrome) lists it and opens it.
- [ ] The PR from the non-collaborator account (U4): `validate` runs on the fork PR and passes; the same PR with another
  login in the manifest is refused.
- [ ] A refused PR on purpose (a site card added by hand) shows the error in plain words.
- [ ] After U2 (lawyer): README switches to "open for contributions".