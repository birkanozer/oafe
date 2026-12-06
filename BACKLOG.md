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
- **Phone STOP bar flickers: router test and wiki note left (bench 2026-12-04, cause found 2026-12-05).** Page side
  fixed in v0.20 (A1 kick log and IP in status, A2 mount-state push, `:XNF` slow poll, bar grace). What is left: change
  one setting at a time on `home-wifi` (list under "To try") with a 150 s ping after each, then write a wiki
  note for users with WPA3 / 802.11ax routers. Record of the measurements:
  - Measured from the PC 2026-12-04 (Link 0.19.0-beta.1 on `home-wifi`, RSSI -52 dBm, mount idle, no live
    view viewer):
    - Ping to the Link averages ~245 ms, with spikes to 1.1-2.3 s and no loss. Another ESP device on the same network
      (another LAN device) answered in 2-17 ms (average 4 ms) at the same time. Correction 2026-12-05: that was a weak
      control, not proof that the router is fine. another LAN device is an Espressif device (probably a smart plug or
      sensor) that uses WiFi power saving, so the router delivers to it when it wakes up. The Link never sleeps
      (`WiFi.setSleep(false)`), and the router treats it differently.
    - `:XU#` over TCP :4030, 45 polls 1 s apart: median 133 ms, p90 856 ms, max 1.34 s, no timeouts.
    - With 1-2 s network stalls, a page doing three polls in a row easily misses the 4 s `:XU#` freshness, and the
      12 s silence kick becomes reachable. The flicker most likely comes from these stalls; the bar design then
      amplifies them.
    - The camera is ruled out: the stalls stay the same with it fully off (`cam off`, design.md §1).
  - **Cause found 2026-12-05: the home network, not the Link** (bench test 2, docs/bench-test.md "Network stalls").
    Each run lasted 150 s, one ping a second, on Link 0.19.0-beta.1 (custom build), mount idle, camera on:

    | Network | Lost | Median | Over 200 ms | Max |
    |---|---|---|---|---|
    | `home-wifi` (WPA3-Personal only, 802.11ax router, channel 11, RSSI -48 dBm) | 5 | 153 ms | ~70 | 1.8 s |
    | iPhone hotspot (channel 6, RSSI -57 dBm) | 0 | 49 ms | 9 | 1.6 s |
    | the hotspot itself (control) | 0 | 4 ms | 0 | 48 ms |

    - On the home network the router (median 2 ms) and another LAN device (median 4 ms) stayed clean at the same moments.
      On 12-05 the Link stalled all the time; on 12-04 it was clean between 60 s bursts.
    - Replies arrive 0.5-2 s late with almost no loss: the packets are held, not resent. On the home network the
      router holds them for this client.
    - The hotspot clears most of it. Its 49 ms median is normal: an iPhone hotspot passes client-to-client traffic
      through the phone. The 9 slow replies all came in the last 80 s, about 13 s apart, after 72 clean seconds.
      This is probably the hotspot's own power saving; not followed up.
    - Ruled out on the Link (code reading and bench): `JoinCycle` does nothing while joined. No 60 s timer touches
      the radio. Every core-0 task runs at priority 1-2, far below the WiFi driver (~23). The PC's ARP entry stayed
      Reachable through the slow pings, so bench test 3 (static ARP) is not needed. No Link code change is needed.
    - Slice A2 (the bar's grace period, the mount state pushed instead of polled) keeps the page steady through
      such stalls. The user finds the bar fine now (2026-12-05).
    - To try (the user's call, not done yet): change one router setting at a time on `home-wifi`, with a
      150 s ping after each:
      - WPA2/WPA3 mixed mode, or WPA2 only;
      - 802.11ax extras off: target wake time, OFDMA, airtime fairness, band steering or Smart Connect,
        multicast-to-unicast;
      - DTIM 1.
      Then write a wiki note for users with WPA3/802.11ax routers.
- **Drive update download from GitHub fails on some networks (field 2026-12-03, v0.18.0-beta.1).** The signature
  download (redirect host) failed with `net` on `home-wifi`; v0.19 logs every hop and retries once after 2 s;
  the Link's own install goes through the same `open()`. Field check and log format in bench-test.md. Decide from the
  `log`: (a) `status 200` on the second try: the retry fixed it; (b) both tries fail on
  the redirect host at ~15000 ms: raise `kGhTimeoutMs` for the redirect hop, or the network blocks the host (then only
  the phone upload works: say so in the error text); (c) errno 0 / esp 0x8001-class at once: DNS for that host fails
  there. Workaround: upload the `.bin` + `.sig` from the phone. Delete once (a) or the text of (b)/(c) is settled.
- **Phone Camera page redesign (discussed 2026-12-05).** **Planned as round v0.21: `plans/camera-page/design.md` and
  `plan.md` are the spec and win over the notes below (kept as history; the Eyepiece/Finder switch, "Guiding: today's
  block" and Preset/Free/Auto tabs are superseded). Frame presets (2026-12-06): Settings › Camera's "Dark frames"
  becomes Frame presets, one exposure x gain list for the session picker and Create dark frames.** The page is for **framing and sessions** (the user's
  decision). Interactive mocks: `plans/camera-page/mock/index.html` (first draft), `plans/camera-page/mock2/index.html` and
  **`plans/camera-page/mock3/index.html` (current, the one to build from)**; v2:
  (v2 after the user's review: Point with the Arrived card, Camera, Images, Settings › Camera; plain HTML on a copy of
  `app/style.css`, simulated states, help in "?" sheets). Live/Frame view settings: a gear on the image opens a sheet
  over the lower half (image stays in view). The finder is a preset in the Optics list (replaces the Eyepiece/Finder
  switch). Point: after a GoTo with the camera on the eyepiece, an Arrived card with one frame, Centre on target and
  Open in Camera (the user liked it; no merge of Point and Camera).
  - Three purposes (the user's, 2026-12-05). A **Camera sits on: Eyepiece / Finder** switch picks the optics and what
    the page offers:
    1. Eyepiece, alignment assistant: Adjust > Align (C2). The Camera page only links there.
    2. Eyepiece, imaging: Frame / Live, sessions, and **Keep centred**. Corrections are guide pulses: in Frame mode
       every frame; in a session after each frame, between exposures. A solve on the frame's own stars every 5 min
       catches slow drift. The frequency is Claude's call.
    3. Finder, guide only: it never saves photos. Guiding through the finder, plus a **Camera shutter** for the
       user's DSLR or iPhone: Bluetooth (the Link acts as a remote shutter button) or a wire on a 3.5 mm jack (bulb:
       the Link holds the shutter). Shots / exposure / gap, dither in the gap and wait for settling, test shot. Shots
       pause while guiding is lost and stop on STOP.
  - Mock v3 decisions (the user, 2026-12-05):
    - **Guiding has no Start button.** "Guide automatically" (on by default): eyepiece, during every session; finder,
      whenever the mount tracks. It pauses on every move and resumes by itself after a settle time (Settings › Camera),
      waits after STOP until tracking starts again, and the State line always says why it is not guiding. The Link
      decides from its own state, so it also works with no phone connected. Needs `guideStopReason` to become a pause
      for automatic moves (GoTo, Centre on target) and stay a stop for STOP.
    - **No camera**: one card ("No camera", Retry, what still works) instead of the page; Point gets no Arrived preview,
      Settings › Camera's calibrate buttons are off. Today's starting/failed states stay underneath.
    - Framing: **Keep centred on by default**; the nudge pad is two rows (RA − +, DEC − +), **5″ per tap** (one guide
      pulse, the smallest step), hold to repeat; a nudge moves the spot Keep centred holds.
    - The image overlays are larger (`--fs-s`); a proper cog for the view settings; the **histogram moves into the
      Frame settings sheet** next to the stretch (the user found it unclear on the page); the sheets the gear opens
      stay as they are (the user liked them).
    - The finder layout has no "(finder)" header; Frame / Live becomes Guide view / Live there, and a line says
      sessions need the eyepiece.
    - **Camera shutter moves to Settings › Camera** (phones tested later). Three ways: Phone (Bluetooth remote button),
      **Camera Bluetooth** (Canon, Sony, Nikon, Fujifilm bodies with Bluetooth, each through its maker's remote
      protocol; Bulb only where the maker allows it), Wire.
    - Settings › Camera › Guiding: one row per position with its own Calibrate button, enabled only while the camera
      sits there (picked in Optics), with the reason when not.
    - Common names first everywhere (Orion Nebula (M42)); file and folder names keep the short id (`M42`), or the
      name cut to letters, digits and `-` when there is none.
    - Images: no thumbnails (each picture loads only when tapped: connection and RAM), no "All files" box, three nights
      per page ("Older nights"), five items per group ("More sessions (n)"), master darks one line each, six per page.
    - Point: **every GoTo ends with Centre on target by itself** when the camera sits behind an eyepiece (frame, solve,
      nudge, up to 3 rounds; skipped with the reason when there is no star catalog or no camera), shown in the
      Arrived card; a **Camera view** button on Point opens that card again (one fresh frame) without a GoTo. SYNC
      never moves the mount (it tells the Drive where it points), so it gets no card.
    - Save image (camera icon) reports in an alert at the top with a Close button that also goes by itself after 6 s,
      not a line on the page; the finder's explanation card is dropped (the "?" texts carry it).
    - Pickers and help open above the gear's settings sheet (z-order).
  - One guide calibration per camera position (the user, 2026-12-05). Today the Link keeps one calibration (camera
    angle, RA/DEC px/s, DEC backlash) and an optics preset switch leaves it as it is: only the info line shows both
    scales. Moving the camera from the eyepiece to the finder would guide with the eyepiece's rates. Keep one
    calibration for Eyepiece and one for Finder (stored on the Link, picked by the Camera sits on switch); a preset
    switch inside a position rescales the px/s rates by the scale ratio and says so, or asks for a new calibration
    when the ratio is far off (the 1-30 % rule of the solve scale offer).
  - Open before building (3): the Link has no Bluetooth code yet (the radio is shared with WiFi; internal RAM: measure);
    a phone fires from a Bluetooth remote button, most DSLRs need the maker's protocol or the wire (confirm); the jack's
    GPIO from the board pinout and `docs/wiring.md` (porting rule), with an optocoupler; Live video plus Keep centred
    needs a frame source the Link lacks (the guide loop stops the video).
  - Review of today's page (the user, 2026-12-05, on the running page):
    - **Optics** chip first on the page, the dropdown only: no summary, warning or "Edit telescope and presets" link.
    - **Image**: the field line (`Full frame 1.02° × 0.76° · 1.43″/px`) moves onto the image, top left; the camera
      line (`OV5640 · 1280×960 · 12 fps`) onto the image, bottom left; Capture becomes a camera icon button on the
      image, bottom right (help stays behind its "?").
    - **Imaging session**: the C4 presets are the form (exposure x gain x shots, the pairs Dark frames uses), with an
      **Advanced** button under them that opens today's form (exposure, frames, gain, target) for custom values. The
      text under the header goes into the header's "?".
    - **Last stack** stays on the page in its own section with a header: the status line, the image with even spacing
      above it, then Stack JPEG / Stack FITS / session.txt under the image. No RAW frames dropdown, no "All sessions
      and files on the card" link (the Images page has them).
    - **Guiding** is the header (was "Guide during the session"), always available: the intro text goes into the
      header's "?". Keep Start guiding, the calibration line, RMS, the graph with **time marks on the horizontal axis**,
      and the "Correct the polar error from the guide drift" checkbox; the limits text under the checkbox goes into its
      "?".
    - **Dark frame** and **Guiding settings** move to the Settings page (own tabs or groups); the Camera page keeps
      only Create dark frames' result in the session flow.
    - Adjust > Align > Camera and focus settings: "Range" becomes **Focus range**, "Step" **Focus step** (all
      languages).
  Builds on round v0.20's slice C4 (session modes Preset / Free / Auto, dark
  advice after Free/Auto): C4's form and rules stay, only their place on the page changes. Today the page is one long
  scroll (live view and Capture, session, guiding, one Advanced box mixing live-view sensor controls, optics chip, dark
  settings and nine guide settings), with two ideas of exposure (live view sensor units vs session seconds) and nothing
  to see between a session's start and its stack.
  ```
  [ image: Frame / Live ]     crosshair, tap/pinch zoom, histogram
  M42 · 0.98° · 1.4″/px
  Frame · Live
  [Centre on target]  RA/DEC nudge pad (Centre speed)
  Session: Preset / Free / Auto  (C4)
    20 s · x2 · 20 shots · target M42
    dark for 20 s x2: there ✓      [Start]
  ▸ Guiding                        (closed: today's block)
  ▸ Settings                       (closed: one group per topic)
  ```
  - Image area at the top, always visible:
    - **Frame** mode (the user's decision: framing must show the target itself, not only bright stars): a loop of short
      RAW exposures on the Link, each sent to the page as a stretched, binned preview (~640 px wide). Its own short
      exposure (proposal: 1-5 s, default 2 s at x4), not C4's Auto (that aims at a 1-50 s session background).
      Automatic stretch (black point at the background, faint parts lifted), a small histogram, a manual stretch
      slider in Settings for when the automatic one is wrong. Zoom shows the full-pixel centre crop (focus check).
      Proposal: the loop's last frame could stand in for Auto's probe frame (one frame saved).
    - **Live** (today's MJPEG video) stays for the Moon, planets, daytime focus and rough pointing. Frame is the
      default while it is dark.
    - Crosshair, tap/pinch zoom, a target and field line (`M42 · 0.98° · 1.4″/px`).
    - **Save image** replaces Capture: saves what is shown (Frame as FITS, Live as JPEG; full sensor frame as the Photo
      rule says).
  - Framing:
    - **Centre on target** (the user's choice, option B): solve, compare with the GoTo target, nudge, repeat up to 3
      rounds until within ~1′. Greyed with the reason when there is no target, no `stars.bin` or the setup locks are
      not met. The same function as Point's planned "centre with a solve" after a GoTo: build it once.
    - An RA/DEC nudge pad (the Adjust Hold pad's RA/DEC part, Centre speed) for fine composition. Nudges go through B5's
      move-by-angle.
    - Both are moves: they end guiding (`guideStopReason`) and any STOP ends them, like a solve.
  - Session (C4 unchanged):
    - The dark line per mode: Preset shows "dark for <exp> x<gain>: there / missing" for the picked values (Make now /
      Later / Skip box at the start as today); Free and Auto say the dark is offered after the session.
    - During a session the image shows each frame as it lands, with the counter, the time left and the over-exposure
      warning; at the end the stack and the files as today (keep the link to Files, `sesAll`).
    - **Create dark frames** moves into Settings > Dark frames.
  - Lower, closed by default: **Guiding** (today's block as it is) and **Settings**, one group per topic: Frame and
    stretch, Live sensor (size, quality, AEC/exposure, AGC/gain, flip, mirror), Optics (chip, summary, link to Settings),
    Dark frames (pairs, frames, Create dark frames), Guiding (today's guide settings).
  - Keep: Retry and the camera starting/failed states, the one-viewer live view (stopped when the page is left), the
    camera interlocks (a session, solve or the guide loop ends the frame loop and the live view; they come back after).
  - Constraints: no new socket for the frame loop (all 16 are taken, `firmware/link/CLAUDE.md` "Sockets"): push the
    previews or serve them through an existing route; the 4.9 MB RAW buffer and the PSRAM rule apply.
  - Points C4 does not cover (check after C4 lands): the target field stays in all three modes (Centre on target can
    fill it from the GoTo target); dark advice after Auto takes the locked exposure from the session status, not the
    form (`cam.js` records it at Start today); Auto's probe frame must not reach the guider (`gdSource=session`, every
    session frame goes to `guide::onFrame`) nor become the stack's alignment reference.
  - Open: Drive <-> Link parity: Centre on target moves the rig from the Link; decide whether the LCD needs anything.
  - Later, not in the first build: drag the target off-centre after Centre on target and keep that offset for the
    session (option C); the Camera page's own autofocus (Align's comes in C2); the Moon preset (Later).
  - Every new key in all `app/lang/*.js`; help texts; wiki Camera and Imaging; phone shots (`tools/wiki_shots/run.sh`).
- **SD card image folders: one layout, one naming (decided 2026-12-05).** Today: manual captures in `/DCIM/OAE_0001.jpg`
  (old name, numbered), session frames in `/OAFE/RAW/<id>/` with the stacks apart in `/OAFE/STACK`, dark runs mixed
  into `/OAFE/RAW`, master darks as `20s_g2_dark.fits`. The id's `x20` is the shot count, while the page's `x2` is the gain.
  The user chose by night (B) combined with by type (A), and a text file with every setting and detail in each photo
  session's own folder.
  ```
  /OAFE/NIGHTS/2026-12-05/                      the evening's date (noon to noon, local)
    SHOTS/213012_M42.fits, 213230_MOON.jpg      Save image (Frame FITS, Live JPEG) + shots.txt, one line each
    SESSIONS/213000_M42_20s_x2_n20/             0001.fits ... 0020.fits, stack.jpg, stack.fits, session.txt
    DARKRUNS/023000_20s_x2_n20/                 a dark run's frames + session.txt
    SHUTTER/221500_M31_n30/shutter.txt          external camera shots (no images): settings, each trigger, RMS
  /OAFE/DARKS/20s_x2.fits (+ .txt)              master darks, shared by every night
  /OAFE/CATALOG, /OAFE/FIRMWARE, /OAFE/BACKUP   unchanged
  ```
  - Claude's calls, to confirm: local time in folder and file names (UTC stays in the FITS and the text files, the page
    sends its UTC offset); a session past midnight stays in its evening's folder; `x` always means gain, `n` the count;
    the no-clock fallback (`S0001`) becomes `NIGHTS/NODATE/S0001_...`.
  - `session.txt` gets everything: mode (Preset/Free/Auto, the Auto probe and the locked exposure), exposure, gain,
    count, target, start and end (UTC and local), site, mount RA/DEC at the start, camera position and optics, the dark
    used, frames kept and dropped, the stack result, Keep centred corrections or guiding RMS, saturation, the end reason
    (done / cancel / STOP), Link and Drive versions.
  - This reverses the 2026-11-30 decision that kept `DCIM/OAE_nnnn.jpg` (photo apps look in `/DCIM` on a PC): record
    the new decision in CLAUDE.md. Old cards: `core/SdCheck` moves `/DCIM/OAE_*.jpg`, `/OAFE/RAW`, `/OAFE/STACK` and
    `/OAFE/DARK` into the new tree at mount (FAT renames, the night from DATE-OBS or the file date), like the `/OAE`
    rename, and never deletes.
  - Touches: `core/Files` roots and the busy-folder rule, `core/SdCheck` folders and the unfinished-session scan,
    `core/Session` ids, `core/Darks` names, `core/SdApi` capture names, `/api/sessions`, re-stack, the Files page (by
    night), the self-test and `SessionRun` paths, wiki Camera and Imaging and Files.
- **Images page (the user, 2026-12-05).** One page for every image on the card: session stacks with their frames and
  `session.txt`, single shots, dark runs and master darks, finder Shutter logs, grouped by night as the SD card
  folders item lays them out (newest night first, a thumbnail per stack and shot, download and delete). Today's Files
  page (`data-page="files"`: sessions list and a raw folder browser) is not in the tab bar; it becomes this page, the
  folder browser stays as a closed "All files" box for the catalog, firmware and backups. Needs the folder item first
  (the page's names and paths come from it). Tab bar: six entries fit (Status, Point, Adjust, Camera, Images,
  Settings); decide with the Point / Camera debate.
- **Star chart and a bigger phone catalog, both built on the device (the user, 2026-12-05).** Mock: v3's Point (Star
  chart button on the confirm card, search results "from the card") and Settings › SD card.
  - Star chart: the stars around a target from `stars.bin`, drawn on the phone; the Link answers a cone query (the
    solver's tile reader, `core/Catalog`) with only the stars in the view, capped (zoom 0.5-16° across, the magnitude
    limit falls as the view widens). Tap a star, Point here: a GoTo to its position, named "Star TYC …" (the Tycho ID
    comes from the tile position until the file carries IDs; decide).
  - Object catalog `objects.bin` on the card, built by the Link like `stars.bin`: on the user's tap over a joined
    hotspot it downloads OpenNGC (galaxies, nebulae, clusters with common names) and the IAU WGSN star names (about
    3 MB), writes `/OAFE/CATALOG/objects.bin` through `.part` and a hash, and serves `/api/objects?q=` for Point's
    search (name, id, type, J2000; altitude worked out on the phone). Upload from a computer as with `stars.bin`.
    Nothing of it is built into the firmware or the repo (licences stay the user's download, as with Tycho-2; still
    record the sources in THIRD_PARTY_NOTICES if the build tool lives in the repo).
  - The page's built-in `catalog.js` stays (Messier, bright stars, solar system) so Point works with no card.
- **Screenshot names follow the pages (the user, 2026-12-05).** `docs/wiki/images/` (91 files: `lcd-*` from
  `tools/lcd_render/render.sh`, `web-*` from `tools/wiki_shots/`) sorts by name, so a folder listing does not show how
  the screens relate:
  - A page's main screen sorts after its own sub-screens (`web-adjust-align.png` comes before `web-adjust.png`, as `-`
    sorts before `.`).
  - The `-2` pages float away from their first page (`lcd-settings-2`, `lcd-adjust-options-2`).
  - The LCD shots sort alphabetically, not in the menu tree's order (boot, Status, menu, Point, Adjust, Settings).
  - The names still follow the old layout: `web-align-*` is now Adjust > Align, and the camera's `web-ask-optics` sits
    under `a`.
  - Shots that belong to no page (`web-banner-password`, `web-help-sheet`) mix in with the pages.
  - Proposal: a number per page in the order of the tab bar or the LCD menu, then a number per screen in the order a
    user meets it, then the name. Two digits, so 10 sorts after 9. The main screen of each page is `00`.
    ```
    web-01-status-00.png          lcd-01-boot-01-splash.png
    web-04-adjust-00-step.png     lcd-01-boot-02-connecting.png
    web-04-adjust-01-hold.png     lcd-02-status-01-idle.png
    web-04-adjust-02-align.png    lcd-03-menu-00.png
    web-05-camera-00.png          lcd-04-point-01-ra.png
    web-90-common-01-help.png     lcd-06-settings-02-page2.png
    ```
  - Rename in the shot lists (`tools/wiki_shots/jobs.py` / `shoot.py`, `tools/lcd_render/render.sh`) and in every wiki
    link in the same change. Then delete the old files and check that no image is left unlinked and no link is broken.
    A short gate check could catch both.
  - Do it after the Camera page redesign (its shots change anyway) or together with it.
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

- **Moon preset for imaging sessions (user decision 2026-12-05: later round).** Meter once, then lock: the Link
  measures the lunar disc at the start (brightness changes with phase, altitude and haze), locks that exposure for the
  run, gain x1, many short frames (50+, turbulence averages out), no dark (the dark-frame box is skipped). Limits to
  solve first: the Drive tracks at the sidereal rate only (no lunar rate; the Moon drifts ~0.5 deg/h, so a long run
  loses it), and a RAW frame takes ~3 s to save (fast "lucky imaging" needs a smaller frame or the JPEG mode). Builds
  on the session presets and Auto exposure of round v0.20.
- **v0.19 follow-ups.**
  - Drive: a STOP counter field in `:XU#` so the Link sees every LCD STOP (today only a tracking mount shows it: the plain
    polar RA turn from idle misses it, and the automatic alignment's `:XU#` gate before each move leaves a tens-of-ms
    window before the move itself). Drive <-> Link parity: both sides in one change.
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
    `currentRA` +12 h rule and its GoTo flip disagree there). Widening it to anywhere in the sky (today `homefar` beyond 30° from home,
    `homebig` over 5°, `homesouth`) needs the pier side from the step counts and a cone-error check. Retired rows stay listed in `:XCL` (ids reserved) so a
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
  - Align/Camera page: `gdExpBad` and `gdNoCal` do not say the fields are under Advanced; the autofocus curve's "?" sits on its own line;
    **Use measured** lives only in the closed Align > Advanced card (add a one-line hint on the Solve card); `cam.js`
    starts the live view when Camera opens while an Automatic loop exposes.
  - Dark frames: a run leaves ~1.2 GB of RAW (`OAFE/RAW/S...DARK...`, 120 x 9.8 MB): offer deleting a pair's RAW folder
    once its master exists (never for a stopped or failed pair); no "Stack again" button (only `POST /api/cam/stack`), so a light session made before its dark stays without it ("Later" says so);
    the Later prompt fires only while the Camera page is open and is dropped when another session ends first; `chk` is
    one global slot (two clients can read each other's answer; a check in flight starts the light session without the
    box); darks carry no DATE-OBS; `session::active()` (not `busy()`) is false between pairs, so camera settings can
    change there.
- **Bright-star test follow-ups (was Easy start).** Meridian side: the cost only avoids bodies within 30 min of the
  meridian; read the firmware's side rule and prefer the side the next target uses.
- **Phone Adjust leftovers (the redesign shipped in v0.20).** Focus mm: 4096 half steps per motor turn, gear 4 and 20 mm
  per knob turn are assumptions until measured (Focus card settings). Point could offer "centre with a solve" after a
  GoTo. Set home from a solve anywhere in the sky: see the Set home from solve bullet of the v0.19 follow-ups.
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

- Help "?" on checkbox rows (2026-12-05, found in the Camera mock): `label.inline > .hq { position:static }` makes the
  ?'s 44 px touch ring (`.hq::before`, inset -10px) take the whole row as its box (measured 532x64 px on the Camera
  page's polar and Advanced checkboxes), so tapping the row's text opens help instead of ticking the box. Fix: keep
  `.hq` `position:relative` there (the mock does: `label.inline > .hq { position:relative; }`); check every page.
- Parked from the round v0.20 reviews (one line each, none blocks the beta):
  - B2: the `(home)` tag does not fit "Track here" in fr/es/tr; SET SITE confirms the default 45N/100E on a never-stored
    board in two clicks; a screen saver ended by motion (not input) returns to the covered screen.
  - B3: a Drive reset between `:SC` and `:SL` leaves the date unset; a same-tick click with the first `:XNM` acts as a
    Status click.
  - B5: `:Q#` does not suppress the tracking resume after a step or fine move (pre-existing since v0.19).
  - C2: a tens-of-ms window between the run's `:XU#` gate and its move misses an LCD STOP (needs the Drive STOP counter,
    Later); no `LINGER_MS` on the readiness Start tracking button after a STOP; the DEC turn sign and the Auto thresholds
    are first guesses to confirm under the sky.
  - Z: a late `:XSQ<id>#` from one phone can stop another phone's newer hold run on the same axis (the Drive keys
    `holdStop` on `_holdRun`, not on the owner; it only ever stops); after a Link reboot the Drive still counts the Focus
    home as set (its flag is per Drive boot, the Link's focus position is lost).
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
