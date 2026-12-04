# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Next

- **Bench test: [`docs/bench-test.md`](docs/bench-test.md)** (nothing since ~v0.4 has run on hardware). First: the
  `:MAZ` sign and unit and the LCD STOP gap during polar moves from idle (Solving, polar and guiding); Update all on
  hardware, the Drive GitHub download field check and the TLS memory check (Link and Drive updates); Own WiFi Auto
  teardown (WiFi). Then by area:
  - [Before you start](docs/bench-test.md#before-you-start): supply, SWD, first flash, debug build, USB console.
  - [Drive board and LCD](docs/bench-test.md#drive-board-and-lcd): driver enables, serial, LCD, supply sense, LTO.
  - [Drive motion](docs/bench-test.md#drive-motion): manual slews, idle (F1), limits, Motors rows, buzz, backlash.
  - [Settings store and upgrades](docs/bench-test.md#settings-store-and-upgrades): old blocks, 0xA7, flash emulation.
  - [Loader and Drive updates](docs/bench-test.md#loader-and-drive-updates): first install, power cuts, BadSig.
  - [Link core and phones](docs/bench-test.md#link-core-and-phones): routes, guards, STOP latency, F3, S3, S7, S5.
  - [WiFi](docs/bench-test.md#wifi): saved hotspots, Own WiFi On, Own WiFi Auto (F4).
  - [Link and Drive updates](docs/bench-test.md#link-and-drive-updates): signed, channels, Update all (S1), TLS memory.
  - [Camera and imaging](docs/bench-test.md#camera-and-imaging): calibration, fit, focus, darks (S6), Files, SD.
  - [Solving, polar and guiding](docs/bench-test.md#solving-polar-and-guiding): solve, polar (S4a), guiding, S2, S8.
  - [First night](docs/bench-test.md#first-night) and the [v0.19 open points](docs/bench-test.md#open-points-of-the-v019-final-review).
- **Drive update download from GitHub fails on some networks (field 2026-12-03, v0.18.0-beta.1).** The signature
  download (redirect host) failed with `net` on `home-wifi`; v0.19 logs every hop and retries once after 2 s;
  the Link's own install goes through the same `open()`. Field check and log format in bench-test.md. Decide from the
  `log`: (a) `status 200` on the second try: the retry fixed it; (b) both tries fail on
  the redirect host at ~15000 ms: raise `kGhTimeoutMs` for the redirect hop, or the network blocks the host (then only
  the phone upload works: say so in the error text); (c) errno 0 / esp 0x8001-class at once: DNS for that host fails
  there. Workaround: upload the `.bin` + `.sig` from the phone. Delete once (a) or the text of (b)/(c) is settled.
- **Boot: Link first, then the clock (bench 2026-12-04).** At power-up the Drive LCD tries to reach the Link first
  (a short "Connecting to Link" step after the splash) and sets Own WiFi to Auto (decide: make Auto the default, or set
  it at every boot). Once the Link is online, the date and time come at once from SNTP or from a connected phone, and the
  LCD skips the manual date/time step. With no Link answering, keep today's flow. Today the Link pushes the SNTP time
  only if the Drive clock was never set since its boot, once per Link boot, and the UTC offset stays 0 on a fresh board
  until a phone connects (Easy start follow-ups). Drive <-> Link parity: both sides in one change.
- **Driver check results over LX200 (bench 2026-12-04).** Settings > Drivers results are shown only on the LCD
  (`core::DriverCheck`, read by `UiMountAdapter`). Add an `:X` read (per axis: result, A %, B %, n, GSTAT) so the phone
  and a PC can read them, and show them on the phone page, with a Link API path (JSON) so Claude can read them from
  the PC during bench tests. Drive <-> Link parity. Bench step queued in bench-test.md, Drive motion. AZ/ALT coil
  resistance and pairs (incl. the re-crimped JST plugs) were checked by continuity before 2026-12-04: OK.
- **Drivers page text (bench 2026-12-04).** The check forces spreadCycle at 50 full steps/s
  (`Mount::setTestChopper`), so AZ and ALT are much louder during the check than in normal (stealthChop) use. That is
  expected, not a fault: say so on the wiki Drivers section (and maybe in the LCD footer).
- **LCD Adjust options and runtime home (bench 2026-12-04).**
  - Remove **Sync on target** from Adjust options. Point > SYNC and the phone's sync stay.
  - Show **Go home** only once home has been set since boot. It exists today and is always shown.
  - Home is runtime only: RA/DEC/AZ/ALT home is no longer kept across power cycles (today AZ and ALT keep it, check RA/DEC
    too). At every power-up, remind the user to set home, the same way as the date/time reminder (a "Set home first"
    tag or prompt on the rows that need it).
  - Setup locks (decided 2026-12-04): target selection (Point GO, phone/Stellarium GoTo `:MS`), tracking (Track here,
    `:MT1`) and syncing (Point SYNC, `:CM`, Solve & Sync) stay locked until the date/time, the site location (phone GPS
    or typed) and home are all set since boot. Today Point and Track here wait only for the date and time.
    - The LCD tags the locked rows with what is missing; LX200 refusals get a reply the phone can explain.
    - The Drive may need a "site set since boot" flag (the site may be stored today).
    - Check the knock-on effects: Start track at power-on (it can no longer start before setup), Park, Set home from
      solve (`:XHC`/`:XHS`, needs tracking), guiding, the polar loop and the RA limits (counted from home).
    - Drive <-> Link parity: the phone page shows the same locks.
  - Main menu: a fifth row after Adjust (Track here / Point / Adjust / Go home / Settings; one row is free today).
    It reads **Set home** until home is set since boot and opens the Adjust axis screen (jog to the marks first). After
    that it reads **Go home**. No clock lock (Adjust works without the clock). Locked while something moves, like the
    other motion rows. Check that five rows draw without scrolling in every menu state (Moving too).
  - Power-up reminder: a `SET HOME` status bar like `SET DATE & TIME`. Clicking it opens Adjust.
  - Main menu gets a **Back** row ("Main screen") that returns to the status dashboard (hold does that today, but
    nothing shows it). With Go home it is six rows: the menu scrolls, or Back goes at the top. Check every menu state.
  - Screen saver: any turn or click wakes it to the status dashboard, not the menu (bench 2026-12-04: it opens the
    menu today; the guide says the first input "only wakes it").
  - Names (decided 2026-12-04): **Home** means only the mount's physical home position (Set home, Go home,
    `SET HOME`, "home position" in prose). The first screen is **Status** on both sides: the LCD status screen (the
    menu's Back row reads "Status") and the phone's Status tab. Never call a screen "home". The phone's "Home screen
    icon" card (`home`, `homeIos`, `homeAndroid`) becomes "Phone icon" / "Add to phone" so the word stays free. Apply in
    every `app/lang/*.js`, every LCD `lang/*.hpp` and the wiki.
  - "Home set" is per axis (decided 2026-12-04): each axis has its own flag, set by its Set <axis> home. **Set home
    all** stays and sets every axis at once. The menu reads Go home once every fitted axis has its flag: RA, DEC, AZ,
    ALT, plus Focus while the Link is connected (focus runs on the Link, `FOCUS_ON_BRIDGE`). With no Link, Focus does
    not count and disappears from the LCD (Adjust strip, Set home rows, and wherever else it shows). Go home waits
    until every counted axis has its home set (decided 2026-12-04): before that nothing moves, and the phone's Go home
    and the LX200 home command refuse too (with a reply the phone can explain).
  - Adjust screen: Options is invisible until you click past the last axis (an empty OPTIONS page). New design:
    - The strip ends with an options cell: `RA DEC AZ ALT FOCUS ≡`. Click order is unchanged (axes, then ≡).
    - The footer follows the cell: `click:axis hold:menu` on an axis, `click:open hold:menu` on ≡.
    - The OPTIONS stop is no longer empty: it keeps the strip with ≡ inverted and lists what is inside (Step size,
      Set home, Go home) as plain text.
    - Hold stays back everywhere.
    - Fit: the strip uses 8 px gaps and is 124 of 128 px with all five axes (`renderAdjust`). Use 4 px gaps (about
      118 px with ≡), or `FOC` as a fallback. Check the axis names of all five languages. ≡ is drawn as three short
      lines if F6x10 has no such glyph (it also needs no translation). The new footer must fit in every `lang/*.hpp`.
    ```
    ADJUST              RA     ADJUST         OPTIONS
    Pos 1234                   Step size
    Step 1000 = 1.13°          Set home
    [RA] DEC AZ ALT FOCUS ≡    Go home
    click:axis hold:menu       RA DEC AZ ALT FOCUS [≡]
                               click:open hold:menu
    ```
  - Drive <-> Link parity: the phone page's home state and Go home follow the same rule; `:XU#` or `:XC` may need a
    "home set" flag. Update the wiki LCD guide, re-render the screens (menu, adjust, options stop, status) and update
    `test_ui_flows`.
- **Phone Adjust page redesign (bench 2026-12-04, mock in the session of that date).** One Adjust page with sub-tabs
  **Step** (exact moves), **Hold** (press to move) and **Auto** (camera tools). Align merges into it as the Auto tab
  (approved 2026-12-04).
  - Step tab:
    - Axis row and angle step sizes, six per axis. **The same lists on the LCD Adjust page and the phone** (decided
      2026-12-04): the Drive's `:XCA` lists become angles, six sizes, and the LCD's Step row follows.
      - RA/DEC: 5″ 30″ 2′ 10′ 1° 10°.
      - AZ/ALT: 1″ 10″ 1′ 10′ 1° 2°.
      - Focus: 0.1 0.5 1 2 5 mm.
    - Fine steps: at slew microsteps RA has 881 steps/° and DEC 2000 (from `:XCA`, 2026-12-04), so 5″ would be 1.2 / 2.8
      steps. RA/DEC sizes up to 2′ run at the tracking/guide microstepping (RA 256: ~28,200 steps/°, 5″ = 39; DEC 256:
      32,000 steps/°, 5″ = 44). That needs a Drive move-by-angle command (or an `:MX` fine flag) that picks the
      microstepping itself. Gear backlash still takes up the first steps after a reversal (Backlash rows).
    - −/+ buttons, position from home, the speed bar, **Set home for <axis>**, **Set home for all**, **Go home**.
    - With Focus selected, keep the position, target and zero rows.
  - Hold tab (phone only; the LCD keeps step moves only, as decided 2026-11-28): one screen for every axis, one
    button held at a time (the page has one held-run slot).
    - One combined, symmetric 3x3 pad (chosen 2026-12-04):
      - Nine equal squares, labels only (axis name above a large + or −), one style for every axis. No arrow icons,
        no dashed/solid split.
      - Layout: ALT + | DEC + | AZ + on top; RA − | centre | RA + in the middle; ALT − | DEC − | AZ − at the bottom.
      - The centre square shows the held move and the speed ("RA + / Centre"), and the held button fills solid.
      - Sign meaning (to confirm on the bench): DEC + toward the pole (today's N); RA + the direction RA increases
        (east, today's E); ALT + raises the polar axis; AZ + turns it east. The same signs on the LCD Adjust page and in
        the help texts.
      - Locked or unfitted axes are greyed in place (the layout never shifts).
      - Easy start's pad (`esPad`) goes; it uses this one.
    - Speed as a 4-segment bar (Guide / Centre / Find / Max), shared with the Step tab (chosen 2026-12-04).
    - A readout row under the pad: RA, DEC, ALT, AZ offset from home (chosen 2026-12-04).
    - Focus below it in one horizontal row: In − · position in mm · Out +.
    - **Go home**, **Set home for all**.
  - One speed shared by both tabs (the same value on each).
  - Automatic workflow (the user's, 2026-12-04). Adjust sub-tabs become **Step · Hold · Align** (no separate Solve tab):
    1. Set the rig up roughly at the physical home (Step/Hold), then **Set home for all**.
    2. **Align** tab, fully automatic, one button (mock 2026-12-04):
       - A readiness row: clock, site, home, stars (`stars.bin`), camera. The button stays locked until all are ticked.
       - Optics advice: from the Optics settings (telescope, eyepieces, Barlows), pick the preset whose field and pixel
         scale suit the solver best (about 1° field), and tell the user what to put in the focuser ("12.5 mm eyepiece, no
         Barlow · 0.98° · 1.4″/px"). If no preset fits, say why.
       - Stages, shown as a list with a value each: **autofocus** (alignment/sync only; the Camera page gets its own
         later) -> solve at home -> turn RA, solve again -> polar error -> correct ALT/AZ
         with the motors until under the limit (today's `paAuto` loop: under 3′, at most 5 rounds) -> **set the true
         home** (turn DEC 15-30° off the pole, track, solve, `:XHS`; today's Set home from solve) -> back to home.
       - Any STOP ends it; a failure names its stage.
       - An optional "Test on a bright star" (Vega, Altair, or whatever is up) after it, from today's Easy start.
    3. No Solve tab: a plain solve does not need polar alignment (it reads where the tube points from the stars;
       Sync works without it). Align gets one **Solve and sync here** button under the stages; Point can later offer
       "centre with a solve" after a GoTo. Only **set home from a solve** needs polar alignment first, and the
       automatic flow already does that. Set home from a solve at any part of the sky has these conditions: polar alignment done first (or the
         polar error lands in home); DEC at least ~15° from the pole (RA is undefined there); tracking on; the
         rough home must be good enough to know which side of the pier the tube is on.
       - Today `:XHS` refuses beyond 30° from home and corrections over 5°, and works at northern sites only (`homefar`,
         `homebig`, `homesouth`). Widening to "anywhere" needs the pier side from the step counts and a cone-error
         check (the RA home carries cone error, about 3x the polar error at 20°).
    - Buttons that go away: Measure / Correct ALT / Correct AZ / Again (manual polar), the Easy start card and its pad
      (an optional test step instead), the separate Set home from solve card, `slvRegoto`, and most of Advanced
      (automatic exposure; exposure, gain and search radius stay under one "Camera settings" row).
    - Before the automatic polar alignment moves ALT/AZ on its own: **AZ/ALT software limits** (the item below) and
      the `paAuto` bench test (bench-test.md, Solving, polar and guiding: not yet run under the sky).
    - Camera settings for autofocus and alignment: one closed **Camera and focus settings** row at the bottom of Align
      (exposure, gain, search radius, autofocus range, autofocus step). Exposure, gain and the autofocus range/step
      default to **Auto**: raise the exposure until enough stars show, lower it on saturation; the autofocus range and
      step from the optics (focal ratio). Today these are `slvExp`/`slvGain`/`slvRadius` in Align > Advanced and
      `afRange`/`afStep` under the Focus axis; Easy start uses a fixed 2 s at gain 8.
  - Remove the "Moving: wait or press STOP." line (`adMoving` in `#adLock`, the box under the axis row). Keep
    `adLocked` (it explains disabled buttons). Remove **Sync on target** (`adSyncT`, `adSyncTarget`, `help_adSyncT`).
  - Still open:
    1. **Focus mm (assumed until the user gives the real values).** 28BYJ-48 at 4096 half steps per motor turn, gear
       1:4 (motor turns 4 times per knob turn), drawtube 20 mm per knob turn (assumption), so ~819 half steps per mm.
       All three are Link settings (Optics or a Focus card), not constants.
    2. **Speed on step moves.** The page sends `:RS#` after a jog, so `:MX` probably follows the `:RG/:RC/:RM/:RS` rate
       (check the Drive). AZ/ALT and focus have no rate selection today.
    3. **AZ/ALT hold-to-move (phone).** No continuous AZ/ALT run exists (only `:MAZ`/`:MAL` moves). It needs a Drive
       command, a `ReplyShape` row, `Arbiter::drop` tracking (a client's run ends with it) and the guiding stop.
    4. **Per-axis Set home.** The phone has RA/DEC, AZ/ALT and all today. Per-axis needs Drive commands, and it ties
       to the runtime-home rules (per-axis flags, Focus with the Link).
  - Help texts (2026-12-04, mock of that date): a "?" on Axis, Step size and the pad.
    - Step tab: the sheet follows the selected axis and the −/+ buttons carry its name ("RA −", "RA +").
    - Hold tab: one sheet lists every button.
    - Each row gives the sky meaning and the turn seen from a stated viewpoint, worded like the OAE wiki
      (https://wiki.openastrotech.com/OpenAstroExplorer/Usage, "Verifying direction" and "ALT & AZ Adjustments",
      read 2026-12-04). There: RA target +1 h is CCW and DEC target down is CW, both looking at the axis head on; ALT/AZ
      buttons are "from the telescope's perspective", and RIGHT turns the mount clockwise.
      - RA + (RA increases, east): anticlockwise looking at the RA axis head on (at the RA ring). RA − (west, like
        tracking): clockwise.
      - DEC + (toward the pole): anticlockwise looking at the DEC axis head on (at its home marker). DEC −: clockwise.
      - ALT + : the telescope looks higher (the rear of the mount comes down).
      - AZ + : the telescope looks further right, i.e. the mount turns clockwise seen from above. (Not "the same as
        RA": AZ is a vertical axis, so OAE's own wording is used.)
      - Focus Out + lengthens.
      - Northern sites; southern sites reverse RA (decide what the text says there).
    - The texts say what to do if a motor turns the other way (Settings > Motors > Invert). The LCD Adjust help (if
      any) uses the same words. Bench step in bench-test.md, Drive motion.
  - Every new key in all `app/lang/*.js` and LCD `lang/*.hpp`; help texts; wiki Phone and LCD guides,
    `tools/wiki_shots/run.sh`, `tools/lcd_render/render.sh`.
- **AZ/ALT software limits (bench 2026-12-04).** RA (limit L/R 5 h / 7 h, track limit 6.75 h, ring end) and DEC
  (135° up and down) have software limits counted from home; AZ and ALT have none (`Mount.cpp`). The OAE's AZ/ALT
  can physically move only about ±5° from their home positions (OAE wiki, Usage), so a step move or the polar loop
  can drive into the end. Add
  AZ/ALT limit rows (± from home, default ±5°), refuse moves past them (LCD, `:MAZ`/`:MAL`, the polar
  loop, the new hold run). Note: every limit counts from home, so a wrong home moves every limit with it (another
  reason for the setup lock until home is set). The RA/DEC limit checks are still unverified on the board
  (bench-test.md, Drive motion, Limits).
- **RA/DEC motors run hot (bench 2026-12-04).** Both ran at 707 mA RMS (the 1000 mA peak rating, 100 %), hold 50 %.
  - 2026-12-04, set from the PC over :4030 with the mount idle: RA Hold and DEC Hold 50 -> 30 % (rows `rahold`,
    `dechold`). Hold applies only at standstill: DEC most of the time, RA only when not tracking.
  - Result: the motors cooled down at 30 % (bench 2026-12-04). Make 30 % the default RA/DEC hold (`RA_MOTOR_HOLD_SETTING`,
    `DEC_MOTOR_HOLD_SETTING` and the settings rows' defaults, the wiki Field Reference, bench-test.md Motors rows).
    The run current stays 707 mA unless a long tracking session shows heat again.
- **Finder telescope as a camera optic (idea 2026-12-04).** Put the camera on the telescope's small finder so plate
  solving, the automatic alignment and syncs keep working while the main telescope stays free for visual use.
  - Optics: the finder becomes its own optical train next to the eyepiece presets (aperture, focal length, eyepiece if
    afocal). The solver's scale window and the Align optics advice follow the chosen train. Wide field (several
    degrees at a few ″/px) suits solving and polar alignment well.
  - Finder-to-main offset: the finder never points exactly where the main tube does. A one-time calibration
    (centre a star in the main eyepiece, solve through the finder, store the offset in tube coordinates) is applied
    to every sync and to "set true home". Recheck it if the finder is moved in its bracket.
  - The finder is a fixed device (its eyepiece does not come out): the camera sits afocal behind it, on a custom
    3D-printed mount that also fixes the finder's focus (no autofocus there).
  - Imaging sessions work through the finder too (wide field); the session and its FITS optics cards take the
    finder's optics.
  - Hardware: the 3D-printed finder camera mount, next to `hardware/camera-cap/` (which fits the main eyepiece
    rings).
  - Waiting for the finder's specs from the user (aperture, magnification, field).
- **Turkish word for "mount" (bench 2026-12-04).** `app/lang/tr.js` mixes "montür" (most of its 66 hits) and
  "montaj" (4 hits; wrong, it means assembly). Use **kundak** throughout (the Turkish astronomy term: ekvatoryal
  kundak, alt-az kundak), with the right suffixes (kundağı, kundakta, kundağın). The LCD's `tr.hpp` has neither word:
  check that it says "kundak" wherever the mount is meant. Also the Turkish wiki text, if any.
- **Phone connections.** Run the page-entry loads one after another, or close idle HTTP keep-alive sessions on the Link.
- **Files page.** Self-test coverage of `/api/files` and `/api/sessions`; refuse a re-stack while its session is being
  deleted.
- **Release pipeline (round 10).** (3) GitHub Pages is not enabled (Settings > Pages > Source: GitHub Actions). (4) The
  leak scan's path and e-mail patterns could hit by chance in compressed data (the gzipped app): an exact `ALLOW` entry,
  never a broad one.
- **Round 9 review follow-ups.** (3) SKR Mini E3 V2 over ST-Link connects under reset (NRST wired): untested. (4) A
  pre-0xA7 block (0xA1-0xA5) is migrated at the first boot with the marker cleared first: a power cut in that window
  loses the LCD settings (only users who skip versions); optionally migrate after a few seconds of uptime.
- **Round 10 follow-ups.** (1) The polar RA turn reads the Drive's `raphys` (`:XCL42#`), but the plane track still uses
  the compile-time `OAFE_RA_LIMIT_LEFT_H`/`RIGHT_H` mirrors: read `raliml`/`ralimr` before re-enabling planes. (2) The
  installer could back up and restore the Drive's settings over USB (`:XCL`/`:XCS` on USART1). (3) The Drive LCD has no
  Update channel row (phone only).
- **Link updates follow-ups.** Hardware anti-rollback (IDF secure-version eFuse) only if ever wanted: irreversible,
  decide with the user first. A refusal of a big upload after the 64 KB drain can still reset the socket (the page
  checks `quiet` and the version first; `/update` and other clients do not).

## Later

- **v0.19 follow-ups.**
  - Drive: a STOP counter field in `:XU#` so the Link sees every LCD STOP (today only a tracking mount shows it: Correct
    ALT/AZ and the plain polar RA turn from idle miss it). Drive <-> Link parity: both sides in one change.
  - Update downloads: if the log shows read-phase `net` failures, restart a Drive download whose read broke mid-way from
    the start (reset its `BufSink`); Link image and catalog downloads would need their own restart (`Writer` / `Update`
    slot). Worst case per failed step is now about a minute (two passes + 2 s).
  - Own WiFi Auto: hysteresis for a marginal hotspot if the bench shows bouncing; abort a running scan or try when a
    download/session starts (`idle` gates only the start; a cut is bounded by the ~10 s try); a STOP from a phone on the
    fallback AP can wait up to `kScanChanMs` in a scan.
  - Update all: `allJob`'s failure rules (order of calls on TLS, `Update`, the SD task, the loader session) have no host
    test (no seam). After a failed install that leaves the Drive in its loader, Update all refuses `norobin` (retry: the
    Drive box's "Install from the card"). A custom or loader-less Drive older than the Link keeps the banner although
    Update all refuses it (reason shown). The `older` text reads "not newer than this Link" also when the Drive is
    ahead. A refused banner check (`busy`) leaves `#allMsg` empty. A corrupt-but-signed Link image would surface only as
    `end` after the Drive was updated.
  - Set home from solve: the RA home estimate carries cone error and polar misalignment / sin(pole distance), about 3x
    the polar error at 20 deg: a two-point fit if the sky test shows scatter. Southern sites are refused (upstream's
    `currentRA` +12 h rule and its GoTo flip disagree there). Retired rows stay listed in `:XCL` (ids reserved) so a
    v0.18 Link's diff stays quiet: drop them from the list in a later release.
  - Mount bar: `:XU#` has no guiding-pulse state; parking, parked and fault (4/6/7) do not occur on the Robin E3 (Unpark
    sends `:hU#`, a no-op there).
  - Polar loop and drift: "per night" is per Link boot (a reboot resets the 20' budget); the divergence check looks only
    at the first window after a significant nudge; the drift fit is one window along one direction (minimum norm), not
    a two-axis fit across hour angles; session frames offset by the re-centring pulses may smear.
  - Select sheet: Back / the Android back gesture does not close it (no history entry); no typeahead; a disabled trigger
    (language load) loses keyboard focus; no JS test runner in the repo.
  - Optics (S8, only if it comes up again): unticking the preset in use falls to another eyepiece-alone preset (three
    such presets = three confirms); prefer an eyepiece + Barlow fallback or hint at it. `tools/wiki_shots/serve.py` does
    not model POST /api/optics.
  - Tooling: reinstall the `.venv/Scripts/pio.exe` shim ("uv trampoline failed to canonicalize script path";
    `python.exe -m platformio` works).
  - Align/Camera page: Easy start's Solve & Sync uses a fixed 2 s at gain 8, not Align > Advanced's exposure and gain;
    `gdExpBad` and `gdNoCal` do not say the fields are under Advanced; the autofocus curve's "?" sits on its own line;
    **Use measured** lives only in the closed Align > Advanced card (add a one-line hint on the Solve card); `cam.js`
    starts the live view when Camera opens while an Automatic loop exposes.
  - Dark frames: a run leaves ~1.2 GB of RAW (`OAFE/RAW/S...DARK...`, 120 x 9.8 MB): offer deleting a pair's RAW folder
    once its master exists (never for a stopped or failed pair); no "Stack again" button (only `POST /api/cam/stack`), so a light session made before its dark stays without it ("Later" says so);
    the Later prompt fires only while the Camera page is open and is dropped when another session ends first; `chk` is
    one global slot (two clients can read each other's answer; a check in flight starts the light session without the
    box); darks carry no DATE-OBS; `session::active()` (not `busy()`) is false between pairs, so camera settings can
    change there.
- **Easy start follow-ups.** Meridian side: the cost only avoids bodies within 30 min of the meridian; read the
  firmware's side rule and prefer the side the next target uses. No alignment-star offer on the LCD. No exposure or gain
  controls in Easy start's live view (set them on the Camera page; 1 s shows bright stars). SNTP clock: a fresh board
  keeps UTC offset 0 until a phone connects while idle and not synced (a zone setting if that matters); it sets the
  clock once per Link boot, so a Drive reset with the Link up waits for a phone.
- **Pointing model.** A real two/three-star model (cone, polar error) instead of OAT's single sync offset; the second
  star only checks and re-syncs today. Plate solving makes it cheaper (many solved points).
- **Guiding follow-ups.** Measure backlash past 5 s (a longer first South in the calibration, or a dedicated probe); RA
  rate changes with cos(dec) between calibration and target (calibrate near the target until the Link rescales from the
  mount's DEC); a centre crop or smaller window for faster guide frames; dithering between session frames; a
  "recalibrate" hint when the camera is rotated (from plate solving); `/api/guide` in the on-device self-test.
- Runtime config left out of the Motors rows: microstepping (compile-time throughout the step maths), AZ/ALT steps/deg
  (past the 4-digit `:XCS`), driver slots.
- Telescope: National Geographic (Bresser) 76/700 EQ Newtonian, f/9.2, 1.25" focuser; eyepieces 25, 12.5, 8 mm; 3x
  Barlow. OV5640 afocal behind the 12.5 mm (exit pupil 1.4 mm < ~1.5 mm lens opening: ~f/2.6, ~1 deg field in a
  ~0.9 deg circle, 1.4"/px) or 8 mm (f/4.1, 0.57 deg circle); 25 mm wastes ~70 %; 12.5 mm + 3x for Moon/planets.
  Focus presets "Eyepiece"/"Camera" on the focus motor.
- Imaging and catalog: a deeper catalog (Gaia DR3 to G ~13, same `stars.bin` layout) if Tycho-2 is too thin; a 16-bit
  RGB FITS of the stack (NAXIS3 = 3; the CFA FITS is written today, Siril debayers it); full 2592x1944 and 10-bit are
  not possible with the prebuilt camera driver (packed 10-bit untested); refraction in the polar error. A catalog build
  resumes per source file (a lost link costs at most one 8 MB file; HTTP Range could resume inside one); stacks and
  JPEGs are written in place (temp names plus a rename would let the folder check spot a cut file).
- Sockets: lwIP has 16, all spoken for (httpd 5 + 3, :4030 4, live view 3, one outbound HTTPS): no headroom for another
  listener or client class (`firmware/link/CLAUDE.md` "Sockets").
- LCD STOP and `:MS` race: an LCD STOP in the few ms between the Link's `:XU#` check and its `:MS#` (plane track, Solve +
  GoTo) is overridden by that one GoTo; a GoTo from another client between the LCD STOP and the next `:XU#` is not seen.
- Planes (off, `OAFE_PLANES 0`; bench in bench-test.md First night): ask the Drive for the RA solution it would pick
  instead of modelling the flip with home RA = LST + 6 h and a 1 h guard (that guard also ends east-to-west meridian
  crossings); a firmware "follow" mode instead of repeated GoTos (the arrival catch-up after a chain of GoTos is a
  blocking TRK move, ~4 s deaf at the 3 min limit); airplanes.live needs registration (403): register or drop it;
  adsb.lol plans API keys for feeders; camera on the plane (short-exposure live view while tracking, a Moon/Sun transit
  predictor).

## Plans

## Bugs

- **Phone STOP bar flickers, too much Drive traffic (bench 2026-12-04).** The bar keeps cycling "Not connected" ->
  "Idle · STOP" -> "Idle · Start tracking". Code reading (not yet confirmed on the board):
  - The bar has no grace period (`app/app.js` `barNow`). Socket down = "Not connected". Then no fresh `:XU#` for 4 s =
    "No reply · STOP". After any STOP reason the start action waits `LINGER_MS` 2.5 s, which shows "Idle · STOP". So
    one dropped socket or one late poll produces exactly the cycle seen.
  - Why the socket drops (to check with the Link's USB console log). (a) The Link kicks a client whose 8-reply outbox
    is full (`ws::reply` -> `kick`). (b) It kicks a client silent for 12 s; httpd-task stalls count too (the ponytail
    note in `Ws::poll`). (c) Only 2 WebSocket slots (`kMaxWsClients`): a reloaded page or a second tab or phone is
    refused while the old socket lingers up to 12 s. (d) The page's `REPLY_MS` 10 s: one lost reply stalls every queued
    command, so `:XU#` goes stale.
  - Why `:XU#` goes stale without a drop: each page polls `:XU#` + `:GR#` + `:GD#` one after another every second, and
    each can wait the Link's 3 s reply cap while the Drive is deaf (decelerating, LCD redraw).
  - Traffic to the Drive with one phone on Status: Link `:XNF` 4/s (`kXnFocusPollMs` 250, also with focus idle),
    Link `:XU#` 1/s, the `:XN` rotation ~1-4/s, plus 3/s per open page. That is about 10 commands/s through one
    arbiter into a loop-based Drive. The page's `:XU#` repeats the Link's own poll.
  - Fix ideas:
    - Push the mount state (`:XU#`, RA, DEC from the Link's own poll) as a new push topic (`core/Push`, `app/push.js`).
      The page stops polling and asks only when it acts (the tap-time `:XU#` stays).
    - `:XNF` at 1 s while the focus is idle and the LCD focus row is closed.
    - Give the bar a short grace period: keep the last face for ~3 s of socket loss or staleness, while a tap in that
      time is still a STOP. "What it shows is what it does" already turns a changed state into STOP.
    - Count and log kicks by reason (outbox full / silent / refused) in the console's `status`.
  - Measured from the PC 2026-12-04 (Link 0.19.0-beta.1 on `home-wifi`, RSSI -52 dBm, mount idle, no live
    view viewer):
    - Ping to the Link averages ~245 ms, with spikes to 1.1-2.3 s and no loss. Another ESP device on the same network
      (another LAN device) answered in 2-17 ms (average 4 ms) at the same time. So the Link itself answers late; the signal
      and the router are fine.
    - `:XU#` over TCP :4030, 45 polls 1 s apart: median 133 ms, p90 856 ms, max 1.34 s, no timeouts.
    - With 1-2 s network stalls, a page doing three polls in a row easily misses the 4 s `:XU#` freshness, and the
      12 s silence kick becomes reachable. The flicker most likely comes from these stalls; the bar design then
      amplifies them.
    - Not the cause: WiFi modem sleep is already off (`WiFi.setSleep(false)`), and the signal is strong.
    - Main suspect: the camera runs all the time. `CAMERA_GRAB_LATEST` with `fb_count` 2 keeps the DMA, its interrupts
      and PSRAM traffic going at VGA even with no viewer. Next: ping with the camera stopped (deinit when nobody
      watches, or `CAMERA_GRAB_WHEN_EMPTY`), then with the camera at a smaller frame size; compare against the WiFi
      scan cadence (Own WiFi Auto searches about once a minute) and the httpd/loop load.
  - The Link's console `log` has no WebSocket events: add kick/refusal lines (reason, slot) so a bench run can tell
    (a)/(b)/(c) apart.
  - `oafe.local` did not resolve from the Windows PC (`ping oafe.local`): the IP had to be found by probing. The console
    `status` and `wifi` should print the Link's IP.

- User report 2026-12-01 (5), TLS out of internal RAM (`mbedtls_ssl_setup returned -0x7F00`, every GitHub update
  failed): fixed in code for v0.17.0-beta.1 (`net/TlsMem`: mbedTLS's big blocks from PSRAM; `tlsmem` error code; heap
  logging), **not yet verified on the board**: steps and the fallbacks in bench-test.md, Link and Drive updates.
- Step move during a GoTo started from idle makes the GoTo end idle (accepted in point-adjust); a pad jog from idle
  during such a GoTo ends idle too (F1), same family.
- One unexplained USB log stall seen in a Link self-test run (v0.11.0).

## Debate

- Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s) not checked (bench-test.md, Drive motion).
- USB transmit dead on our board (2026-11-10): USART1 configured and receiving (PC -> board works), but nothing reaches
  COM6, even bytes written straight to USART1 DR over SWD; PA9 idles high as AF push-pull. Suspect the PA9 -> CH340C
  RXD (pin 3) trace/resistor. Bench LX200 runs over USART2 meanwhile. Continuity check later (PSU and USB off).
- Other boards (ramps, esp32, rp2040) are not compiled locally after the STM32 changes to shared files (`f_serial.hpp`,
  `MeadeParserSet.cpp`, `SiderealClock.cpp`, `Configuration_adv.hpp`); only native tests and `robin_e3` run in the
  gate. Run them once those toolchains are installed, or rely on upstream CI.
