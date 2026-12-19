# m18-sky-meter Implementation Plan

> **For agentic workers:** subagent-driven (feature-workflow). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** the Link measures the sky brightness (SQM) at each light session's end and writes it, with the optics as
separate values, into the stack FITS, the stack JPEG's EXIF and the session text.

**Architecture:** a new host-tested `core/Photometry` (forced aperture photometry at solved catalog positions, zero
point fit, sky per star); `core/Fits` gains a header-size helper so light stacks and frames carry two header blocks;
`hw/Session` measures the last light frame before the stack and passes the result into the one write pass.

**Tech stack:** C++17 (ESP-IDF + Arduino), PlatformIO native tests (`firmware/link/test/test_core`), plain JS phone page.

**Spec:** `plans/archive/m18-sky-meter/design.md` (approved 2026-12-19). Estimate: ~2 days of work, ~1-1.5 days elapsed.

## Global Constraints

- Branch `feature/m18-sky-meter` off `dev`, worktree `.claude/worktrees/m18-sky-meter`; never on the m03/m08/m15 chain.
- Key names exactly as the design: `SKYMAG SKYZP SKYNSTAR SKYRMS SKYALT SKYALTB SKYFLAG SKYERR SKYMETH` (`oafe-sky 1`),
  `TELFOCAL EYEPFL EYEPAFOV BARLOW CAMLENS CAMPOS`; `FOCALLEN`, `INSTRUME` kept.
- Light stacks and frames: two-block headers; masters and dark runs stay one block; every reader through one helper.
- `SKYALT` (whole degrees) only with location mode `exact`; else (`lat` too) only `SKYALTB` (10-degree band, lower edge).
- A failed measurement never fails or delays a session beyond the measurement; `SKYERR` says why.
- No master dark: no `SKYMAG` (`SKYERR = nodark`), the zero point still written. `floor` flag when the sky is under
  3x its uncertainty (annulus scatter + 0.1 ADU dark allowance).
- Never add Tycho-2 data to the repo; tests use synthetic catalogs and frames.
- Phone text: every new key in all five `app/lang/*.js` (`tools/check_app_text.py`).
- Firmware style: `firmware/link/CLAUDE.md`; new code in `core/` is host-testable (no Arduino headers).
- No review between tasks (user 2026-12-19): one final review of the branch, then one fix round.

## Review Focus

1. A frame whose header is one block next to frames with two (old session re-stacked): every reader finds the data
   (t01 test `test_mixed_header_blocks`).
2. A session with no master dark, or a clouded last frame: the stack and its files come out as before, with `SKYERR`
   (t03 test `test_sky_failure_never_fails_stack`).
3. Location mode `off`: no `SKYALT`, only `SKYALTB`; no site value anywhere in the new cards (t01 + t03 tests).
4. A field where every finder star is saturated: photometry still finds the unsaturated catalog stars (t02 test
   `test_forced_at_catalog_positions`).
5. The EXIF UserComment with every new key fits its buffer and stays parseable by m16's `pages/exif.js` (t01 test).

---

### t01 Two-block headers and optics cards (opus/high)

**Files:** `src/core/Fits.{hpp,cpp}`, every one-block reader named in the design (`hw/Session.cpp`, `core/SdCheck.cpp`,
`hw/Files.cpp`, `hw/Darks.cpp`, BayerFix readers), `src/core/Exif.*`/`hw/Exif.cpp` (UserComment size), `core/Optics`
(card values), `app/optics.js` + `app/lang/*.js` (camera-lens prompt), tests in `test/test_core/`.

**Interfaces (produces):**
- `size_t fitsHeaderBytes(const char *hdr, size_t n)`: bytes of the header (multiple of 2880) when `END` is found in
  `hdr[0..n)`, else 0.
- `FitsHeader` gains the optics and sky fields (optional: absent when unset) and writes two blocks when any are set.
- `struct SkyCards { bool has; float sqm, zp, rms; int nStars; int alt; int altBand; char flags[32]; char err[12]; }`
  in `core/Fits.hpp`, written by `fitsHeader` (t03 fills it).
- `void opticsCards(const OpticsPreset&, OpticsCards &out)` giving `TELFOCAL EYEPFL EYEPAFOV BARLOW CAMLENS CAMPOS`.

- [ ] Failing tests: `test_header_two_blocks`, `test_mixed_header_blocks` (one-block and two-block frames through
  every reader), `test_optics_cards` (prime / eyepiece / finder / afocal presets), `test_exif_all_keys` (UserComment
  with every key, then parsed back).
- [ ] Implement; frames and stacks write the optics cards; `wholeFits` takes any whole number of blocks.
- [ ] Phone: afocal preset with no camera lens -> the optics setup asks for it (five languages).
- [ ] `pio test -e native` for test_core passes; build `esp32s3` links. Commit `feat(link): two-block FITS headers, optics as separate cards`.

### t02 `core/Photometry` (opus/high, parallel with t01: no shared files)

**Files:** `src/core/Photometry.{hpp,cpp}` (new), `src/core/SunMoon.{hpp,cpp}` (new, low-precision series),
`test/test_core/test_photometry.cpp`.

**Interfaces (produces):**
- `struct PhotStar { float x, y; float vt, bv; };` (image px in the luminance frame, catalog VT and BT-VT, bv NaN if
  unknown)
- `struct PhotIn { const float *lum; int w, h; float expS; float gain; float arcsecPerPx; bool darkSubtracted;
  float biasAdu; const PhotStar *stars; int nStars; double jd; double latDeg, lonDeg; bool hasSite; double altDeg; }`
- `struct PhotResult { bool ok; float sqm, zp, colourTerm, rms; int nStars; bool floor; uint8_t flags; char reason[12]; }`
  with flag bits `kSkyMoon`, `kSkyTwilight`, `kSkyFloor`, `kSkyNoDark`.
- `PhotResult photMeasure(const PhotIn &in);` — pure, allocates nothing beyond a fixed stack budget.
- `double sunAltDeg(double jd, double lat, double lon); double moonAltDeg(...)`.

- [ ] Failing tests on synthetic frames (Moffat stars of known VT and colour, known sky, Poisson noise, 8-bit
  quantisation): `test_zp_and_sqm_within_005`, `test_forced_at_catalog_positions`, `test_fewstars`,
  `test_saturated_and_edge_dropped`, `test_no_dark_no_sqm`, `test_floor_dark_site`, `test_colour_term_fixed_unless_spread`,
  `test_sun_moon_alt_known_dates`.
- [ ] Implement per the design's Photometry section. `shortcut:` comment on the fixed colour term.
- [ ] Tests pass. Commit `feat(link): sky photometry core`.

### t03 Session end (A) (opus/high, after t01 and t02)

**Files:** `src/core/Solve.{hpp,cpp}` (bounded matched pairs list: image x/y + catalog index; `kMaxPhotPairs`),
`src/hw/Solve.cpp`, `src/hw/Session.cpp` (measure before the stack, fall back up to three frames, `sky:` line, re-stack
copy, session-start recheck of `solve::busy()`), tests.

**Interfaces:** consumes `photMeasure`, `SkyCards`, `fitsHeaderBytes`; produces the `sky:` session-text line
`sky: [sqm=<v>] [zp=<v>] [n=<k>] [rms=<v>] [alt=<whole deg>] [altb=<band edge>] flags=<list> [err=<reason>] meth=oafe-sky 1`
(as built: the error form keeps `flags=` and `meth=`; `alt=` only with location `exact`).

- [ ] Failing tests: `test_sky_line_roundtrip`, `test_restack_copies_sky`, `test_sky_failure_never_fails_stack`,
  `test_alt_band_by_location_mode`, `test_pairs_bounded`.
- [ ] Implement; the measurement runs before the stack, never on dark runs.
- [ ] Native tests pass; `esp32s3` builds. Commit `feat(link): sky brightness at each session's end`.

### t04 Phone, Pages, docs (sonnet/high, after t03)

**Files:** `app/` session list value (`SQM 20.4 mag/arcsec²`, flags in words), `app/lang/*.js`, the Link page's link to
`pages/calc.html?sky=<sqm>`, `pages/calc.js` (fills the sky, marks it measured), `pages/lang/*.js`, `docs/wiki/`
(Camera and sky pages; key list for m16/m26), `CHANGELOG.md` (incl. the downgrade note), `BACKLOG.md` ticks.

- [ ] Tests: `tools/tests/test_pages_*` for calc `?sky=`; `check_app_text.py`.
- [ ] Wiki shots via `tools/wiki_shots/run.sh` for the changed phone screen.
- [ ] Commit `feat: sky brightness on the phone and the calculator; docs`.

### After t04

Final review (opus/high) of the whole branch, one fix round, gate (`bash tools/gate.sh`), docs pass, squash to `dev`,
beta tag and release per `docs/releasing.md`. t06 (the sky night) waits for the user's go to flash.
