# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [v0.25.0-beta.2] - 2026-12-23

Not tried on a real board yet: on Iris only the phone page and the version number changed; Motus is the same as in beta.1.

### Added
- **A long session says what it costs before it starts:** over 200 frames, the phone page shows the shooting time, the stacking time
  and the card space, and starts only after a yes. The limit stays 999 frames.

### Changed
- **Pages calculator: it answers "what can I shoot this night?"** Give a location and read the list: each object with
  the time a clear picture takes under that night's Moon and the hours it is up in the dark, in an order you can change
  (easiest, brightest, longest up), and buttons for one type: nebulae, galaxies or clusters. The setup that reaches the
  most is picked at first. Tap an object for "What do I get if I shoot this?": frames for a faint, clear and good
  result, its best night of the year, and a session whose start and frame count are filled in. The setup is one line
  that opens: eyepieces by focal length, Barlows as buttons, camera values under Advanced. The table of setups and the
  coming year are at the bottom, closed. Search also finds what does not fit that night, and says why; the "Only what
  this setup reaches" box is gone.
- **Nebulae on the Pages calculator and explainer: "worth trying" instead of "out of reach".** The catalog gives one average
  brightness for a whole nebula, or none, so M 42 read "out of reach" though its bright parts show early. Such nebulae
  that are up that night now follow the reached objects in the list, and a tap offers a short session to try.
- **Clusters with a nebula, on the Pages calculator and in the phone page's Tonight lists:** one such as NGC 2264 or
  NGC 1980 counts, and is labelled, as an open cluster, by its stars: the catalog has only their light. A nebula whose
  catalog brightness is its star's (NGC 1788, NGC 6164, NGC 6165) has no usable brightness and is no longer "clear in 26 s".
- **Pages explainer:** it no longer asks for the telescope; it uses the calculator's setup and links to it.

### Fixed
- **Pages calculator:** removing an eyepiece recalculates at once; the session's start time is right for a site in another time zone.

## [v0.25.0-beta.1] - 2026-12-23

### Changed
- **The answer to a tap on the phone page is an alert box that drops from the top**, on every page (refused, failed, invalid, saved,
  and how a long job ended). It stood in small text beside the button, often below the screen. A failure stays until it is closed or
  the same thing is tried again, a success leaves after 5 seconds; the boxes never cover the docked STOP. Progress and states stay in
  their place.
- **Pages calculator and compare page:** what went wrong (or was done) after a tap drops from the top in the same kind of box.

## [v0.24.0] - 2026-12-23

Stable release: everything in v0.24.0-beta.1 to beta.4 (see those sections), plus the mount check and the phone fixes below. The
main changes since v0.23.0: the project is now OpenAstroCam, with **OAC Iris** (was Link) and **OAC Motus** (was Drive); the phone page is
at `https://oac.local` over HTTPS; the phone builds the catalogs.

**From v0.23.0 or older: a new installation over a cable, not a WiFi update** (USB for Iris, ST-Link for Motus, see
[Manual Installation](https://github.com/birkanozer/openastrocam/wiki/Manual-Installation)). Those versions still show v0.24.0 under
Settings > Update, but cannot install it: the names and the signature changed with the project's name. Copy your images off the SD card
first, then format it in Iris; settings, site, networks and catalogs start new. Iris's own WiFi is now `OAC-Iris` / `oac12345`.

**From a v0.24.0 beta:** Settings > Update > Update all. **Reload the page at once afterwards:** a page left open from before may no longer
reach Iris, and then its STOP does nothing. Set home again.

**Tested:** both boards on the bench, from a PC, and the page on an iPhone through a test relay (not yet at `https://oac.local` itself). Checks from the phone page and over LX200, STOP in all four legs (idle within
0.6 s), a check while tracking and an Iris restart during one kept the position. **Not tested by hand yet:** the new LCD pages (Adjust, Load
check), Android, and whether the mount check can tell a loose belt from a good one: it is experimental, treat its verdicts as hints.

### Added
- **Adjust > Check on the phone page** (five languages, experimental): runs the RA and DEC motor load check, shows a verdict,
  the percent against the baseline, tension and balance advice and a graph per axis, saves the baseline, and keeps a list
  of the last runs. The Camera page points to it when the RA guiding error repeats with a period.
- **A home page for the Pages site** (five languages): what OpenAstroCam does, screenshots, the three tools, and what to know
  before building one. The address answered 404 before.
- **Guiding watch** (experimental): while guiding, Iris suggests the mount check (`mountHint` in `/api/guide`, one line in
  the session text) when the RA error repeats with a period. It never moves or stops anything.
- **Iris: the mount's load check.** Iris starts Motus's check of the motor load on RA and DEC, or runs it after each Align
  (off by default), adds the belt tension and the binding spots, and logs every run, also one from the LCD, in the
  night's `MOUNT.txt` (`GET`/`POST /api/mount/check`).
- **Load check of RA and DEC** in Motus (`:XK`, `docs/lx200-extensions.md`): each axis turns 256 full steps out and back at
  one slow speed while the TMC2209 reports the motor's load; the result is judged against a baseline saved at home (belt
  tension) and, about 90 degrees from home, for balance. Tracking is caught up afterwards; any STOP or other motion ends
  the run and the driver gets its own mode back. The baseline is four new rows, `raloadf` ... `decloadr`, on the RA and
  DEC Motors pages. On the LCD, Settings > Drivers has **Load check** (a page per axis with the verdict and the percent
  against the baseline) and **Save as baseline**. The limits are provisional.

### Changed
- **On an iPhone or iPad, a JPEG is saved with "Save / Share"**, which can put it in Photos; Download put it in Files. Android and
  PCs keep Download, and so do FITS and text files everywhere.

### Fixed
- **A phone that only watches** was told "Refused by the mount" when it set the site, the home or tracking. It now reads that another
  phone controls the mount, with where to tap Take control.
- **Uploading a custom Motus build over the ST-Link** (`pio run -t upload`) was always refused: with OpenOCD 0.12+dev the loader
  check never saw the board's answer.
- **"Use phone location"** asks in the page's confirm window, and a failure opens it too, with **Try again**. The question and the
  messages were below a phone's screen, so the button seemed to do nothing. A typed site is confirmed the same way.

## [v0.24.0-beta.4] - 2026-12-22

Gets the compare page ready for a shared image database; it is not open yet. Tested on the board: a session of five real
frames, whose stack passes the Share check.

### Added
- **Gallery and Share on the compare page** (five languages): the Gallery lists shared images from the image repository
  and opens them; Share checks a stack and, once contributions open, makes three files (FITS, JPEG, manifest) with the
  location, time of day and optics note removed and the latitude rounded to 5 degrees, to send as a pull request. Both
  stay closed ("The image database is not open yet") until the image repository is public. `pages/bench/index.json` is
  gone.
- **Finder aperture** in Settings > Optics > Camera (shown while a finder preset exists, five languages): images taken
  with a finder preset now carry it as `APTDIA` (they had none). The stored optics layout is `OPT7`; an `OPT6` copy
  loads with the aperture not set.

### Changed
- **FITS cards for a shared image database**: prime focus now writes `EYEPFL = 0` and `CAMLENS = 0` (none) instead of
  leaving them out, and a light with no target writes `OBJECT = 'FIELD'`. The compare page and the phone page read both
  as before (no eyepiece, no target); a target cannot be named `FIELD`. A test pins that location Off writes no site.

## [v0.24.0-beta.3] - 2026-12-22

The phone page moves to HTTPS and builds the catalogs itself. Tested on the board with Chrome on a PC, not from a phone yet.
**Known:** on a weak, busy WiFi a STOP from a page that is not connected (it must open a new connection first) took 3 to 4 s
during a catalog upload, 10.6 s at most; an open page keeps its connection. No STOP was lost in the tests.

### Changed
- **The phone page is served over HTTPS.** Open `https://oac.local` (or `https://192.168.4.1` on `OAC-Iris`). Iris
  makes its own certificate at first boot and keeps it, so each phone warns once per address and you tap through
  ([what to tap](https://github.com/birkanozer/openastrocam/wiki/Onboarding#the-certificate-warning); tried on an
  iPhone, Android not yet). Port 80 only forwards to `https://`; the live view is `GET /stream` on the same port (`:81` is
  gone). Gains: **Use phone location** asks the browser directly (no GitHub page, no internet needed), the screen stays on
  during long jobs, and an image viewed on the page has a **Share** button (Photos on an iPhone). A silent client no longer
  holds STOP. **After the update, reload the page at once:** the
  page that was open before cannot reach Iris any more, so its STOP does nothing. Then each phone takes control once, and its language and optics choice start fresh (the
  page has a new address). The location button of every older version, v0.24.0-beta.2 and the stable releases included,
  stops working now, because its page on the Pages site is gone: update Iris, or type the site. Stellarium (:4030) and the USB console stay plain. `tools/ota.py`, the installer and the self-test speak
  HTTPS. Tested on the board with Chrome on a PC; not run on a phone yet.
- **More internal RAM stays free under load:** WiFi uses at most 24 send buffers instead of 32.
- **The live view holds its picture while a file downloads from the card**, as it does while Iris itself downloads.
- **The phone page builds the catalogs.** Settings > SD card > Build from Tycho-2 (about 150 MB from VizieR) and Build from
  OpenNGC (about 4 MB) now run on the phone, with its own internet, and send the finished files to Iris's card: the same
  bytes as the PC scripts. A closed page or a lost connection goes on from the parts already downloaded. The phone needs
  internet and Iris at once (a shared hotspot). The "Star catalog missing" banner shows without internet on Iris too.
  Tested on the board with Chrome on a PC: 2,008,703 stars, the same bytes as the PC script; not from a phone yet.

### Added
- **Status shows the site's elevation** below the site, when the phone has it (from **Use phone location**).

### Removed
- Iris's own catalog builds (`POST /api/catalog`, their fields in `GET /api/catalog`, the banner's Stop for them). Uploads,
  `make_catalog.py` and `make_objects.py` stay. The firmware is 20 KB smaller.

### Fixed
- **A card taken out during a catalog upload** no longer replaces the good catalog with a cut one; the upload starts over.
- **Live view:** it starts when chosen while the Frame loop still holds the camera, and comes back by itself after Iris
  dropped it on weak WiFi (the picture stood still before).
- **Frame loop, plate solving and Measure sky try the camera a second time** when its sensor does not answer, as a session
  does. If it still fails they say "camera not ready", not "not enough memory".

## [v0.24.0-beta.2] - 2026-12-22

Fixes the camera going missing after Iris was online, which v0.24.0-beta.1 can show at every start. Tested on the board:
Iris (camera, sessions, 5 restarts, memory) and small RA, DEC, AZ and ALT moves with STOP from the phone page. Not yet
tested: the new LCD Adjust page.

### Added
- **Telescope type** in Settings > Optics > Telescope: mirror (Newtonian, the default), refractor or mirror with a
  corrector (SCT, Maksutov), in five languages with a help line. The `TELESCOP` card and the stack JPEG's EXIF Make now
  end with it (`76/700 mm Newtonian`); a refractor counts its full aperture (no central obstruction) in the reach
  estimate on the phone and in the Pages calculator, which has a Type select too. The stored optics layout is `OPT6`;
  every older copy loads as a mirror.

### Changed
- **The LCD's Adjust page selects first, then moves.** It has three states: **Axes** (the page opens here, on the axis you
  last selected; the knob walks the axis strip and the options cell `≡`, both ways, and moves no motor), **Step** (the knob
  sets that axis's step size) and **Move** (the knob moves the axis, one step size per detent). A click goes Axes > Step >
  Move > Step, a hold goes back to Axes, and a hold in Axes is the main menu. The selected line is inverted and the footer
  says what a click and a hold do. It takes two clicks before the first move, but a touched knob no longer moves the mount
  when the page opens, and going back one axis is one detent. STOP while a motor runs works in every state and keeps it.
  The options lose their Step row (Axis, Set home, Set home all, Go home, Back); Set home, Back and a hold return to Axes
  on `≡`. If Iris goes quiet while FOCUS is selected, the page returns to Axes on `≡`. Five LCD languages. Host-tested;
  not run on the board yet.
- **Iris keeps more internal RAM free.** The log ring, FITS headers, optics reply and update buffer (37 KB) moved to
  PSRAM, a plain `malloc` over 512 bytes and every TLS block come from PSRAM first.

### Fixed
- **The camera no longer stays off after an update check or a catalog build.** Iris freed the camera's ~31 KB DMA block
  for each outbound HTTPS session and often could not take it back, because other tasks (access point, mDNS) had put
  long-lived objects in it: the camera failed with `reserve` until a reboot. The block is now never freed, the live
  view only holds its picture while Iris downloads (an update check, an update, a catalog build), then goes on.

## [v0.24.0-beta.1] - 2026-12-22

**The project is now OpenAstroCam (OAC).** The camera module's firmware is **Iris** (was OAFE Link), the mount
controller's is **Motus** (was OAFE Drive). It stays an independent project, not affiliated with OpenAstroTech.
Everything takes the new names and no old name is read any more, so **moving from OAFE to OAC is a new installation over
a cable (USB for Iris, ST-Link for Motus), not a WiFi update**. From then on updates work as before.
Built and host-tested; Motus has not run on the board under its new name yet. No motion, camera or solving behaviour
changes.

### Changed
- **Names a user meets:** the page is at `http://oac.local`, the own WiFi is `OAC-Iris` / `oac12345`, the card folder
  is `/OAC`, the LCD and the phone page say Iris and Motus in all five languages. The repository is
  `birkanozer/openastrocam`; the calculator, compare and location pages moved to
  `birkanozer.github.io/openastrocam/`, the old Pages addresses are gone.
- **Release files:** `iris-firmware.bin`, `motus-<env>-firmware.bin`, `motus-<env>-full.bin`; signatures use the new
  domains `"oac-iris "`, `"oac-motus "` and `"oac-asset "`, so an OAFE image is refused.
- **Interfaces:** `/api/motus/...`, `X-OAC-Id` and `X-OAC-Tool`, the hello frame `OACM`, the loader id `OACMLDR1` and
  header magic `OACH`, NVS namespace `oac`, catalog magics `OACSTAR1`, `OACTYCID`, `OACNOBJ1` (an older catalog asks to be
  rebuilt), the FITS and EXIF method names.
- **Source tree:** `firmware/iris/`, `firmware/motus/`, `firmware/common/oac_*`, `OAC_*` macros and the `oac` namespace.
  A git-ignored local configuration with the old macro names has no effect: write it again from the example.
- `CLAUDE.md` files hold rules only; the dated decisions moved to `docs/DECISIONS.md`, the Iris module notes to
  `docs/iris-code-map.md`.

### Added
- `tools/check_names.py`, run by the gate: fails when a retired project name returns to a tracked file or file name.

## [v0.23.0] - 2026-12-22

Stable release of v0.23.0-beta.1: the same firmware and phone page, see that section. **Update the Drive and the Link
together** (Settings > Update > Update all, which installs the Drive first and then the Link). Built and host-tested;
not bench-tested on hardware yet: the instant AZ/ALT halt on STOP, the STOP count in `:XU#` field 19, the LCD network
menu and the LCD's priority over phone moves (BACKLOG m03 t10, m08, m15 t05).

## [v0.23.0-beta.1] - 2026-12-22

The bench-day fixes and three local milestones in one beta: m03 (the Drive's STOP rules), m08 (networks and the update
channel from the LCD) and m15 (the Drive LCD has priority over LX200 moves). Built and host-tested, not bench-tested
yet. **Update the Drive and the Link together** (Settings > Update > Update all): an older Link with this Drive sends
`:Q#` over a refused move and so stops an LCD move. `:XU#` grows by four fields after v0.22's `pmEpoch` (19 `stops`,
20 `nets`, 21 `lcd`, 22 `lcdn`); field 18 keeps its meaning, so a v0.22.0 Link still reads it.

### Added
- **The Drive LCD has priority over every other input (m15; built, not bench-tested, needs m08).** While a move the LCD
  started runs (GoTo, Go home, an Adjust step move, the driver check), the Drive refuses LX200 motion from the phone,
  Stellarium, tools and the Link (`:MS#` answers `1LCD in use#`, other commands their own refusal or nothing); every STOP
  form still works, and only `:Q#` and the LCD's STOP end the priority early. `:XU#` gains field 21 `lcd` and field 22 `lcdn` (LCD-move starts, so a client sees a short
  step between two polls). The Link's runs
  (automatic alignment, Centre on target, Frame nudges, guide calibration) end "stopped: the mount's LCD is in use" without
  sending a STOP, and guiding pauses and resumes after the settle time. The phone page shows a banner, in five languages, and its direction pad starts nothing meanwhile
  (docs/lx200-extensions.md, wiki Drive LCD Guide and Link and Phone Guide).
- **Saved networks and the update channel on the LCD.** Settings > Network: turn the knob for the second click bar,
  **Saved networks**, and click for the Link's saved hotspots (`*` the one it is on); a click joins one (it goes first in
  the Link's list, and a link to another network is dropped for a round once the mount rests and no session, download
  or update runs). Settings > System > **Updates**: the Link's channel, Stable or Beta, a click switches it. Five LCD
  languages. Over two new Link commands, `:XNS` (the list, one entry at a time, no passwords) and `:XNC` (the channel;
  its reply carries the LCD's orders), sent only to a Drive whose `:XU#` has the new field 20 (the list it holds), so
  older Drives and Links mix as before (docs/lx200-extensions.md).
- **USB console WiFi commands**: `wifi scan` (the networks in range, never logged), `wifi own [auto|on|off]` (sets the
  Drive's Own WiFi), `wifi list` and `wifi remove` (aliases of `wifi` and `wifi forget`). `wifi join` now also switches
  from a network the Link is on, as the LCD's join.
- **The Drive counts its STOPs in `:XU#`.** A new last field (19, `stops`, 0..255 wrapping, after v0.22's `pmEpoch`)
  counts every STOP action since boot (not presses): each LCD click or hold while anything moves, each `:Q#` from any
  client and the RA tracking limit stopping tracking. A
  client that compares two reads sees a STOP between them even when it shows no other trace
  (docs/lx200-extensions.md). Older Links ignore it.
- **The Link's runs see every LCD STOP.** The automatic alignment, the polar loop's moves and RA turn, Correct ALT/AZ,
  Centre on target and the nudges compare that count with their start (the Link's own and the phones' `:Q#` left out):
  an LCD STOP in the moment between the Link's check and its move, which the move would override, now ends the run at
  the next read and halts the move. One garbled status reply keeps the count. With an older Drive (no count) the runs
  keep today's checks.
- **`:XNZ0#`: after a Link restart the Drive's Focus home is unset** (the Link's focus counter starts anywhere); sent once
  per Link boot to a Drive with the STOP count.

### Fixed
- **Every STOP halts AZ and ALT at once.** The LCD's STOP and `:Q#` from any client no longer let AZ or ALT ramp down
  (up to 2 s, so a short Adjust step ran to its end after the click); the phone's hold-pad release (`:XSQ`) still ramps.
- **LCD: a click during a DEC step with tracking on is a STOP again.** A guide pulse arriving during the step made the
  Drive report Tracking for the pulse's length, so the click cycled the axis and DEC kept moving (bench 1B.3b). A step
  still running under a pulse now reads as moving (LCD, `:XU#` state 2, `:GU`/`:GX` slew flags); a pulse alone does not.
- **Measure sky started from idle ends on an LCD STOP** taken before its GoTo or its return, as the automatic alignment
  does (the Drive's STOP count since the run began).
- **A phone STOP during a step move leaves tracking off.** `:Q#` while an RA/DEC step or fine move runs (`:XCM`,
  `:MXr`/`:MXd`, the LCD's Adjust) now ends idle with no catch-up, as the LCD's STOP, and so does one during a move
  begun from idle (a GoTo or Go home from idle, a jog or step inside it, which would otherwise have started tracking on
  arrival);
  a GoTo or hold move begun while tracking keeps the old rule (tracking comes back).
- **A step move or jog during a GoTo started from idle no longer ends idle**: the GoTo still starts tracking on arrival.
- **LCD: the menu's lock tags fit in French and Spanish** (`(orig.)`). Turkish "Burayi takip et" keeps its label and
  shows no tag (none fits beside it); the Point row below carries them.
- **A late hold-pad release from one phone no longer stops another phone's newer AZ/ALT hold run** on the same axis:
  the Link drops a release (`:XSQ`) of a run another client owns or is starting. A phone's own release still goes out
  while its start is in flight (a quick tap over another phone's run could leave the axis running to its limit), one
  held back by another phone's start goes out after it when that start does not begin, and a start with no clear
  answer is stopped at once (press again). The same phone reconnected on another socket (a WiFi blip) still stops its
  own run with the release it re-sends.
- **A Drive reset between the Link's date and time** (`:SC`, `:SL`) no longer leaves the date unset: both go again.
- **LCD: a knob click in the same moment as the Link's first status** only ends Connecting to Link (it opened the SET
  DATE editor).
- **LCD: SET SITE on a board that never stored a site** opens both editors on their first field, so two clicks no longer
  confirm the 45N/100E default.
- **LCD: a screen saver ended by motion** (a phone or Stellarium move) returns to the status screen, as a wake by input.
- Stellarium Mobile Plus can connect on TCP :4030: it opens with the Celestron probe `Ka`, which the Link used to refuse
  as a non-LX200 first byte (so it closed the connection). `K` now passes the stream-start check (no HTTP method starts
  with it); the framer drops the probe unanswered and the app's `#` and ACK go through as before.
- The imaging calculator recounts the object list when Bortle, a custom SQM, the optics, the camera or an eyepiece is
  changed (it waited for Calculate before).
- After the GPS hop the Setup confirmation card says when the phone gave no elevation, and Apply then clears the
  elevation stored from an earlier site instead of keeping it.

## [v0.22.0] - 2026-12-21

Stable release of v0.22.0-beta.21: the same firmware and phone page, see the v0.22.0-beta.1 to v0.22.0-beta.21 sections
(everything since v0.20.0). Update with Settings > Update > Update all, which installs the Drive first and then the Link.
Known open items from the 2026-12-21 bench: live view fps on a phone not re-measured after the memory fixes, and the
items listed under Fixes in BACKLOG.md.

## [v0.22.0-beta.21] - 2026-12-21

### Changed

- The Temperatures chart (Settings > Camera) shows the last 6 h by date and time, also across a reboot: `GET /api/temps`
  now returns 360 one-minute slots ending at the current UTC minute (`step`, `now`, `chip`, `cam`; `null` = nothing in
  that minute, so a power-off is a gap), the Link takes the earlier rows back from the card's `TEMP_<yyyymmdd>.csv` after
  a boot, and samples taken before the clock was set get their time when it arrives. The axis labels carry the date when
  the window crosses local midnight. With no clock the card says it waits for it.

### Fixed

- With the camera in live view after its first job the Link's card stopped working (`sdmmc allocate_dma_buf: not enough
  mem`: file lists, downloads, the temperature log, session starts) and the live stream and page loads stalled: the live
  view kept a 16 KB DMA buffer of its own beside the idle RAW DMA reserve, leaving 1-3 KB of DMA-capable RAM. It now
  uses the reserve's block in place (about 16 KB more free with the camera on), the temperature log's queue and lock
  live in PSRAM, and the `heap` lines and the console's `status` show the largest DMA-capable block (`DMA`). For an
  outbound HTTPS session (update check or download, catalog fetch) the live view goes down and its block is lent to the
  session, then comes back; a phone watching the live view sees its stream end and gets it back after the session (not
  while autofocus runs); the live view comes back only once the reserve's block is taken back (after a boot update
  check every RAW job failed "lowmem"), and a lost block is logged with what sits in it; the HTTPS task's lwIP
  semaphore is made before the block is lent, so it no longer pins the block during the session.
- Master and frame downloads were cut part way (more often during a session) with nothing in the log: every card
  read into a PSRAM buffer made the SD driver allocate up to 8 KB of internal DMA RAM, which competed with WiFi's send
  buffers. The driver now bounces through one fixed 2 KB block, and a cut download logs which side failed, its errno,
  the bytes sent and the heap.
- During an HTTPS session's live view pause: camera settings sent meanwhile are kept, a re-stack started meanwhile is
  waited for before the live view comes back, and autofocus stops a catalog build (its frames are the live view's).
  A star catalog build no longer refuses "memory" when the live view holds the RAW DMA reserve it would lend. The temperature chart's
  earlier samples are read from the card again after a failed read.

## [v0.22.0-beta.20] - 2026-12-21

### Added

- Temperature log on the Link (firmware part): every 10 s the ESP32 chip and the camera's NTC are sampled; the last 6 h
  are kept in RAM and served by `GET /api/temps` (JSON of one-minute means, 360 points, oldest first, `null` = no camera
  reading), and every 10 s sample is
  appended to `/OAFE/LOGS/TEMP_<yyyymmdd>.csv` on the card (UTC date; `TEMP_NODATE.csv` with no clock; columns
  `utc,uptime_s,chip_c,camera_c`), listed and downloadable through the files API. Going back to beta.19 or older makes that
  Link treat `/OAFE/LOGS` as a foreign folder (the phone then offers Format or Use anyway) only on a card without the
  `/OAFE/LAYOUT` marker; a marked card (every card the Link has initialised) skips that check.
- A stack's FITS carries `CCD-TEMP` (the median of its frames' sensor readings, one decimal; a stack with a one-block
  header grows to two blocks for it) and its JPEG the EXIF Temperature tag with the same value, so the camera's
  temperature shows in Siril and in photo apps. No camera reading: neither is written.
- Temperatures card (Settings > Camera): the chip and the camera over the last 6 h as a chart, with now, min and max,
  and a link to today's CSV; the SD browser lists `/OAFE/LOGS`.

### Fixed

- The Link's WiFi no longer stalls while the camera is on: the camera driver's task runs on the other core than WiFi
  and the network stack, so the page answers and live view keeps its rate (was 60-100 % packet loss and a frozen live
  view at times). The live view also captures nothing while nobody watches (it filled PSRAM continuously before).
- Start session, Make the dark now, the sky test, Measure sky and autofocus no longer fail "camera not ready" when
  started from the Camera page in Frame mode: the Link answered "off" for the Frame loop before the live view was back,
  and the start came in between. Such a start now waits for the live view; Measure sky moves the mount, and autofocus
  the focuser, only once the camera is back (else "camera not ready" before any move). Watcher pages never restarted
  the loop.
- A dark check that gets no answer no longer starts a Frame preset session without a dark, unannounced: the page says
  the check failed and offers Make the dark now, Later or Skip.
- A tool (no `Origin`) can keep a Frame loop it started: its `GET /api/cam/frame?run=` renews the lease when it sends
  `X-OAFE-Tool: 1` (the loop stopped after 15 s before).

### Changed

- Camera page: Start says what it starts ("Start: 10 s, x2, 20 frames"), the session card sits right under the camera
  view, and the autofocus hint is one line (the rest behind its ?).
- Wiring: camera ribbon length tested on the bench; 15 cm (extension included) works, 35 cm does not.

## [v0.22.0-beta.19] - 2026-12-20

### Added
- **Pointing model (m25; not bench-tested).** Every good plate solve while the mount tracks adds a point, and the Link
  fits six small mount errors from them (index offsets, cone, non-perpendicularity, polar error) and gives them to the
  Drive, which corrects every GoTo, from the phone, the LCD or Stellarium. After a few solves, GoTos land closer to the
  middle of the frame and Centre on target needs fewer rounds. The Adjust > Align tab has a Pointing model card (state,
  points, terms, error before and after, Off, On, Clear). The model belongs to the camera position (eyepiece or finder),
  lives in RAM only, and is cleared by any change of the mount's geometry (a Sync, Set home, the clock or site, steps,
  an ALT/AZ move) but not by STOP. With points on one pier side only, that side is corrected until the other has points.
  The phone, LCD and Stellarium read the corrected position, so it jumps when the model loads or clears.

## [v0.22.0-beta.18] - 2026-12-20

### Changed
- **Southern sites (m24; host-simulated, untested on a real mount: please report).** The automatic alignment's true-home
  stage (Go home, DEC 20 deg off the pole, a solve, `:XHS`) and Set home from a solve now run at southern sites too; the
  stage is no longer skipped and the Drive no longer refuses with result `5` there. A host simulation of the mount in
  both hemispheres found and fixed the Drive's southern rules. For every southern GoTo this changes the flip side and
  the tracking room: the home reference is LST - 6 h (was LST + 6 h, 12 h off), and the flip window, the RA tracking
  limit and the ring ends of a step move are the same as the north's instead of mirrored, so a GoTo no longer leaves
  almost no tracking before the ring end. Northern behaviour is unchanged (pinned by the simulation). Known and left:
  `:Me` and the RA + pad move west at southern sites, and their jog limits are off by twice the tracked hours there
  (after 3 h of tracking, holding RA + aims about 6 h past the ring end: keep a hand on STOP); the POI menu and the
  target-info query keep the old sign.

## [v0.22.0-beta.17] - 2026-12-20

### Fixed
- **GoTo after a long track no longer turns RA past the ring end (safety).** After tracking for a while (hours since
  Set home or Go home), a GoTo to a target about 6 h or more west of the meridian (for example a galaxy low in the
  north-west, high declination) could make the Drive turn RA almost a whole extra turn, ~28 h of RA at full slew speed, through the
  ring's end. Upstream OAT's meridian flip counted the tracked hours in its side choice but not in the step target. The
  GoTo now takes the right side; the flip limits (`raliml`, `ralimr`) count only within 12 h minus `raphys` to `raphys`,
  so a ring end set below a flip limit flips the GoTo instead of driving or refusing it. A target no side can reach (a
  ring end under 6 h) is refused before anything moves: `:MS` answers `1Invalid target#`, the LCD beeps and shows
  "Past the limit".

## [v0.22.0-beta.16] - 2026-12-20

### Changed
- **Camera page top.** The Start session shortcut moved from the target line to its own row under Frame / Live, beside
  Frame / Live's help button, so the target line keeps its room for Change in Point.

## [v0.22.0-beta.15] - 2026-12-20

### Changed
- **Phone first screen (375x812).** Adjust: the Home buttons (Go home, Set home for all) sit side by side right under the Step / Hold / Align tabs, and the Hold pad is a little smaller to make room; Align: Solve and sync here sits right under Start automatic alignment; Camera: Keep centred sits beside Centre on target, and a Start session shortcut at the top (next to the target) starts the session like the Imaging session card's button.

## [v0.22.0-beta.14] - 2026-12-20

### Added
- **Moon sessions (m23; built, not bench-tested).** **Moon (x1)** is a new entry in the Camera page's Frame preset picker,
  with 50 or 100 shots (kept apart from the 10 / 20 of other sessions). After the 60 s settle the Link meters the disc at gain x1 in
  milliseconds (up to four probes, 0.28 to 72.8 ms in whole sensor lines), locks the exposure and shoots binned RAW frames.
  You centre the Moon yourself (Adjust, Frame loop): a missing Moon, one touching the frame edge or one over 85 % of the
  field is refused with a reason before anything is written, and the entry is greyed out on the phone when the optics'
  field is under 40'. A frame without the whole disc is dropped before its save (ten in a row end the run); the rest are
  aligned on the disc's centroid (live and in **Stack again**) and stacked by a plain mean with a Moon look for the JPEG.
  No dark frames, no sky meter, no guiding or dither, and the mount never moves; each frame's sharpness goes into
  session.txt for a later best-frames re-stack. Run names `MOON_<exposure>s_x1_n<count>_<time>`; the exposure text has
  five decimals below 10 ms only. Text in five languages; wiki Camera and Imaging > The Moon.

## [v0.22.0-beta.13] - 2026-12-20

### Added
- **Measure sky, the phone side (m27).** Camera page › Measure sky: one button for the standard zenith sky value (the
  mount goes near the zenith, one frame, m18's measurement, back to the target or home), with the step, the result in the
  session's words and the reason written under the button when it is off (another phone controls, a job runs, parked,
  no clock, site, home or star catalog). The run's lease is renewed by reading its status, as the alignment's jobs do.
  The Images page lists a night's zenith values (`SKY.txt`); a value measured before a failed return stays shown beside
  the failure. Five languages; wiki Camera and Imaging › Measure sky.
- **Measure sky, the Link side (m27).** `POST/GET /api/sky/zenith`: a solve-task run (controlling phone, lease) that
  checks the zenith (hour angle -0.3 h, DEC = latitude) against the RA ring, goes there (also from idle), takes one
  binned frame at the longest Frame preset of x4 or less with the session's master dark and k fit, kept in memory only
  (no file, pointing or time on the card), measures it with m18's photometry (30 s budget), appends the result to
  `OAFE/NIGHTS/<night>/SKY.txt` (altitude by the location mode) and goes back to the tracked target with a Centre, or
  home, each GoTo waiting up to 180 s. No master dark: refused with `nodark` before any move. Arriving idle within 1° of
  the zenith (the Drive did not start tracking): no frame (`notrack`), the mount still goes back, no Centre while idle;
  farther, as a STOP. Any STOP, a client's move or a lapsed lease ends it where the mount is. The card check takes `SKY.txt` as the Link's, and the phone may read it.

## [v0.22.0-beta.12] - 2026-12-20

### Added
- **Sky test (m21; built, not bench-tested).** A standard test on one fixed field near the pole (NPS1, RA 12h40m
  Dec +89°): Camera page › Sky test, Short (10 x 10 s at x2, the standard) or Long (six presets). The card checks the
  rig, asks the location for this test (Latitude only by default), offers the missing master darks, moves to the field
  and centres; then the Link shoots on its own with guiding off, and repeats a short test once when its stack has too
  few stars. The phone measures each stack in a Worker (the docked STOP stays live), the controlling phone writes the
  result into the run's text, and tests not measured yet are offered at the next page open. Limit and sky brightness
  are also given at the zenith (an estimated 0.25 mag per airmass; the airmass follows the test's location choice).
  Five languages; wiki Camera and Imaging › Sky test. The test is versioned `oafe-bench 1` (a `BENCHVER` card in its
  frames, stacks and EXIF, `meth=` in its `bench:` line, `benchver` in the compare page's records, which match test
  results within one version only).

## [v0.22.0-beta.11] - 2026-12-20

### Added
- **What your optics can reach (m22; built, not bench-tested: every figure is an estimate, "estimate, ±1.5 mag", until a
  clear night measures the constants).** On Point, **Only what this optics can show** hides the catalog objects the active
  optics preset cannot reach from the site's sky (signal to noise 10 within 999 frames), and **Tonight** and **Next 5
  nights** list what stands above 30° in full darkness, the Moon included, each with a **ready-made session**: the Frame
  preset picked from your list (the longest x2 pair; an open cluster the shortest x2 pair x 10 frames), frames, shooting
  and total time, its dark, and hints for a run that may need a meridian flip or is longer than the object's night (a plan
  over 3 h is capped, with the SNR it reaches). The reach model is the calculator's (`pages/reach.js`, copied byte for byte
  to `app/reach.js`) and runs on the phone. **Sky (SQM)** is set per phone (16.0 to 22.5, default 20.5) and the sky meter's
  newest value is offered, never applied unasked. **Start <object> ready-made** is on the Arrived card after GO and the first
  option of the Camera page's Frame preset picker: it starts a Custom session (dither on over 20 frames, the dark box first when a pair has
  no master, a plan larger than the card's free space shortened after a question). The star chart marks the
  reachable objects, and its **Wide** shows 10°. Text in five languages; Turkish says "mag".
- **`objects.bin` version 2** (the minor axis and OpenNGC's SurfBr; about 390 KB) and `GET /api/objects?raw=1` (the whole
  file with the catalog's SHA-256 as ETag, 304 on a matching `If-None-Match`); `/api/stars?wide=1` goes to 10°. A catalog
  built by an older Link still searches; **rebuild it once** (Settings > SD card) for the filter and the lists.

### Changed
- The default Frame presets are six pairs: `10x2,10x4,20x2,20x4,25x2,25x4` (a stored list is kept; clear it once on a Link
  that should take the new default). Point's coordinates fold into a section above the catalog.
- Docs: the wiki's phone screenshots show the screen as the phone shows it, with as many further screens as a long page
  needs (`web-<name>-2.png`, ...; the Compare page's phone shots likewise); `tools/wiki_shots` also writes a report of the
  controls below the first screen.

## [v0.22.0-beta.10] - 2026-12-20

### Added
- **Compare page benchmark (m17; built, not bench-tested).** The compare page measures FITS images in the browser (stars,
  FWHM, background, noise, star SNR, the limit at SNR 5 in ADU/s, in magnitudes with the Link's `SKYZP`) and has three
  views: Measures, and a Benchmark that sets an image beside images of a similar rig and sky (my rig against the others,
  best exposure x gain, another rig normalised; across gains and rigs the limit is in magnitudes where the image has
  them, else ADU/s divided by the gain). A file without optics cards gets a small form. A measurement record
  holds no site value, no pointing and no time. Text in five languages; wiki page Compare Images.
- **Keep on this device** (off by default): stores the opened files unchanged and their records in the browser's
  IndexedDB, with a Keep or Delete dialog on the next visit (Keep opens the kept images again) and a Stored data panel. Without it nothing is stored, as
  before; nothing is ever uploaded. `pages/bench/index.json` (empty) is the future shared image list.

## [v0.22.0-beta.9] - 2026-12-20

### Added
- **Sky brightness (m18; built, not bench-tested: every number is a model until a clear night checks it).** At the end of
  each light session the Link solves the last light frame (up to three frames back when it is clouded or trailed),
  fits the camera's zero point on the matched Tycho stars (forced aperture photometry at the catalog positions) and turns
  the sky around them into mag/arcsec² (SQM). It goes into the stack FITS (`SKYMAG`, `SKYZP`, `SKYNSTAR`, `SKYRMS`,
  `SKYALT` and `SKYALTB` or only `SKYALTB`, `SKYFLAG`, `SKYERR`, `SKYMETH` = `oafe-sky 1`), the stack JPEG's EXIF comment and a `sky:` line
  of session.txt, which a re-stack copies. Flags: Moon up, twilight, `floor` (a lower bound under a dark sky). It needs a
  master dark (none: `SKYERR=nodark`, the zero point is still written) and at least 8 usable stars (often missing at
  12.5 mm and shorter). A failed measurement never fails or delays a session beyond the measurement. The altitude is
  `SKYALT` (whole degrees) only with Location in images on Exact, else only the 10-degree band `SKYALTB` (Latitude
  only too: a whole altitude with the latitude, time and pointing would give the longitude back). The solver is busy for
  a few seconds (up to 30 s in all) at each light session's end (a phone solve then answers busy).
- **Optics as separate values** in light frames and stacks (FITS and EXIF comment): `TELFOCAL`, `EYEPFL`, `EYEPAFOV`,
  `BARLOW`, `CAMLENS`, `CAMPOS` (`FOCALLEN`, `APTDIA` and `INSTRUME` stay). The phone page notes an afocal preset whose
  camera lens is still the default 3.6 mm until the camera form is saved once.
- **Phone and Pages:** the Images page shows each session's SQM (flags in words, or why there is none) with a link that
  opens the Pages calculator with `?sky=<sqm>` (`&floor=1` for a lower bound): the calculator fills the sky field and
  marks it as measured, or as "at least" for a lower bound. Wiki:
  Images and sessions (Sky brightness, the new cards).

### Changed
- Light frames and stacks have **two FITS header blocks** (72 cards); every reader on the Link finds the data through one
  helper, masters and dark runs stay one block. The EXIF comment grew (240 to 512 characters). **A downgrade below this
  version** re-stacks a session made with it wrongly (the older Link reads one header block: every frame shifted, wrong
  colours): do not re-stack such sessions on an older Link. It also drops the new cards on the next stack and ignores the
  `sky:` line of session.txt.

## [v0.22.0-beta.8] - 2026-12-19

### Added
- **Compare page** (m16, GitHub Pages `compare.html`; built, not bench-tested): opens up to 8 FITS and JPEG files (the
  Link's, or FITS from any software) side by side in the browser, nothing uploaded or stored: one zoom and pixel probe
  (value, background, noise per image), a linked or separate stretch, blink, a header table with Copy as text, Bayer
  override and flip; the site's location is never shown. Five languages, linked from the calculator and explainer, cached
  by the Pages service worker when the page is first opened, so it works offline after one online visit; wiki page Compare Images.

### Docs
- Supply sense (wiring and the wiki): a 1 % error on R_bot moves the reading by about 0.25-0.3 V (1.2-1.5 V for a 5 %
  part), not 0.4 V.

## [v0.22.0-beta.7] - 2026-12-19

### Changed
- **Camera temperature sensor is On by default** (a Link that stored no setting; a stored On or Off is kept), made safe for
  boards with no NTC: each read first probes GPIO2 with the chip's internal pull-down (a floating pin or an LED reads
  near 0 V: no sensor), and a reading is used only after 15 in a row (30 s) within 2 °C, in -25 to +60 °C, with no step
  over 3 °C. Until then the Camera page shows "--" and darks stay `notemp`. Not bench-tested.

## [v0.22.0-beta.6] - 2026-12-19

### Added
- **Camera temperature sensor** (m14; built, not bench-tested): an NTC on GPIO2 of the camera module (MF52-10K, 10 kΩ
  divider, 100 nF), read by the Link every 2 s; Off by default, switched on with its B, R25 and divider values in
  Settings > Camera. An open NTC (a node at 3050 mV or more) is "no reading", never cold; the range is about -23 °C to
  +60 °C.
- **Master darks keyed by the camera temperature.** Dark runs name their master by the median reading in 5 °C steps
  (`..._t5.fits`); a light session subtracts the master of its own step, else the nearest within 10 °C (the colder on a
  tie), else the `notemp` one, else none, from one function used by every subtraction (the calibration, the stack and
  a re-stack, `/api/files`); Create dark frames skips a pair only for its own step's master. Every frame carries `CCD-TEMP`; session.txt gets the readings, the step and the gap to the master used.
  With the sensor Off nothing changes.
- **Phone page**: the camera's temperature on the Camera page, the sensor's settings, the temperature step on each master
  in the dark library, and a dark advice that names the step and the master used (five languages).

### Docs
- Wiring and the wiki Hardware page: the camera temperature sensor's parts, the drilled-heatsink mounting, the range and
  the redrawn `wiring-temp-sensor` picture with the table of readings; the wiki's dark frames, master darks, glossary and
  settings pages describe the temperature steps.
- Wiring and the wiki Hardware page: an optional power hold-up stage (Schottky D1 and a 2200-4700 uF C1 on the 15 V rail,
  optional TVS and inrush NTC), the Mini-360 input capacitor C2 and alternatives for its output capacitors, with a new
  picture (`wiring-power-holdup`); not bench-tested.

## [v0.22.0-beta.5] - 2026-12-13

### Added
- `tools/sync_wiki.py`: copies `docs/wiki` to the GitHub wiki (leak scan first, commits as the GitHub noreply address);
  `tools/sign_release.py publish <tag>` publishes a release and then updates the wiki, so the wiki follows every release.
- **Wiring pictures on the wiki's Hardware page**: breadboard-style pictures of the system, the Robin E3, the link
  cable (with the USB-C contacts), the camera module's power, the focus motor, the supply sense plug and the planned
  camera temperature sensor, drawn by `tools/wiring_diagrams/diagrams.py` (stdlib) from the pins in `docs/wiring.md`; a
  test keeps its pin tables and the committed pictures in step with `docs/wiring.md`. The parts list gets a quantity
  column and the temperature sensor's parts (planned, read on GPIO2, not by the firmware yet).
- **Pages: Moon, camera profiles, sky presets and a session planner** (m13).
  - The reach model counts the Moon's light (Krisciunas & Schaefer 1991: phase, the Moon's altitude, its distance from
    the target, the target's altitude) in `pages/reach.js` and `reach_estimate.py` alike; the cross-check test covers
    new and full Moon, near and far.
  - Session planner on the calculator: pick an object, a start time, a frame length (up to the camera's longest) and a
    count; it shows altitude, Moon and sky through the session, SNR per frame and stacked, total time and the frames
    not worth it.
  - Camera profiles (one table; the OV5640 by default, or custom), an editable throughput (25 %, an estimate), sky
    presets (Bortle 1-9 with SQM, or a custom SQM) and eyepieces each with their own apparent field and name.
  - The explainer is rewritten in plain words in all five languages, and every number and figure follows the
    eyepiece, Barlow, telescope and camera picked at its top (the calculator's stored rig). New sections: throughput,
    how dark your sky is, the Moon, and why removing sky glow leaves its noise.
  - The GPS location hop (`loc.html`) speaks all five languages, picked from the browser; what it sends is unchanged.
- **Pages: plan for any date, the Moon in the counts** (m13b).
  - The calculator's date is a "Plan for this date" control (Today button; kept for the browser tab only) driving the
    night, the object list, the session planner and the year scan.
  - The night and year counts include the Moon: an object's frames are taken under the Moon's light averaged over
    the time it is up in the dark (`pages/reach.js` and `reach_estimate.py` alike; Moon down gives the moonless counts
    exactly). The year counts an object on any weekly night it fits under that night's Moon.
  - A year table by month: the darkest night (most dark hours without the Moon), the Moon's lit share, the dark hours
    without it and the most objects reached; a row plans that night. The object list's "best month" became the best
    night for that object, Moon included.

### Fixed
- Pages calculator: with one Barlow in the list only that Barlow's rows showed (no "none"), and an empty list or
  "2x" was refused. "None" is now always in the table, as on the Link; the list holds the others. A stored rig from
  before is moved to the new form (old eyepieces get the old shared field, marked assumed).

## [v0.22.0-beta.4] - 2026-12-11

### Added
- **One controlling phone** (m12, `plans/m12-prime-phone/design.md`).
  - The first phone to open the page controls the mount; the Link keeps it in NVS. Other phones watch: they get
    status, images and the card, and STOP always works (`POST /api/stop` when they have no socket).
  - Everything else from a watcher is refused: `409 notprime` on POSTs, `1Not in control#` and its kin for LX200,
    with no side effects.
  - **Take control** asks the controlling phone (Keep control / Hand over). With no answer, control moves after 30 s,
    or at once if that phone has no page open.
  - Each Stellarium move or Sync shows on the controlling phone's page, with STOP.
  - Not gated: tools without `Origin`, TCP :4030, the USB console (`prime` / `prime clear`), the signed `/update`
    upload and the Drive LCD.
  - The phone id is kept per page address (`localStorage` `oae-pid`).
  - Five languages, wiki "One controlling phone".
- **Imaging calculator and explainer on the GitHub Pages site** (`pages/calc.html`, `pages/explain.html`): enter the
  telescope, eyepieces, Barlows, camera, sky and site (or the browser's location) and see per eyepiece x Barlow the
  field, pixel scale, light kept and the reachable galaxies, nebulae and clusters tonight and over the year, plus a
  searchable object list with faint / clear / good frame counts (total time), hours up in the dark and the best month.
  The explainer covers surface brightness, exit pupil, read noise, gain, darks and the site. Five languages
  (`pages/lang/`, checked by `tools/check_app_text.py`), offline from the second visit; numbers labelled as estimates until a
  calibrated sky session. Linked from Settings > Optics.
- `pages/reach.js`: the reach model of `firmware/link/tools/reach_estimate.py` in JS, kept equal by
  `tools/tests/test_pages_reach.py` (node).
- `tools/make_pages_ngc.py`: the calculator's reduced OpenNGC table (CC BY-SA 4.0), built by `pages.yml` for the Pages
  site only, never committed or released.

- **Dithering between session frames** (a session option, off by default; Camera page: "Dither between frames", five
  languages): after every 3rd frame the guider's setpoint moves to the next point of a Halton pattern within +-12 sensor
  px (+-6 file px), carried by that frame's own correction pulse, so the sensor's hot pixels land on different sky; the
  frame exposed during the move is dropped and the next waits for the pulse plus a 2 s settle, then becomes the
  guider's reference as measured (a move cut short by DEC backlash is no error). Needs guiding; never for
  dark runs or the master prep. `"dither":true` in `POST /api/cam/session`; session.txt `dither=on` and a summary line.
- **Recalibrate hint**: after every plate solve the Link compares the camera's angle with the position's guide
  calibration; turned by more than 10 deg (or upside down) since the first solve after the calibration, the Guiding card
  and Settings > Camera say "the camera turned since: calibrate again" (`"rotated"` in `GET /api/guide` cals). Solves
  more than 60 deg from the equator say nothing (the RA axis there carries the polar error). A hint only.
- On-device self-test: `GET /api/guide` and its refusals (`start`, out-of-range settings, another origin) and a STOP.
### Changed
- Guiding: the RA rates follow cos(DEC): each calibration keeps the mount's DEC it was made at (its own NVS key
  `gdCalX` beside the unchanged `GDE2` record, so a downgrade keeps the calibrations; one from v0.21 has no DEC: no
  rescale for it) and guiding scales the RA rates to the DEC now
  (each held at 60 deg, as PHD2), read from the Link's `:GD#`, which it now sends after each `:XU#` while guiding runs
  or calibrates too (before: only while a page showed the mount); `"dec"` in `GET /api/guide` cals.
- Guiding: the finder's guide loop and its calibrations use the sensor's 1280x960 centre window at full resolution
  with two 1.2 MB buffers (a frame every exposure, was every other one; a quarter of the star search); a window that
  does not start falls back to the whole frame. The eyepiece (narrow field), the Frame loop and plate solves keep the
  whole frame.
- Guide calibration: the first South pulse is 9.999 s (was 5 s), so a DEC backlash up to ~10 s is measured; the drift
  taken off it follows the frames' times. **Use as DEC backlash** says "over" only at that ceiling (a real 5 s
  reading is no longer flagged).
- `reach_estimate.py` needs no numpy any more and uses the Link's 26 s frame limit (was 50 s).

### Fixed
- `tools/oafe_console.py` on Linux: the port opens with RTS lowered before DTR (pyserial lowered DTR first, after the
  kernel had raised both, and RTS high with DTR low is the ESP32-S3's USB reset), so opening the console should no
  longer reset the Link. Not yet confirmed on the bench.
- A re-stack that finds no RAW DMA reserve to borrow claims it while it allocates its own card buffer, so the Link's
  retake of a lost reserve can no longer land in the hole that buffer needed (the re-stack then failed `lowmem`).

## [v0.22.0-beta.3] - 2026-12-11

### Added
- Link `core/Exif`: the EXIF block (APP1) for the stack JPEG, built from the same header fields as the stack FITS:
  target, stack count and pointing in the description, telescope and optics as make and model, software, the date in
  UTC, exposure, ISO (100 x gain), effective focal length, the other FITS cards as text in the user comment, and GPS
  tags only when the header carries a site (host test parses it back).
- **The stacked JPEG carries EXIF** (date, exposure, ISO, focal length, telescope and optics, target): photo apps and
  galleries show what it is. The APP1 block replaces the JFIF block right after the start of the file, as camera JPEGs
  do; the Frame preview stays plain JFIF.
- Link location setting in the camera settings (`"location"` in `/api/optics`): Off (the default), Fuzzy (whole
  degrees, about 100 km), Latitude only or Exact. It decides how much of the Drive's site the images carry; with Off
  they carry none. The optics are stored as `OPT5`; a Link updated from `OPT4` keeps its optics with Location Off.
- Phone page, Settings > Optics > Camera: **Location in images** (Off, Fuzzy, Latitude only, Exact), saved at once, in
  five languages; wiki Camera and Imaging, Images and Sessions (what the FITS and the JPEG say about themselves) and the
  Field Reference updated.
- Light frames and stacks: the pointing in `OBJCTRA` / `OBJCTDEC` (the mount's position at the start, precessed to
  J2000; needs a page showing the mount and a known start time) and, as the location setting allows, the site in
  `SITELAT` / `SITELONG`; the stack JPEG's EXIF gets the same (pointing in the description, GPS tags for the site). The
  Link reads the Drive's latitude (`:Gt#`) right after its longitude. A re-stack keeps frame 1's pointing and narrows
  its site to today's setting.
- Session text: `start_local` / `end_local` (the page now sends its UTC offset), `target_name` (the common name, e.g.
  Orion Nebula), `camera` (eyepiece or finder), `drive` (the Drive's version), `site_lat` / `site_lon` (by the location
  setting), and at the end `guide_rms` (RA/Dec/total arcsec over the guider's last corrections, `guide_rms_n`) and the
  saturation summary `sat_max_pct` / `sat_frames`. `site_lon` now follows the location setting too (it was written
  whenever the Drive had a site), and so does `night_noon_utc` (12:00 UTC minus the longitude): with a site it is written
  only when the setting lets the longitude out, from that longitude (Fuzzy: whole degrees).
- Camera page, Frame: the target's distance from centre on every frame ("0.6′ from centre"). The last Centre on target
  (the page's or the automatic one after a GoTo) puts the target on its solved frame and each later frame's stars
  carry it along, so a nudge, guiding or drift shows at once; hidden after another GoTo or Sync, with other optics, or
  when a frame's stars do not match the solved one. Before, only the last solve's offset showed, stale after any move.
- Camera page at the finder (Guide view): the frame's brightest star in a box with its signal-to-noise ratio
  (`/api/cam/frame` `"star"`, `"dist"`).
- Camera page: autofocus (the Adjust card, now on both pages; eyepiece, with the focuser on the Link). The view goes to
  Live for the run. Its hint names where manual exposure is now (Camera, Live, View settings; it said Camera >
  Advanced).

- Phone page, Images: a **Dark runs** group below the master darks lists the dark runs beside them (newest first, date
  and time on each line). A run whose master dark is on the card offers **Delete RAW** (its folder: frames, text and
  preview; the master stays); one without a master says so before a delete. Every session and dark run with its frames
  gets **Stack again** (`POST /api/cam/stack`): a light session made before its dark gets the dark, a dark run makes its
  master (a whole run's). Five languages; wiki Images and Sessions (Dark runs, Stack again), Camera and Imaging (Dark frames).
- Link `GET /api/images?group=darkruns` without a night pages `OAFE/DARKS/RUNS`; each dark run item says `"master"`
  (its exposure and gain's master dark is on the card).
### Changed
- FITS headers, room for the pointing and the site (one 2880-byte block): the 16-bit frames leave out `BSCALE` (the
  default 1) and `DATAMIN`; the stack leaves out the JPEG white balance `HISTORY` card (the session text keeps the line).
- Settings pages: the long explanations (location, motor settings, driver check, saved hotspots, star catalog build,
  phone icon) moved from open paragraphs into the "?" sheets of their buttons and headings; the Tycho-2 credit stays
  visible under the catalog.
- Phone page, choice sheets: the phone's Back gesture closes an open sheet (it owns one history entry), typing a name
  jumps to the next row starting with it, and a choice button that is busy (language loading) keeps keyboard focus.
- Phone Adjust and Align: the autofocus curve's "?" rides on the state line instead of a line of its own, and the Solve
  card says where Use measured is (Camera and focus settings) whenever the solve offers it.
- Update page: the `older` refusal reads "not newer than the installed version" (it also fires when the Drive is the part
  that is ahead), and the banner's Update all says "Link busy" instead of nothing when the release lookup is refused.
- Align readiness list: Start tracking does nothing for 2.5 s after a STOP, like the mount bar's start (a panic second
  tap starts nothing).
- `tools/wiki_shots/serve.py`: the mock models more of POST `/api/optics` (scalar settings, Use measured, preset naming,
  removal, clear).
- Link polar alignment counts refraction: each solve is lifted to where the camera points before the axis is worked
  out (frames low in the sky biased it by up to ~2'), and the ALT/AZ errors are against the refracted pole (about 1'
  above the true pole at 45 deg latitude), where the sky near the pole appears to turn. A run near the pole now ends
  about that 1' higher than before.
- **The stacked JPEG looks like the stack, not like its preview.** The stretch is now measured on the full-size image:
  black at -2.8 sigma of the sky's noise, the background at 12 % grey, white at the 99.99 % point. Before, it came from a
  4x4-binned preview, which made the noise about 7x stronger and clipped star cores flat. Hot pixels the calibration
  missed are replaced by their same-colour neighbours' median instead of turning into red, green or blue dots: a
  pixel (or a pair) brighter than all but one of its 8 neighbours by 4 sigma, unless the photosites beside it are lit too
  (a star's core), and a dark's holes the same way below. Without the holes fixed, the colour smoothing drew each one
  as a hollow coloured square (bench B6). A per-colour background model (48 px cells) takes out vignetting and
  glow. The colour is smoothed over about 10 x 10 pixels (per Bayer cell) on top of full-size brightness, and the JPEG
  stores it at half size (4:2:0), which also halves the encoding time. This is the result of
  `tools/stack_jpeg_proto.py`, with a hot-pixel rule that also catches holes and pairs and leaves star cores (the stack
  FITS is unchanged). Dark runs keep their hot pixels and gradient in the JPEG. The JPEG step reads the stack FITS three
  times, each read opening the file once and reading it in order. The white balance's clip level
  follows the bias on a dark-subtracted stack.
- `rejected_pct=` in session.txt and the FITS HISTORY counts only the sensor's valid area. It no longer includes the
  border (~9 % of the frame), so it reads lower than before for the same frames.

- Link: dark runs (Create dark frames, any dark session) are written to `OAFE/DARKS/RUNS/<run>/`, beside the master
  darks, instead of the night's `DARKRUNS` (a batch no longer has a night). An older card's `NIGHTS/<night>/DARKRUNS`
  stays where it is: the card check, the Images page, deletes and re-stacks still read it (no migration). The card
  check takes `DARKS/RUNS` into its layout scan and its cut-stack and unfinished-run rules.
- Link `POST /api/cam/darks {"check":true}` answers 202 `{"seq":n}` and the answer is read with `GET ?chk=n`.
### Fixed
- Link: a file kept open across card jobs (a catalog build's temp file and upload, an object search, a download) is
  no longer read or written after the card was pulled and quickly put back: the unmount leaves some file handles
  pointing at the card driver, so such a handle could reach a file of the new volume. The SD task records the mount
  each kept file was opened on; a read or write after a remount fails, and the close frees it without touching the
  new volume.
- Link: `cam off` typed on the console while the boot camera probe retries (3 x 2 s) ends the retries and leaves the
  camera off; before, the next retry still brought the camera up and it was turned off only after that.
- Link: `manifest.json` and the icon are never answered 503 while the page tasks are busy (a download, the Frame
  loop): the browser fetches them by itself and never asks again, so they go out at once from the server task (both
  under 2 KB, well within the socket's send buffer).
- Link: a card pulled and put back between two reads of a folder listing no longer lets the listing read the old
  volume's folder object: the SD task counts mounts (a format's remount too) and a listing stops when the count changed.
- Link: a catalog build (stars or objects) no longer waits "memory" forever on an idle Link. Its 18 KB task stack
  needed one internal block that size and the idle heap's largest is 11-14 KB, so the task never started, with no log
  line. The stack is in PSRAM now (the build never touches flash), its two 8 KB buffers go to PSRAM when
  internal RAM is short or taking them would leave a file's HTTPS session less than 24 KB, and a failed task start is
  logged. The HTTPS check (internal free plus the held RAW reserve
  of at least 24 KB) stays as it was.
- Link Frame loop: its end waits at most 2 s for a preview download (it waited up to 15 s, sized for an old 1 s send
  timeout, while a send now may stall 10 s at a time), so a slow phone no longer delays the next session; a download
  still running gets the previews and frees them when it ends. Before, a download still running at the next Frame loop
  lost its ~400 KB of previews until a reboot.
- Link RAW DMA reserve: a live view setup that finds a DMA block of its own now claims the reserve until the camera
  init has placed its buffer, so the loop's retake of a lost reserve cannot take the memory the init needs; a re-stack
  waits for an update check's loan to come back (its start counted the reserve) and takes a lost one again first.
- Link: an update or catalog check that starts while the live view restarts no longer frees the RAW DMA reserve under
  the camera init (the live view's DMA buffer could land in the hole and keep the reserve out until the live view
  ended); the check waits for the init (10 s at most, `heap reserve lend waited`).
- Automatic Centre after a GoTo: a GoTo from the phone or Stellarium that ends between two of the Link's once-a-second
  `:XU#` polls was missed (the Arrived card took it as arrived after 4 s); it now counts (the Drive's last target
  changed with one client move between two Tracking polls; a Sync never counts). An LCD GoTo that short is still
  missed. A GoTo that ended while a Centre ran gave no automatic Centre and no event; that Centre now ends (without
  the STOP its own move would owe: the mount already tracks at the new target) and the automatic one follows.
- The Frame loop no longer starts while autofocus runs (409 busy): its RAW frames would end the sweep.
- Link: the night rule's site read (`:Gg#`) no longer waits for the Link to be idle, only for a quiet arbiter and a
  Drive at rest, so its 5-minute recheck (an LCD longitude edit) and the read after a phone's `:Sg` also run while
  guiding, a session or a download runs; a Drive reset seen by its clock (date and time unset again) reads the site
  again, for a site set on the LCD before the new boot's first `:XU#` answer.
- Link, Own WiFi Auto: with a phone on the fallback access point, a session, download, catalog build or update that
  starts ends a running hotspot scan or join try at once (it only held back new ones; a try could cut a download for
  up to 10 s), not counted as a failed join; the one-minute scan gap stays. A focus run counts as motion for the WiFi
  rules too (it ends a scan or try as a mount move does).
- Link star chart: Barnard's Star gets its name on the chart. The IAU names now carry the proper motion of the fast
  movers (`make_star_names.py`: Barnard's Star, Proxima Centauri, Rigil Kentaurus, Toliman, Keid, Arcturus) and are
  matched at `stars.bin`'s epoch; the list's Barnard's Star row is its epoch-1991.25 position, moved to 2000 by the
  script.
- Link sessions: a run whose name is already taken on the card (two phones with skewed clocks, a clock stepping back)
  gets the next free clash suffix (`..._20261205213000-2`) instead of writing into the earlier run's folder and
  overwriting its frames and stack; a STACKED JPEG left by a raws-only delete counts as taken too.
- Link card check at mount: a run's stack FITS or JPEG `.part` that is the only copy (the stack's swap removed the old
  file and the rename failed or was cut) is put back instead of removed: a whole FITS part whose FITS is gone, a JPEG
  part whose JPEG is gone once the FITS swap was done. A stack cut while it encoded the JPEG keeps its whole FITS (the
  JPEG comes back with a re-stack); a dark run that made the master loses only its JPEG preview part. A part (a run's
  or a master's) whose header cannot be read at mount, or that cannot be renamed, is kept and counted as an error.
- Link re-stack: a stack whose run still holds the only copy of its stack FITS or JPEG as a `.part` (a failed swap,
  before the next mount's card check puts it back) is refused with `kept` instead of writing over that part or removing
  it; a stack now removes only the JPEG part it wrote itself.
- Link master darks: a dark run no longer replaces a master that only seemed missing. A card read error on the master
  (anything but "no such file") reads its header as usual and keeps it when the frame count says so; before, it
  counted as no master and was replaced whatever its count. "Create dark frames" counts such a pair as having its
  master. A master whose `.part` waits after a failed swap (the only copy until the next mount's card check puts it
  back) is not overwritten by the next run of the same pair: that run's stack goes to its own run folder.
- Link: a dark run's re-stack makes the master. It reads the run's bias back from its session text (`bias=`, the last
  one; a card value is checked) and writes it as `OAFEBIAS`, by the run's own replace rules and only from a whole run
  (a stopped pair's few frames never become a master); a master already there is replaced only by a run strictly newer
  than the one that made it (the master's `DATE-OBS`); before, a re-stack never
  replaced a master, so a dark run whose stack failed could not be repaired. A re-stack also keeps the run's date (frame
  1's `DATE-OBS`) in the stack FITS, a master and its `.txt`.
- Link: Delete RAW of a dark run (`POST /api/files {"delete":<run>,"raw":true}`) deletes only while the run's master
  dark is on the card (409 `nomaster` otherwise), and the page reloads the dark run lines after a master delete and
  the master darks after a dark run's Stack again, so a stale line can never delete the last copy of a pair's darks.
- Link dark checks: each phone's check gets its own answer (two phones read each other's before), and a check asked
  while another runs waits its turn instead of being refused (the page then started the light session without its dark
  box).
- Phone page: the dark offer after **Later** is no longer dropped when another session ends first (or a status with no
  id comes): only the end of the session this phone started answers it, and a dark check that gets no answer (409,
  timeout) is tried once more at the next status before the offer goes. Camera settings are refused between the pairs of a dark run too
  (they were only refused while a pair exposed).

## [v0.22.0-beta.2] - 2026-12-11

### Added
- USB console: `wifi add <name> <password>` (the page's saved-network list and rules; quotes for spaces, `""` for an open
  network; the password is never echoed or logged), `wifi forget <name>` and `ping [IPv4] [count]` (ICMP from the
  station, default the gateway, in its own task; min/avg/max/loss). `wifi join`/`forget` also take a quoted name.
  `tools/oafe_console.py` keeps the quotes of a `wifi add` one-shot call and asks for a missing password without echo.
- **Activity banner.** One strip above the mount bar lists what the Link runs (a session, dark frames, a stack, a Link or
  Drive update, Update all, the catalog build), a chip each with its progress; Stop asks first (Stop / Keep going) and is
  offered only while stopping is safe. New: `GET /api/jobs`, the `jobs` push topic and `POST /api/jobs/cancel {"kind"}`
  (`409 notnow` past the safe point): a Link update before its first image write, a Drive update until the Drive enters
  its loader, Update all in its Drive download, a catalog build while it downloads (its finished tile files are deleted),
  a re-stack. A stopped job's chip goes at the cancel's answer and the focus moves to another chip or the page
  title. The page's confirm box also keeps Tab inside it.

### Changed
- **Per-frame calibration and the master prep run faster, same results.** The hot loops no longer call the
  library for rounding, floor, min/max or a division per sample, the 8-neighbour medians use a sorting network, the
  frame high-pass sums in 16-bit integers, the near-star drop counts whole rows at once, the module is built at O2,
  and the watchdog yields come once per 100 ms of work instead of every 64 rows. Every output is byte-identical to the
  old path on the host test fixture and on the 2026-12-08 bench frames. On the Link (bench 2026-12-10, 20-frame
  sessions with a master): calibration 6.6 -> 3.0 s per frame, a frame every 8.2 -> 4.7 s at short exposures, the
  master prep 19.3 -> 11.8 s, a dark run's frame calibration 3.0 -> 1.2 s, the 20-frame stack 175 -> 142 s. The
  session and Create dark frames time estimates use the new times.
- **The calibration logs its step times.** Each frame's `calib frame` line (USB log and session text) now gives the
  milliseconds of each step (hp, k fits, star image, star search, near-star drop, sigma) and of the frame statistics;
  the master prep line gives its card reads, median and box times.

### Docs
- Troubleshooting: a Windows laptop may not list `OAFE-Link` for minutes.

### Fixed
- **Sessions failing `lowmem` after the boot update check.** When the Link's release check timed out its first
  connection, the error line it logged created the console's two write locks inside the camera's memory block, lent to
  the check at that moment; the block came back split and every session failed `lowmem` until a reboot. The same
  happened, at random, even after a check that worked: the first secure connection created the chip's maths-hardware
  lock there. These locks are now made at boot. A session, guide or Frame start right after a check also waits up to 15 s for that block instead of
  failing.
- **Frame loop, solve and autofocus ending right after start.** A run lease renewed (or a Frame start asked) by the
  page just after the Link's loop read its clock looked ~49 days old, so the loop ended the run (`lease`) or failed the
  Frame start (`busy`) on its next pass. Both are now compared by signed difference.
- **Old binned frames carry the right Bayer pattern.** Binned frames, stacks and master darks made before
  v0.22.0-beta.1 said `BAYERPAT BGGR`; the binned sensor mode is GRBG. After a card mount the Link now rewrites that
  value to GRBG in place (only binned files: `OAFEMODE b2ispB` or 1280 x 948; full-resolution frames are BGGR for real
  and stay so; the file keeps its modified time), one file at a time whenever nothing else uses the card (sessions,
  downloads, folder pages and catalog work go first), and logs `bayerfix: N checked, M rewritten, F failed`. Only the
  Link's own folders and names are walked. A walk that ends with no failure is remembered for that card, so it runs
  once per card (again after a format).
- **Card pages and downloads answer during a light session.** While a frame's calibration ran (most of the time at
  short exposures) the card's folder pages and downloads timed out and then answered `busy` until the session's last
  frame. The calibration now shares the core with the card's tasks instead of running above them.
- **Link page loads beside downloads.** The bundled page and its files go out from two small tasks of their own (one
  beside a download), each given time for 2 KB/s: never from the web server's task (a phone on weak WiFi reloading the
  page no longer delays another phone's STOP), never behind a download, and a delete is no longer refused `busy` while
  a page loads. One more at once is answered "busy" (the page reloads itself after 2 s), so page loads can no longer
  push the WebSocket out.
- **Phone page WebSocket.** The Link keeps a WebSocket it pushes to at the front of its socket list, so a new connection
  closes an idle one instead.
- **Phone page sockets.** Pictures (the session's stack, the Images viewer, Frame previews) and the Images page's
  listings and deletes go through the page's request limiter and hold their slot until the body is read, so they can no
  longer fill the Link's five sockets and close the WebSocket. The long ones (stack, viewer, Images requests) take a
  lane of their own, one at a time, so the page's other requests never wait behind them; STOP or another page stops
  them.
- **Refused Link update uploads.** A whole image refused before it was read (mount busy, not newer) no longer resets the
  connection on `/update` and other clients: the Link reads the rest of the body (at most 10 s, off the web server's
  task) before it closes, so the refusal arrives.
- **Images page.** Leaving it stops its loading chain (no night or dark listing goes out once another page shows). A
  night folder left empty by the delete of its last run is removed (its empty group folders too), so it is no longer
  listed as a night.
- The Link logs a page send it cuts (`page: cut <file> at <bytes> of <size> ...`, the deadline or the send's error).
- **Card pulled during a download.** The open file is closed anyway (the card job runs without a card and fails), so
  its memory is no longer lost.
- Self-test (bench builds): `/api/files` and `/api/cam/file` coverage; the card tests (format included) run only after
  the line `card` and only on a card marked `SCRATCH.TXT`. Card dump: the logs stay off the port during a `get`, the
  card is read in jobs of one block, and a port that takes nothing for 20 s ends the get with `ERR`.

### Security
- Python packages of the installer, CI and the release workflow are pinned by hash: `tools/requirements.txt` (made from
  `tools/requirements.in` with `uv pip compile --universal --python-version 3.10 --generate-hashes`), installed with
  `--require-hashes`. Refresh both when `PIO_VERSION` or `CRYPTO_VERSION` changes.

### Removed

- **Plane tracking.** The ADS-B plane list and the Link's plane GoTos are gone (the feature was switched off since
  v0.14): the Link's `/api/planes` code and tasks, the Planes section of the Point page and its texts, the
  `OAFE_PLANES` and `OAFE_RA_LIMIT_LEFT_H`/`RIGHT_H` options (the latter only the plane track read), and the adsb.lol
  credits. The Link's `GET /api/info` no longer carries `"planes"`. A stored adsb.lol key in the Link's flash is left
  unused.

## [v0.22.0-beta.1] - 2026-12-10

Bench findings of 2026-12-07 (Link 0.21.0-beta.3 on home WiFi): the page dropped its WebSocket on page bursts, the
Frame view and sessions failed with `lowmem` after some uptime, and downloads and the page itself were cut off.

### Changed

- **Camera gain stops at x8 and is chosen from a dropdown.** The OV5640's analog gain ends at x8 (bench 2026-12-08: a
  gain register of x16 gives exactly the x8 image), so x16 only misled. Every gain control is now a dropdown of x1, x2,
  x4 and x8 (Live video settings, Frame gain, solve, guide, Advanced session); a value kept from before, or one between
  the options, shows as the nearest lower one. The Link refuses a gain over 8 in a request (sessions, Frame presets and
  dark pairs, Frame, solve, guide, Live video); a guide loop gain stored above 8 becomes 8 and stored Frame preset pairs
  above x8 are dropped when the Link starts, never refused. Defaults: guide gain x8 (was x16); the solve's Auto exposure
  can only lower its x8 start.
- **Session folders and files carry one base name.** A session's folder is now
  `<target>_<exposure>s_x<gain>_n<count>_<yyyymmddhhmmss>` (UTC), e.g. `M42_20s_x2_n20_20261205213000`, and every file
  inside carries it: frames `<name>_001.fits` (999 at most), the stack `<name>.fits` and `<name>.jpg`, the session text
  `<name>.txt` (was `session.txt`). A session with no target says `NT` (a target called NT is refused); an Auto session
  writes `auto` before its exposure (`UMA_auto50s_x1_n20_...`, the metered one); a dark run's target is `DARK`; with no
  clock the start is `S<nnnn>`. The Images page reads old and new names (an old folder keeps `stack.jpg`, `session.txt`
  and `0001.fits`, also when re-stacked) and shows "Auto 50 s x1" and "No target".
- **Each night holds STACKED and RAWS.** A session's stacked JPEG goes to `NIGHTS/<night>/STACKED/<name>.jpg` and its
  frames, stack FITS and text to `NIGHTS/<night>/RAWS/<name>/` (the folder named as its JPEG); a dark run stays in
  `DARKRUNS`, its JPEG in its folder. The Images page shows a session as one item (JPEG and folder together; either may
  be missing; session.txt only when it is there), and Delete takes both.
- **A single shot is a session of one frame.** The Camera page's camera button (was Save image) starts a light session
  of one frame with the Imaging session card's choice (Frame preset, Auto or Advanced, and the target), with everything
  a session does: the settle, guiding, its stack FITS and colour JPEG, the session text. It shows on the session card
  and in Images like any session, named `..._n1_<time>` (`M42_20s_x2_n1_20261205213012`). Eyepiece only, like the
  session card. Gone: the Live JPEG capture (`POST /api/cam/capture`), the Frame view's single FITS save, the `SHOTS`
  folder with its `shots.txt` and the Images page's Shots group; a `SHOTS` folder from an older build is no longer
  listed: copy its files off on a PC.
- **No more moving old cards: Format or Use anyway.** The Link no longer renames anything at mount (the moves of
  `DCIM/OAE_nnnn.jpg`, `OAFE/RAW`, `STACK`, `DARK` and of `/OAE` to `/OAFE` are gone). A card with anything under
  `OAFE` the Link does not make (an older layout such as a night's `SESSIONS`, or another tool's files) gets an offer on
  the Images page: **Format card**, or **Use anyway** (the old files stay untouched and are not shown; a small marker
  file `OAFE/LAYOUT` stops the offer for that card). Until the choice the Link writes nothing to the card: sessions,
  stacks, dark frames, catalog builds and Drive update files are refused with a message pointing to the choice.
  A new or freshly formatted card, or one holding only the Link's files, gets the marker at once. Files outside `OAFE`
  are never looked at.
- **A night starts at 10:00 local solar time.** A night folder used to start at noon UTC, which split an observing
  night in the evening east of about UTC+6. It now starts 2 hours before local solar noon at the site the Drive
  stores, and it is named by the local date of the evening. The Link trusts that longitude only once the site is set
  or confirmed on the Drive since its start (phone or LCD; until then a night stays noon UTC), reads it then and after
  the phone sets the site, and again every 5 minutes while idle (an LCD edit). A session's night is decided at its
  start. Every name inside stays UTC. The session text adds
  `night_noon_utc` (the night's solar noon in UTC) and `site_lon` (degrees east). Folders already on the card stay
  where they are.
- **Sessions, single shots and dark runs are 2x2 binned ISP RAW.** The sensor bins 2x2 itself and its ISP cleans the
  defect pixels (97 % of the hot pixels gone before the Link sees them): frames are 1280x948, about 4x smaller (FITS
  2.4 MB, was 9.8 MB), the pixel scale 2x. A frame now takes its exposure time (was about twice: the driver kept every
  other frame and a card write came on top): two buffers, and each frame is copied before it is saved while the next
  one exposes. The guide loop, Frame loop and plate solve keep the full-resolution RAW frame.
- **Frame presets and dark runs.** Defaults: 10 s and 20 s at x2 and x4 (was 15 pairs, 10-50 s at x1-x4); the list and
  frame count stored by earlier versions are not read (the defaults apply), and a pair over 26 s is dropped. 30 frames per master (was 20), shots 10 by
  default (or 20). A dark run measures its bias first (2 + 10 cap-on frames at the shortest exposure) and writes it into
  the master.
- **Master darks are matched by register set and temperature.** A master is named
  `<exposure>s_x<gain>_b2ispB_notemp.fits` (`b2ispB` is the binned register set; `notemp` until the camera has a
  sensor temperature, later `t<C>` in 5 C steps) and a light uses only a master with the same exposure, gain, size, mode
  and temperature key. Masters made before are never used, deleted or renamed: they stay on the card and the dark
  presets show "no dark yet" until Create dark frames makes new ones. A finished dark run replaces its master when it has
  at least as many frames, else the old one is kept and the run stays in `DARKRUNS`; the new file is written as `.part`
  and swapped in, and a `.part` left by a cut is restored or removed at mount (the old master is never lost).
- **Calibration and stacking on the Link.** With a matching master the camera task prepares it during the settle
  (its hot list, the dark map) and fits each light frame's dark scale `k` and noise (`k=`, `sigma=` per frame in the
  session text, `OAFEK` in the frame), then finds the stars on the calibrated frame, so hot pixels and dark blobs no
  longer pass for stars. The stack calibrates every frame again from the card (bias, `k` x dark, the master's hot
  pixels repaired), combines with a 3-sigma clip (the plain mean for 4 frames or fewer; over 50 frames two passes) so
  satellite trails and hits drop out, then repairs leftover hot and cold pixels without touching stars. Dark runs make
  their master through the same clip. The session text ends with `bias=`, `temporal_sigma=`, `rejected_pct=`,
  `repair_hot=`, `repair_cold=` and the step times; the stack FITS has two `HISTORY` cards for them. **Stack again**
  refits everything from the files against today's master; the stack FITS and JPEG are written as `.part` and take
  their places only when both are whole, so a stopped or failed stack keeps the earlier one (a `.part` left by a power
  cut goes at the next mount). A stack needs up to ~5.8 MB of PSRAM (was 3.6 MB; a single shot ~3.9 MB).
- **Old full-resolution runs cannot be stacked again.** Session folders made before this round (2556x1920 frames) stay
  on the card and download, but **Stack again** refuses them (`oldrun`): they need a full-resolution dark that no
  longer exists.
- **FITS headers.** New cards: `OAFEMODE` and `OAFETEMP` (the register set and temperature key a master is matched by),
  `OAFEDIE` (the ESP32 die temperature, information only), `OAFEBIAS` (the bias level, in masters and stacks), `OAFEVTS`
  (the frame length written, which tells true exposures from the cut ones). `EXPOSURE` is gone (`EXPTIME` is the true exposure); `DATAMIN` and `DATAMAX` are gone from float stacks and masters (kept in frames).
- **The camera driver is vendored.** The Link builds a patched esp32-camera 2.2.0 kept in `firmware/link/vendor/`
  (frame size override for 1280x948, the app's own DMA block, early hand-over of the override frame; `PATCHES.md`) in
  every build, so a clean release runner gets it too.
- **Downloads about 4x faster.** The 875 KB stacked JPEG now comes in at ~390 KB/s instead of 89 KB/s (a 9.8 MB FITS
  at ~390 KB/s; bench, Link and PC on a 4G hotspot). The Link reads the next card block while it sends the current one, and it is
  now built as Arduino on ESP-IDF 5.5.5 from source (was the prebuilt Arduino core) so its TCP send buffer and window
  could grow from 5744 / 5760 to 23360 bytes, sent in 16 KB slices. STOP latency, the WebSocket and free memory are
  unchanged. A Link build from source takes 15-20 min the first time (IDF and its components, ~1 GB, are
  downloaded once).

### Fixed

- **Frame alignment no longer locks onto hot pixels.** The stars a session aligns and guides on are found on the
  calibrated frame (master dark subtracted, dark blobs dropped), and the stack repairs the hot pixels it keeps.
- **Exposures over 9.3 s were cut by the sensor, now real up to 26 s.** The OV5640's frame length saturated, so in
  every RAW run 10 s gave 9.3 s, 20 s gave 10 s and 50 s gave 25 s. Exposures are now what was asked, up to 26 s (the
  page and the Link refuse more); the 30, 40 and 50 s dark presets and the Auto ladder's rungs above 20 s are gone.
  Master darks over 9.3 s made before this are not used and show as "no dark yet": Create dark frames makes them again.
- **Binned colours were wrong.** The colour bar test pattern on the binned sensor mode reads GRBG, not BGGR (read as
  BGGR, green swapped places with red and blue): the stacked JPEG, its white balance and preview, and the `BAYERPAT`
  card of every binned frame and stack now use GRBG. Frames and stacks made before this carry `BAYERPAT BGGR`: debayer them as GRBG in Siril or DSS
  (a later Link rewrites the card to GRBG on the card itself).
- **The Link could reset itself when a stack started.** The stack task had 864 B of its 8 KB stack left in every
  stack; it now has 12 KB (in PSRAM, no internal RAM) and holds one copy of its job instead of two; the boot log
  names the reset reason.
- **A 20-frame session could leave the camera off, and a short shot could reboot the Link.** The live view came back
  beside the running stack and failed on the little PSRAM left (`nocam` until `cam on`): it now returns after the
  stack, retried once. The reserve block of internal DMA memory is used in place by the live view and a re-stack and
  only an HTTPS session lends it out (freed, it split the hole for good and every later session failed with `lowmem`
  until a reboot); a camera start waits up to 30 s for that loan. The calibration loops now yield to the idle task
  (a 0.02 s shot without a master dark tripped the task watchdog).
- **No update check while an imaging run goes.** The page's and the console's check (Link and Drive) is refused with
  "session" during an imaging session, dark run or stack, and the background check waits until the run ends.
- **A lost exposure slot is logged.** One 20-frame run once lost a slot with no trace; the serial log and the session
  text now say "frame N: M exposure slot(s) lost before it" with how late the frames reached the camera task. The
  cause itself is not found.
- **A camera that fails its probe at boot is tried again** (3 more tries, 2 s apart) instead of staying off until
  `cam on`.
- **Time estimates follow the bench.** Each frame takes its exposure or the save and calibration, whichever is longer
  (about 8.6 s with a master dark, 6 s without), and a session's stack about 50 s plus 5 s per frame (a dark run's 30 s
  plus 5 s): the session card and Create dark frames say so.
- **A fresh install finds esptool v5 and the signature package.** The installer, the gate and the signing script
  still looked for the old `tool-esptoolpy` package, so a machine without an older PlatformIO failed `--check` for the
  ESP32, could not flash a release Link and could not verify signatures. The installer now puts `cryptography` in the
  repo `.venv` and runs PlatformIO's `tool-esptool` binary.
- **The page no longer loses its connection when a page opens.** The Camera page opened ~7 requests at once; the
  Link's web server (5 sessions, the least recently used one closed when full) then closed the WebSocket, and the page
  showed "not connected" for a few seconds with its controls coming and going. The page now sends at most 2 API
  requests at a time; stops, cancels and the run status polls go first.
- **Frame view, sessions and solves no longer fail with `lowmem` after hours of uptime.** The camera's RAW mode needs
  one ~30 KB block of internal DMA memory, and after the first update check or a few downloads the largest one left
  was 17-21 KB. The Link now keeps that block aside from boot (the RAW DMA reserve) and lends it to the RAW camera, to
  update checks and downloads, and to a re-stack or the live view when they have no block of their own. The stack and
  autofocus tasks run on PSRAM stacks (16 KB more internal RAM). When a closed connection still holds a scrap of that
  block, the Link takes it back a few seconds later. Bench: Auto x4 failed with `lowmem` on 0.21.0-beta.3 after a night
  of sessions and ran on the fixed build.
- **Downloads and the page are no longer cut off on a weak link.** Every send gave up after a 1 s stall (a stacked
  photo stopped at 15 KB; the page itself came back truncated). Files, folder pages and Frame previews now allow 10 s
  per stall, and the page and its assets are sent by the file worker instead of the web server task (so a slow phone
  holds up another phone's STOP less often; the page fallback can still send on the web server task while a download
  runs, up to 4 s per stall).

## [v0.21.0-beta.3] - 2026-12-07

`v0.21.0-beta.1` and `v0.21.0-beta.2` were tagged but their release builds failed (format strings the Linux compiler
refuses); neither was released. beta.3 is the same round with those fixed; the native tests now check format strings as
the release build does.

Round v0.21: the Camera page redesign. Nothing of it has run on the board or under the sky yet: host tests, builds and
the page against the mock. The bench steps are in bench-test.md (Camera and imaging; Solving, polar and guiding).
A downgrade to v0.20 shows empty optics, no guide calibration and no master darks; the data comes back when you
update to v0.21 again, unless you edited optics or guide settings on v0.20.

### Added

- **Camera page redesign.** One **Optics** dropdown (finder presets marked "· finder"), the target line ("Target: Orion
  Nebula (M42)", Change in Point), the picture with its overlays (field and scale, the target's distance from the
  centre, the camera line), a cog for the view settings sheet and a camera button that saves the picture (an alert at
  the top, gone after 6 s). Under it **Frame** / **Live** (at the finder **Guide view** / Live) and the **Framing**,
  **Imaging session**, **Last stack** and **Guiding** cards. With no camera one card says what still works, with
  **Retry**. The explanations sit behind the "?" buttons.
- **Frame view.** A loop of short RAW exposures on the Link, each sent to the page as a stretched grey preview (639x480,
  4x4 binned) through the existing web server (`GET /api/cam/frame?img=1`, no new socket). The view settings sheet
  holds its histogram, **Automatic stretch** with a **Stretch** slider (on the phone only) and the frame exposure and
  gain; a tap on the picture zooms 1x, 2x, 4x. Live is the MJPEG video as before, its sensor controls in the sheet.
  **Save image** keeps what is shown: Frame as a full-sensor FITS, Live as a JPEG, in the night's `SHOTS` folder with
  a line in `shots.txt`. `GET`/`POST /api/cam/frame`.
- **Centre on target.** The Link solves a frame, compares it with the GoTo target and moves by an offset GoTo in the
  mount's own coordinates (`:Sr`/`:Sd`/`:MS#`, never a Sync), up to 3 moves until the target is within 1′. It stops with
  `rounds`, `diverging` (the offset grew), `far` (more than 3°) or the solver's reasons. Before every move a fresh
  `:XU#` must show the mount tracking with no client move or STOP since the start; any STOP ends it. On Camera's
  Framing card and Point's Arrived card.
- **Centre after every GoTo** (Settings > Camera, on by default). After any GoTo with the camera behind an eyepiece (the
  phone, the LCD, Stellarium; the Link sees Slewing then Tracking in `:XU#`) the Link centres the target by itself.
  Skipped with the reason for the Sun, Moon, planets and typed positions (the page marks its own GoTo first), with no
  star catalog or camera, the camera on the finder, a session running or the setting off. The LCD needs no change.
- **Nudges and Keep centred.** RA − + and DEC − + on the Framing card move 5″ a tap (`:XCM` at the Guide rate, hold to
  repeat; RA + is east, DEC + north). **Keep centred** (on by default, only while no session runs, needs the eyepiece's
  guide calibration) corrects every Frame loop frame with guide pulses and solves a frame every 5 minutes for slow
  drift; a nudge moves the spot it holds.
- **Session presets and Auto exposure.** The Imaging session card picks a **Frame preset** (exposure x gain, "· no dark
  yet" when its master dark is missing) or **Auto x1 / x2 / x4**, and **Shots** 10 or 20; **Advanced** keeps the custom
  form (0.01-50 s, gain 1-16, 1-999 frames, target name). Auto: after the 60 s settle one 5 s probe frame, its median
  scaled linearly above the 67 ADU black to a 170 ADU background and rounded down to 1, 2, 5, 10, 20, 30, 40 or 50 s; that exposure is
  locked for the whole session. The probe never reaches the stack, the guider or the card; two frames are dropped after
  the change. The status shows `metering`, then the locked exposure; session.txt records the probe and the lock. After a
  complete Auto or custom session without a master dark the page offers to make it (lens cap on). `POST
  /api/cam/session` takes `"preset":true` or `"auto":true`.
- **Automatic guiding.** **Guide automatically** (on by default) guides every light session at the eyepiece (from the
  session's frames) and, at the finder, whenever the mount tracks (from its own short exposures), with or without a
  phone. Every move (GoTo, Centre on target, nudge, jog, the LCD's moves) pauses it; it resumes after the settle time
  (Settings > Camera, 5 s, 2-120 s) once a fresh `:XU#` shows Tracking. STOP, park, home and tracking off stop it until
  tracking is on again. The Guiding card's State line says why it is or is not guiding; the graph's time marks come from
  the measured frame period. At the finder the loop gives way to Live view, solves, captures, autofocus and updates and
  comes back after them. `GET /api/guide` gains `"auto":{"state","reason"}`, `"position"`, `"cals"` and `"period"`.
- **One guide calibration per camera position.** The eyepiece and the finder keep their own, with the pixel scale it
  was made at; a preset switch within a position rescales the rates, 30 % or more off asks for a new calibration
  (`nocal:scale`). Settings > Camera has a **Calibrate** button per position, enabled while the camera sits there.
- **Finder presets.** "This preset is the finder" (Settings > Optics, a preset's edit row) with the finder's own focal
  length (30-2000 mm), which sets the pixel scale, the solver window and the FITS cards. Picking it switches the Camera
  page to the finder layout and guiding to the finder's calibration. NVS `OPT4` (an `OPT3` or `OPT2` copy is migrated).
- **Settings > Camera** (new tab): **Frame presets** (the exposure x gain list, frames per master dark, the summary "15
  presets, 14 with a master dark; no dark yet: 50x4", **Create dark frames**), a guiding row per camera position, and
  the guide settings from the old Camera page (Guide automatically, Centre after every GoTo, guide exposure and gain,
  aggressiveness, min move, max pulse, DEC corrections, settle, Use as DEC backlash).
- **Images** (new tab): nights newest first, three a page, each with its sessions, shots and dark runs (five a group,
  "More sessions (n)"), and the master darks six a page. A picture loads only when tapped (no thumbnails). Per session
  Stack JPEG, Stack FITS, session.txt, Frames and Delete; a master dark's Delete takes its `.txt` too. `GET
  /api/images` (paged by offset and limit).
- **Point: Arrived card and Camera view.** After a GoTo with the camera behind an eyepiece a card at the top of Point
  follows the slew and the automatic centring, then shows one frame, with **Centre on target**, **Open in Camera** and
  **Close**. **Camera view** opens it again with a fresh frame. Common names come first in the list and on the target
  card ("Orion Nebula", "M42 · Nebula").
- **Object catalog from OpenNGC, built on the device.** Settings > SD card > **Build from OpenNGC** downloads OpenNGC
  v20260501 (NGC, IC and Messier with common names, CC BY-SA 4.0) over a joined hotspot and writes
  `OAFE/CATALOG/objects.bin` (14,023 objects, 334 KB) through `.part`; or upload one made with
  `firmware/link/tools/make_objects.py`. Point's search lists its matches "from the card" after the built-in ones
  (`GET /api/objects?q=`). Never in the firmware, the repository or a release.
- **Star chart with names.** Point's target card opens the stars around the target from `stars.bin` (the camera field,
  to magnitude 11, at most 300; not for the Sun, Moon and planets; `GET /api/stars`). A tapped star (or the arrow keys) shows its IAU proper name (449
  names from the WGSN list, shipped as a table), its Tycho ID and its magnitude; **Point here** picks it. The Tycho IDs
  come from `stars.ids`, written by the same catalog build (8.0 MB, one per `stars.bin` record; `stars.bin` is
  unchanged and keeps solving): build the catalog again, or upload `stars.ids` from the new `make_catalog.py`. The
  credits are in Settings > SD card and `THIRD_PARTY_NOTICES.md`.

### Changed

- **New SD card layout, every name in UTC.** All images go under `/OAFE/NIGHTS/<night>/`: `SHOTS/` (saved pictures named
  after the target, `<HHMMSS>_M42.fits` or `.jpg`, `<HHMMSS>_SHOT` with no named target, plus `shots.txt`), `SESSIONS/<HHMMSS>_<TARGET>_<exp>s_x<gain>_n<count>/` (`0001.fits`
  ..., `stack.jpg`, `stack.fits`, `session.txt`) and `DARKRUNS/`; master darks in `/OAFE/DARKS/<exp>s_x<gain>.fits` with
  a `.txt`. The night is the evening's UTC date, noon to noon UTC, so a session past midnight UTC stays in its evening's
  folder. With no clock (no phone time and no SNTP) `NODATE` and numbered names (`S0001_...`). `x` is always the gain,
  `n` the count. session.txt starts with key=value lines (mode, exposure, gain, count, start UTC, mount RA/DEC, optics)
  and ends with more (end UTC, the end reason, the dark used, frames kept, the stack result).
- **Old cards move at their first mount.** `/DCIM/OAE_*.jpg`, `/OAFE/RAW`, `/OAFE/STACK` and `/OAFE/DARK` move into the
  new tree by FAT renames (the night from the old dated id or the file date, else NODATE). Frames keep their old names,
  a name clash gets `-<n>`, nothing is deleted, and a move cut by a power loss goes on at the next mount. The folder
  check reports `moved` and `left`; `DCIM` is no longer made.
- **Guiding has no Start button, and an earlier calibration now guides every session.** After the update a calibration
  made before becomes the eyepiece's and guides every light session by default (turn **Guide automatically** off to
  prevent it). `POST /api/guide {"start":true}` answers 409 `auto`; `{"stop":true}` is a STOP. The guide source setting
  is gone (the camera position decides).
- **A mount STOP still does not end an imaging session** (Cancel does, and keeps the frames). It ends Centre on target, a
  nudge and guiding.
- **Captures and dark runs carry the phone's time** like sessions; without it the Link's SNTP clock names them.
- **Every plate solve takes the Link's SNTP date when the phone sent no time** (it used the build date: precession off
  by up to about 50″ a year since the build).
- **A damaged `stars.bin` fails the solve with `catalog`** (band table and tile ranges checked) instead of reading on.
  The solver and the star chart share one tile reader.
- **The dark frames list is the Frame presets list**, one list for the session picker and Create dark frames; it and the
  guide settings moved from the Camera page to Settings > Camera.
- `POST /api/cam/stack {"dir"}` and `POST /api/files {"session"}` take the run folder.
- Optics refuse a pixel scale or camera position change during an imaging session, a solve or a guide calibration (no
  longer while guiding).
- Adjust > Align > Camera and focus settings: **Focus range (steps)** and **Focus step** (were Range and Step).
- Tab bar: Status, Point, Adjust, Camera, Images, Settings.
- Wiki screenshots re-taken for this round and named in page order (`web-NN-<page>-MM-<screen>.png` in tab bar order,
  `lcd-NN-<group>-MM-<screen>.png` in menu order); the gate fails on a broken wiki image link or an image no page shows.

### Fixed

- The help "?" on a checkbox row took the whole row as its touch area (532x64 px measured), so a tap on the text opened
  the help instead of ticking the box. Fixed on every page.

### Removed

- `GET /api/sessions` (no page used it since Images replaced the Files page).
- The **Files** page (Images replaces it; the `OAFE/BACKUP` and `OAFE/FIRMWARE` folders are listed in Settings > SD
  card). From the Camera page: **Capture to SD** (the camera button), **Start guiding**, **Guide from**, the RAW frames
  list, "All sessions and files on the card" and the **Advanced** box (the sensor controls moved into the view settings
  sheet, the rest to Settings > Camera).

## [v0.20.0] - 2026-12-05

Stable release of v0.20.0-beta.1: the same firmware and phone page, see that section. Update with Settings > Update >
Update all, which installs the Drive first and then the Link. Since the beta:

### Fixed

- 17 phone screenshots in the wiki that no viewer could open: a line-ending conversion had stripped the CR byte from
  their PNG signature. They are re-taken.

### Changed

- The gate checks every committed PNG (signature, chunk CRCs, image data): `tools/check_images.py`.

## [v0.20.0-beta.1] - 2026-12-05

### Added

- **Automatic alignment (Adjust > Align).** One button on Adjust's Align tab does the whole setup from the sky: autofocus, a solve
  at home, RA turned 60° and solved again, the ALT and AZ motors until the polar axis is under 3′ (at most 5 rounds,
  within the AZ/ALT limits), then Go home, DEC 20° off the pole, a solve and the Drive's Set home from solve (northern
  sites), and Go home. The stages show as a list with a value each; a failure names its stage and why. A readiness row
  (clock, site, home, `stars.bin`, camera, tracking) locks the button until all are ticked, with one tap for the
  phone's clock, the Drive's stored site and Start tracking; an optics advice names the preset that suits the solver (about 1°, 0.7-3″/px). Then an
  optional **Test on a bright star** and **Solve and sync here** (a plain solve and Sync). The Link runs every move of
  it (new `POST /api/cam/solve {"polar":true,"auto":true,"align":true}`, steps `homing`, `decturn`, `homesolve`,
  `return`, `polarAt` on a failure, `homeRa`/`homeDec`); any STOP ends it and the mount bar shows STOP for the whole
  run. Before each of its moves and before `:XHS` the Link checks the mount still tracks (an LCD STOP ends it,
  "trackoff"); the POST carries the interventions count the page read before its autofocus (`since`, status `iv`), so a
  client's STOP or move in between refuses it. A run with `"lease":true` (solve and autofocus) stops when its own phone (the POST reply's `run`, sent back as
  `?run=`) has not read its status for 15 s, and the page stops its
  jobs when it is hidden, so a phone that locks never leaves the run going. Removed from Align: Measure / Correct ALT /
  Correct AZ / Solve again, the separate Set home from solve button, Solve + GoTo again and the Advanced card.
  Host tests and the page mock; not run under the sky (bench-test.md, Solving, polar and guiding).
- **Auto exposure and autofocus range.** A solve without an exposure or gain picks them itself: from the last auto
  frame, up to 4 frames, doubling while fewer than 15 stars show and halving while more than 1 % of the pixels clip
  (the status shows the one used). An autofocus without range or step takes them from the telescope's focal ratio (two
  critical focus zones a step, 15 positions). Both are the defaults of Align's new **Camera and focus settings** row;
  a typed value overrides Auto. Host tests.

- **Phone Adjust page: Step and Hold tabs.** Step moves the chosen axis by the LCD's angle sizes (`:XCI`, `:XCM`: RA/DEC
  5″ to 10°, AZ/ALT 1″ to 2°, Focus 0.1 to 5 mm) with buttons named for the axis (`RA −`, `RA +`), shows its position
  from home (the LCD's Pos as an angle, from `:GX#` and `:XGAA#`) and sets that axis's home (`:XHP<id>#`). Hold is one
  symmetric 3x3 pad (ALT + / DEC + / AZ + over RA − / centre / RA + over ALT − / DEC − / AZ −): RA/DEC jog as before,
  AZ/ALT use the new hold run (`:XCR` / `:XSQ`, stopping at their limits); one square at a time, the held one filled, the
  centre showing the move and the speed; it stops on release, pointer cancel, a page change, hide, STOP and a lost
  socket, like the jog. A readout of RA, DEC, ALT and AZ from home and the focuser (In − · mm · Out +) are under it. One
  four-segment speed bar (Guide, Center, Find, Max) drives every move on the page (the `:XCM`/`:XCR` rate, the jog's `:R`,
  the focuser's `:F1`..`:F4`); Go home (grey with the lock reason until home is set on every axis) and Set home for
  all (was "Set home all") sit under both tabs. Help texts in the OAE wiki's wording
  (the turn seen head on at each axis, ALT/AZ from the telescope's perspective, the Invert hint, "At southern sites RA
  turns the other way"); the Step size help follows the selected axis. With a v0.19 Drive the page falls back to its
  `:XCA` step lists and `:MX`, greys AZ/ALT on the pad and says the Drive needs an update. Not run on a phone with the
  board yet (bench-test.md, Drive motion).
- **One tap confirms the site.** While the setup lock waits for the site, the banner offers `Use <lat>, <lon>`: it sends
  the Drive's stored site back (`:St`/`:Sg`), as the LCD's one-click SET SITE.
- **Boot connects to the Link, then the clock.** After the splash the Drive LCD shows **Connecting to Link** until the
  Link's first `:XNM`, 15 s at most; a click skips it (a click is still STOP if anything moves). With no Link answering
  the status screen follows after 15 s as before; never after an unplanned reboot (REBOOTED comes first). The Link's SNTP
  clock set now runs once per Drive boot, not once per Link boot: it also sets the clock again when the Drive alone
  resets with the Link up (`ClockSync::observeXu` sees date and time unset after they were set, and forgets the old boot's
  client clock commands). Same guards: never over a clock the phone or the LCD set, not under a Sync, not while tracking
  or moving. Once the clock arrives the SET DATE & TIME bar clears by itself (SET SITE and SET HOME follow). New LCD texts
  `ConnectingLink`, `FootSkip` in all five languages. Host tests; not run on the board (bench-test.md, Drive LCD).
- **AZ/ALT hold run.** New `:XCR<id><+|-><rate>#` starts a continuous AZ (2) or ALT (4) run at the rate's share of the
  axis's Motors speed: a move to its software limit (azlim / altlim), so it stops there by itself and never passes it,
  and is refused (`0#`) at or beyond it. The silent `:XSQ<id>#` stops it (only while a hold run still owns the axis), as
  does every STOP. The Link stops a client's run when the client disconnects, is kicked or overflows, and a run ends
  guiding and a plane track. For the phone's hold pad (a later page update); the LCD keeps step moves only. Host tests;
  not run on the board (bench-test.md, Drive motion).
- **Move by an angle, with fine microstepping.** New `:XCI<id>#` lists an axis's step sizes as angles (RA/DEC 5" 30" 2'
  10' 1° 10°, AZ/ALT 1" 10" 1' 10' 1° 2°, Focus 0.1 0.5 1 2 5 mm) and `:XCM<id>,<size>,<rate>#` moves by one
  (arc-seconds, Focus micrometres; rate Guide / Centre / Find / Max, the `:RG`..`:RS` factors of the axis's own speed;
  `1#` taken, `0#` refused past the RA ring end or the AZ/ALT limit). An RA or DEC move of 2' or less runs at the fine
  microstepping (RA tracking, DEC guide, 256), so 5" is about 40 steps instead of 1; it is booked into the slew-microstep
  counters when it stops, ends in the state it started and takes up backlash as before. The LCD's Adjust page shows and
  moves by the same angle lists (`Step 2'`, `0.5 mm`). The Link answers `:XCM3` (Focus) itself from three new Focus card
  settings (half steps per motor turn 4096, gear 4, drawtube mm per knob turn 20: assumed until measured, stored on the
  Link) and tells a v0.20 Drive the half steps per mm with `:XNP` for the LCD's Focus sizes. `:XCA` is unchanged (the
  v0.19 page and the Link's solver). The Drive's own focus motor uses `FOCUS_STEPS_PER_MM_X10`. Host tests; not run on the
  board (bench-test.md, Drive motion).
- **Driver check results over LX200 and on the phone.** New read-only `:XCD<id>#` (axis id 0..4) answers
  `<health>,<A%>,<B%>,<n>,<gstat>#` for the last Settings > Drivers check (the numbers are in
  `docs/lx200-extensions.md`); a PC reads it over TCP :4030 (no JSON route on the Link). The phone's Settings > Mount
  has a Drivers card with Read results: the verdict in words, A %, B %, samples and GSTAT per axis. Its help, the
  hint and the wiki say that the check runs the motors in spreadCycle at 50 full steps per second, so AZ and ALT are
  much louder than in normal (stealthChop) use: expected, not a fault. A v0.19 Drive answers `#`: the card says it does
  not report driver results. Host tests; not run on the board (bench-test.md, Drive motion).
- **Runtime home and setup locks** (decided 2026-12-04). Home is no longer kept across power-up: each axis (RA, DEC, AZ,
  ALT, and Focus while it is shown: with the Link connected) has a "home set since boot" flag, set by its Set home (LCD,
  `:SHP#`, `:hZ#`, the new per-axis `:XHP<id>#` / `:XHPA#`, the phone's Set home all, and a phone focus zero through the
  Link's new `:XNZ#`). GoTo (Point, `:MS#`), tracking (Track here, `:MT1#`) and syncing (Point SYNC, Sync on target,
  `:CM#`, `:SY`, Set home from solve) wait for the date and time, the site (latitude and longitude set or confirmed since power-up) and home;
  Go home (LCD, `:hF#`, `:hP#`, `:MAA#`) waits for home only. Refused commands keep their reply shapes (`:MS#` gains
  `1Set the site first#` and `1Set home first#`); the reason is in three new `:XU#` fields (home per axis, site, lock),
  shown by the LCD's lock messages, the phone's banner, Point, Sync, Go home and Set home from solve, and by the Link's
  polar loop and solve syncs (`locksite`, `lockhome`, `noclock`). Settings > System > Start track now starts tracking
  once, the first time setup becomes ready (from idle), not at power-up. A v0.19 Link and page keep working with a v0.20
  Drive (no new fields read: no lock shown; the Drive still refuses). Until the Link is updated too, a phone-only user
  cannot set the Focus home from the v0.19 page (it counts while the Link reports its focus): set it on the LCD
  (Adjust > `≡` > Set Focus home or Set home all) or finish Update all, which installs the Link right after the
  Drive. Host tests; not run on the board (bench-test.md, Drive motion, Setup locks).
- **LCD menu, setup bars and the Adjust options cell.** The main menu has six rows and scrolls: Track here, Point,
  Adjust, **Set home** (opens Adjust until home is set on every counted axis, then it reads **Go home** and moves home;
  no clock or site needed), Settings, **Status** (back to the status screen). Locked rows carry the first missing setup
  item as a tag: `(time)`, `(site)`, `(home)`. After `SET DATE & TIME` the status screen shows `SET SITE` (a click opens
  the stored latitude, then the longitude, one click each, applied together) and `SET HOME` (a click opens Adjust); the
  screen saver shows the same bar. Adjust's axis strip ends with an options cell `≡` (4 px gaps, FOCUS fits in all five
  languages): on it the footer reads `click:open hold:menu` and the page lists Step, Set home, Go home instead of the
  empty OPTIONS stop. FOCUS shows on the strip and the options only while the Link reports its focus; if it goes while
  selected, the selection moves to `≡`. "Home" names only the mount's home position; the first screen is "Status".
  LCD only, nothing on the wire changed. Host tests and renders; not run on the board (bench-test.md, Drive board and
  LCD).

- **USB console `cam off` / `cam on` and network facts** for the network stalls hunt: `cam off` deinitialises the camera
  until `cam on` (refused while a session, solve, autofocus, dark frames, guiding or capture runs); `status` and
  `wifi` show the station and access point addresses, the channel, the station RSSI and the WiFi power-save mode;
  `status` also counts the WebSocket clients kicked (outbox full, silent) or refused (slots full) since boot, and each
  one is logged.
- **Mount state pushed to the phone** (push topic `mnt`, `GET /api/mount`): the Link hands the page its own `:XU#`
  poll's reply plus RA and DEC (`:GR#`/`:GD#`, sent only while a page subscribes) and the reply's age, every second
  even when nothing changed, so the page sends no `:XU#`/`:GR#`/`:GD#` polls of its own (its three round trips a
  second through the Link; to the Drive that is one `:XU#` a second less for one page, three for each further page) and
  can tell a deaf Drive from a quiet one. A page on an older Link keeps its own polls.
  Checked by host tests and the page against the mock; not yet on the board.
- **AZ/ALT software limits.** Two new settings rows, `azlim` and `altlim` (Settings > Motors > AZ / ALT, whole degrees each
  way from home, 1 to 15, default 5: the OAE's AZ and ALT turn about 5 degrees), stop the AZ and ALT motors short of
  their ends. A move whose target lies past the window is refused whole (never clamped): the LCD's Adjust step beeps and
  says "Past the limit", `:MXz`/`:MXl` answer `0`, `:MAZ`/`:MAL` move nothing; a move back toward home from outside
  (a lowered limit) is taken. The Drive counts refusals in a new `:XU#` field 14, and the Link's polar alignment reads
  it: a correction past the limit ends the run with a named reason (`altazlimit`, "The ALT/AZ correction would pass the
  mount's limit") instead of looking like a finished move; the guider's polar nudge turns off for the run. Host tests;
  not run on the board (bench-test.md, Drive motion, Limits).

### Changed

- **Align is Adjust's third tab.** The bottom tab bar loses Align (Status, Point, Adjust, Camera, Settings); Adjust has
  Step · Hold · Align, and the automatic alignment lives in Align. Easy start and the Align page's Home card go (Set home
  for all and Go home sit under Adjust's tabs; the bright-star test after the automatic alignment replaces Easy start;
  without the catalog: Point, GO, centre with the Hold pad, SYNC). Adjust's autofocus takes its range and
  step from Align > Camera and focus settings (empty = Auto). A held pad button stops on a tab change too.
- **"Phone icon"** replaces "Home screen icon" on the phone page (Settings > Update) and in the wiki, so "home" names
  only the mount's home position. Pages and texts that said "N on the pad" say "DEC + on the pad".
- **RA + is east everywhere.** `:XCM0` with a positive size and the LCD Adjust page's RA + now turn RA the way `:Me#`
  does (the direction RA increases, east; the hemisphere handled as `:Me#` does, `core::raCounterSign`), so the LCD, the
  phone's Step tab and its Hold pad agree. The LCD's RA Pos and the phone's RA position from home count + east, rising
  while RA + runs. Before, `:XCM0,+` took the RA counter up, which is west at northern sites. To confirm on the bench.
- **The Link stops an AZ/ALT hold run at once.** A client's `:XSQ2#`/`:XSQ4#` is STOP class for that client: its queued
  motion (an `:XCR` still waiting behind another client's command) answers `0#` and never reaches the Drive, the stop is
  written at once beside a reply in flight, and the run is nobody's any more. Host tests.
- **Create dark frames** default list: 10, 20, 30, 40 and 50 s at x1, x2 and x4 (was 10-50 s at x1/x4/x8), 20
  frames each (was 10), about 3 hours 20 minutes and 2.9 GB of RAW (an estimate). Lower gain with more frames is preferred
  over x8; cleaner master darks. A stored list or frame count is kept.

- **Own WiFi defaults to Auto** (was On): the Link tries your saved hotspot first and starts its own access point only
  when none links within ~20 s; at power-up the Link now waits for the Drive's first `:XNG#` answer (5 s at most, then On) before it raises the access point, so Auto never shows it for the first seconds. A fresh store and `:XFR#` load Auto; a board that stored its Settings keeps the choice it
  has. A Link that gets no `:XNG` answer (no Drive) still assumes On.
- **Mount bar rides through short WiFi stalls**: on a lost link or a late state it keeps the last state words for 3 s
  with STOP as the action (a tap stops, never starts), then `NOT CONNECTED` / `NO REPLY` as before. Against the flicker
  seen on the bench (`NOT CONNECTED` -> `IDLE · STOP` -> `IDLE · Start tracking`).
- **`:XNF` once a second while the focus rests** (4/s while it moves, during autofocus and for 10 s after an LCD Focus
  order), instead of 4/s always. The command and its reply are unchanged (v0.19 and v0.20 Links and Drives mix).
- **RA and DEC hold current 30 % by default** (was 50 %: both motors ran hot on the bench at 707 mA run current, and cooled
  down at 30 %). `RA_HOLD_PERCENT` / `DEC_HOLD_PERCENT` and the `rahold` / `dechold` rows. Only a fresh store or `:XFR#`
  takes it: a board that already stored its Settings keeps the 50 it has (set it on the LCD or the phone). The run
  current stays 707 mA.
- **LCD screen saver** wakes to the status screen (it kept the screen it covered; the bench saw it open the menu). The
  first input still only wakes it, a STOP while moving still comes first.
- **Turkish says "kundak" for the mount** on the phone page (it mixed "montür" and "montaj") and in the LCD fault text.

### Removed

- **Sync on target** in the LCD's Adjust options and on the phone's Adjust page: use Point > SYNC.
- The phone's "Moving: wait or press STOP." line on Adjust (the STOP bar says it).
- **Easy start** (the page, `start.js`): the bright-star test after the automatic alignment replaces it.
- The Align page's **Home** card (Set home for all and Go home sit under Adjust's Step and Hold tabs) and its **manual polar
  card** (Measure, Correct ALT, Correct AZ, Again) and **Set home from solve** card (the automatic alignment does it).
- The **bottom Align tab**: Align is now Adjust's third tab.

## [v0.19.0-beta.1] - 2026-12-04

> **Update notes:** Install this beta over the air from v0.18.0 (Settings > Update). The Link must be on the **Beta**
> channel to see a beta. v0.18 -> v0.19 is still **two steps: the Link first** (Settings > Update), **then the Drive**
> (the banner after the Link update, or Settings > Update > Drive firmware). **Update all** (below) is in this Link, but
> the Link that runs an update is the one already installed, so the first automated both-parts update is the **next**
> one, not this one. The **MPU-6050 is no longer used**: remove it or leave it plugged in and ignored; your other
> settings load unchanged (the old Level rows stay stored, unused and hidden). A local `Configuration_local_*.hpp`
> that sets `USE_GYRO_LEVEL 1` now stops the build with upstream's "Unsupported gyro configuration": delete that line
> (the installer drops it by itself). **Set home from solve** needs tracking, a northern site, and comes after polar
> alignment (see Added). Nothing in this beta has been run on hardware or on a real phone yet (each entry says what
> was checked: host tests, builds, the page against a mock); the bench list is in BACKLOG.

### Added

- **Update all** (Settings > Update, the update banner, USB console `update all`): the Link and the Drive go to the
  same release of the channel in one job, the Drive first. Both images are downloaded and checked before anything
  changes (the Link's waits in its spare slot, not selected); a failed step leaves the Link as it was and says so, and
  a Drive image that was already downloaded stays on the card for "Install from the card". The page shows step k of 4
  and the Drive's own progress; a part already on the release is skipped, a part ahead of it asks for the downgrade
  confirm. It needs a Drive that answers, with the loader, official builds on both parts; the single updates stay for
  everything else. The banner's button asks through the page's own box, not the browser's: a STOP on the docked bar
  closes it, also while the mount moves. Not run on hardware.
- **Set home from solve** (plate solve card): after a solve near home the Drive moves its RA and DEC home, not only
  its pointing, so the RA limits and the meridian flip count from the true home. Do it after fine polar alignment,
  with tracking on, with DEC turned 15-30 degrees off home (at home the tube points at the pole, where a solve cannot
  read the RA angle) and N on the pad. Refused with a hint when the mount is idle ("start tracking first"), at a
  southern site, within 15 degrees of the pole, beyond 30 degrees from home or for a correction over 5 degrees.
  New LX200 `:XHC`/`:XHS` (`docs/lx200-extensions.md`), Link `{"sync":true,"home":true}`. Host-tested against the
  mount's own GoTo maths; not yet run under the sky.
- **Default WiFi password banner: Ignore button.** The choice is kept on the Link (every phone sees the banner go) and
  the banner returns if the password is set to a default again. Settings > Network keeps a note while the default is
  in use. Not yet tried in a browser on the Link.
- **Correct AZ** next to Correct ALT in polar alignment (`:MAZ`, once per result, in AZ-axis arcmin). The sign is
  **not bench-verified**.
- **Automatic polar loop** (`POST /api/cam/solve {"polar":true,"auto":true}`): polar run, then Correct ALT + AZ and a
  re-solve until both errors are under 3', at most 5 rounds. It needs a tracking mount, ends `diverging` when the error
  grows twice in a row, and ends on any STOP (the LCD's too, seen in `:XU#`). Host-tested only.
- **Polar correction while guiding** (opt-in setting `polarFix`, off by default): the DEC drift without the guider's
  corrections is fitted over windows of 5 minutes and 20 frames (drift method, hour angle from the Drive's LST and
  RA); ALT/AZ are nudged between frames only, at most 2' a nudge (less at fine image scales) and 20' per Link boot,
  logged in session.txt. It turns itself off when a nudge made the drift worse, and a nudge that does not end within
  150 s halts the motors and also stops the imaging session. Limits: RA/DEC guiding fixes short-term errors; ALT/AZ
  fixes the polar error (slow DEC drift, field rotation); field rotation already in frames is not undone. Host-tested
  only.
- **Page controls for the polar work** (Align > Polar alignment, Camera): **Correct AZ** next to Correct ALT,
  **Automatic** (round k of n, the last ALT/AZ errors, its own Cancel, not red) and, under the session's guiding row, the
  opt-in **polar correction from the guide drift** with its state line (collecting, due, nudging, corrections and
  arcmin used of 20') and its limits. A polar line is drawn from the Link's status alone, so a reload mid-run shows the
  same text. Correct ALT/AZ give the button back after a refusal that sent nothing. New error texts in all five
  languages (`nomotor`, `diverging`, `rounds`, `azused`, `noclock`, `nosite`, `budget`, `nudge`; a moving mount reads
  "the mount is moving: wait until it stands still"); a new solve search radius (0.5-10 degrees, default 5) in
  Align > Advanced. Checked on the mock page for every state, not against a real Link.
- **Create dark frames** (Camera, under Start session): one run on the Link makes the master darks for a list of
  exposure/gain pairs back to back, `OAFE/DARK/<exp>s_g<gain>_dark.fits` as before. Default list 10/20/30/50 s at
  x1/x4/x8, 10 frames each (12 pairs; the estimate is about an hour and a half, from constants that are guesses). One
  "Lens cap on?" confirm shows the pairs, the minutes, how many pairs are skipped and the RAW size (about 1.2 GB for
  the default run); a pair that already has a master is skipped (delete the file under Files to redo it). Progress
  reads "pair k of n (10 s, x4), frame i of m"; **Cancel** (the session's, not red) keeps the pairs finished so far;
  a mount STOP does not stop it. The list and the frames per pair are editable in Camera > Advanced > Dark frames and
  stored on the Link. Starting a light session with an exposure and gain that has no master dark opens a box:
  **Make now** (a one-pair dark run, then it asks to take the cap off and starts the session), **Later** (the session
  starts; when it ends complete, the page asks to cap and run the dark) or **Skip**. The RAW frames of a dark run stay
  in `OAFE/RAW` (delete them under Files; the masters stay). Link: `GET/POST /api/cam/darks`, `/api/cam/session`
  carries `pair`/`pairs`/`gain` during a run, the run task has a 4 KB stack in PSRAM (suspended between runs, deleted
  by the next start). Host-tested for the pair list, the lookup, the estimate and the replies; the dark run itself
  has not run on hardware.

### Changed

- **One mount bar on the phone page.** The docked bar is the only mount button and shows the mount's state with the one
  action it offers: `MOVING · STOP`, `TRACKING · Stop tracking` (after a confirm), `IDLE · Start tracking`,
  `PARKED · Unpark`; a plain STOP on a fault, with no fresh reply from the mount and offline (`NOT CONNECTED`,
  `NO REPLY`). Start tracking and Unpark appear only 2.5 s after the last motion or tap, and read the mount's state
  again first, so a panic double tap starts nothing. The Link focuser's own moves show as `MOVING · STOP`. The Main
  menu's Track here and STOP are gone; the session, guiding, solve and autofocus stop buttons are now each card's
  **Cancel**. A mount STOP also ends guiding and a solve or polar run over HTTP when the WebSocket is down. Settings >
  Mount says "Connect to the mount to see its settings." while the page has no link. Checked on the mock page only,
  not on an iPhone: the empty grey band above the bar in the report from the iPhone is not drawn by the page's CSS
  (cause unverified; the page background is now set on `html` and the empty Mount tab has a line).
- **The phone page's drop-downs open its own bottom sheet** (optics, language, rates, camera size, guiding, settings
  choices, update channel) in the night palette instead of the iOS/Android system picker (a white sheet in the red
  theme): 44 px rows, above the STOP bar, keyboard and screen-reader friendly. Browser Back does not close it. Checked
  on the mock page, not on a real phone.
- **Own WiFi Auto prefers the hotspot.** When a saved hotspot has linked for about 20 s, the Link's own access point
  goes down (the phone rejoins through the hotspot, and reaches the Link at `oafe.local` or the address on the LCD; the
  page's stored settings start empty on an IP address); if the hotspot is lost, the access point returns after about
  20 s. The access point never goes down, and a join is never tried, while the mount moves or a session, download or
  update runs. While the access point is up as Auto's fallback the Link looks for a saved hotspot once a minute, even
  with a phone on it. On (the default) and Off are unchanged. Host-tested; the teardown at run time has not run on
  hardware. The access point also stays up while the Link updates itself (a GitHub install or an uploaded image) or a
  catalog is uploaded or built.
- Drive and Link updates: every GitHub download step logs its host (also the redirect host), HTTP status, error codes
  and time in the USB console `log`, and a failed connection or handshake is tried once more after 2 s. A network that
  blocks `release-assets.githubusercontent.com` still needs the phone upload; the field case on the home WiFi
  is not yet re-checked.
- The update banner stays as "Drive firmware update available" while the Drive is older than the Link or the channel's
  latest release, also after a Link-only update or an upload; its button is **Update all**.
- A Drive install now waits until the Drive reports the new version (`noanswer` otherwise).
- Correct ALT and Correct AZ now wait until the motor has stopped, and refuse a motor that is not fitted or whose
  driver failed (`nomotor`), a client's move since the press (`moved`) and a Drive without a parsable `:XU#`
  (`nomount`); a refusal that sent nothing leaves the button usable. The polar run's RA turn ends `stopped` (and
  halts the motors) when tracking reads off twice in a row during the turn after it was on (the LCD's STOP); before,
  that counted as a normal end. From idle an LCD STOP during Correct ALT/AZ or the RA turn is still not seen.
- Easy start goes straight to the first star (no level offer).
- **The Align tab replaces the Menu tab** (the tab bar stays six: Status, Align, Point, Adjust, Camera, Settings; Align is
  the automatic side, Adjust the manual one). Five collapsed cards, one open at a time: Home (Set home at the marks,
  **Refine by solving**), Easy start, Solve & sync (with Set home from solve), Polar alignment, Advanced (solve
  exposure, gain, search radius, RA turn, Use measured). Easy start's live view runs only while its card is open and
  waits while a solve or polar job holds the camera. An old `#menu` bookmark lands on Status. **Files** is reached
  from the Camera page ("All sessions and files on the card") and Settings > SD card.
- **Camera and Adjust keep the essentials.** Camera: live view, Capture, the imaging session with guiding under it;
  the live view controls, optics, guide calibration and tuning moved into its Advanced box. Adjust: axes, steps, pad,
  focus and autofocus, Sync on target, Go home; focus backlash, autofocus range and step under its Advanced. **Start
  guiding under a session guides from the session's own frames** while it images (before: it refused with "Link
  busy" unless Guide from said so); with no session it follows Advanced > Guide from. The lone "?" lines under the
  Adjust tabs and steps and the session files are now in their headings (UI audit). German calls the tab "Abgleich"
  ("Ausrichten" clipped at 360 px): a native speaker may prefer another word. Checked on the mock page at 390 and
  360 px, not on a real phone; the five-language audit was re-run after its last fix for German and English only.

### Fixed

- **A pad jog or a manual slew from idle no longer leaves the mount tracking.** `:Me/:Mw/:Mn/:Ms` and `:XSM1#` +
  `:XSX/:XSY` started from idle end idle; started while tracking they still return to tracking; `:XSM0#` restarts
  tracking only if it was on. LCD STOP, Stop tracking (`:MT0#`), park, GoTo and Go home forget that a manual slew
  stopped tracking; `:Q#` after a manual slew armed from tracking still brings tracking back. The reported case, a lone
  Adjust step move from idle (`:MXr/:MXd`, LCD Adjust), could not be traced in the code (its path already ended idle):
  it is on the bench list. Host-tested for the gate logic; the Mount wiring is verified by reading and builds only.

### Removed

- **The MPU-6050 level sensor** (Drive, LCD, phone, Link): Settings > Level, Settings > System > MPU-6050, Easy start's
  Home + level, the phone's Level card, the `:XLGS/:XLH/:XLA/:XLR/:XLD/:XLC/:XLCD` commands and the installer's
  MPU-6050 question. Home is set at the OAE marks by eye (Adjust > Set home) and refined by plate solving (Solve & sync
  for RA/DEC, polar alignment for ALT/AZ, Set home from solve for the home counters). The retired settings rows keep
  their ids and store slots, so a board updated from v0.17 or v0.18 keeps every other setting (the Link's
  "Settings that differ now" list stays "All settings kept"). A v0.18 Link's page beside a v0.19 Drive shows the
  retired rows in its old Level card with empty labels, and its level buttons do nothing, until the Link is updated.
- **The Dark tickbox** (`sesDark`) leaves the session form: darks are made with Create dark frames (see Added). A
  dark session that ends early or is stopped is no longer stacked, so no partial master dark counts as "exists" later.

## [v0.18.0] - 2026-12-03

Stable release of v0.18.0-beta.1 (same code; see that section). Updating from v0.17.0 over the air: update the Link
first (Settings > Update), then the Drive (Settings > Update > Drive firmware). If the Drive's GitHub download fails
with `net` on your network, upload `robin-robin_e3-firmware.bin` and its `.sig` from the phone instead (BACKLOG).

## [v0.18.0-beta.1] - 2026-12-03

> **Update notes:** Install this beta over the air from v0.17.0 (Settings > Update). The Link must be on the **Beta**
> channel to see a beta. The Link updates first, then offers the Drive update. A v0.17 page cached on your phone
> reloads by itself after the Link update. A Drive board without an answering AT24C32 EEPROM moves its settings once
> to the new flash page on the first boot of the new image.

### Added

- **Files page on the phone** (Main menu > Files, or the Camera page's "All sessions and files on the card"): every
  imaging session on the SD card, newest first, with date, target, frames, exposure, gain and whether it is stacked;
  open one for its full-size stack, frames, downloads and delete. A plain browser of OAFE/RAW, OAFE/STACK, OAFE/DARK,
  DCIM, OAFE/BACKUP and OAFE/FIRMWARE: size, date, view, download, delete with a confirm, no upload; JPEG and FITS
  previews at full size. Link: `GET /api/files`, `GET /api/sessions`, `POST /api/files` (delete), served by one worker
  task off the web server so a STOP never waits for the card, and refused in a folder being written.
- **"Not enough memory on the Link"** (`lowmem`) instead of a run failing half way: sessions, stacks, plate solves
  and guide loops check memory before they start. The USB console `log` and each session.txt show the heap at every
  step. The catalog star cap has its own message (`catstars`).
- `:XU#` has a 13th field `unsaved`: a settings change still waits for the flash write on a board without an I2C
  EEPROM; the LCD shows NOT SAVED YET and the phone page shows a banner.

### Changed

- **The phone page is one file:** index.html carries the page script and style (language files stay separate and load
  on demand), so opening the page takes fewer requests and connections on the Link.
- **The page no longer polls the Link over HTTP.** Status, camera, imaging session, guiding, plate solve, focus,
  autofocus, SD card, catalog and saved networks come as pushes over the page's WebSocket, only for what the open page
  shows and only when they change (Camera page idle: about 112 requests in 2 minutes before, none now). Update
  progress still polls; an older page or Link falls back to the polls.
- Session files (stack JPEG, stack FITS, session.txt, RAW frames) save to the phone instead of opening in place of the
  page; `/api/cam/file` always answers as an attachment.
- Phone page: the **?** help buttons are always round (24 px, 44 px touch area) and sit inside the right end of the
  button they explain, so a row can no longer stretch them into ovals or wrap them away (not on the red STOP buttons).
- Phone page: one spacing, radius and type scale; selected tabs and step sizes are outlined (were black on dark red);
  headings, hints, STOP and the red buttons at 4.5:1 contrast or more; links in the theme red; Settings tabs a 3 x 2
  grid; target card values no longer broken mid-number.
- Point page: with the phone sideways the target card sits beside the catalog instead of over it; the tab bar is
  greyed out and does nothing while a confirm box is open.
- German: the Settings page is called "Setup" (fits the tab bar at 360 px).
- `:MXr` and the LCD Adjust RA step are refused past the RA ring end; a move back inside is always taken.
- Release builds: only a tag build is official; `sign_release.py` signs only runs started by the tag's push; GitHub
  Actions are pinned by commit SHA; the gate states the loader's size.

### Fixed

- **A second imaging session no longer runs out of memory** after the first one's result was shown: a file download
  kept 16 KB of internal RAM for good (a download now holds its buffer only while it runs, in PSRAM during a session), and a session's stack no longer takes internal RAM of
  its own.
- Drive settings without an I2C EEPROM on the F103RC boards now live in the top 2 KB page of the 256 KB flash
  (0x0803F800), kept out of the firmware image, instead of 0x0807F800 above the specified flash; the first boot of the
  new image takes them from the old page once.
- A lost reply to the loader's BOOT after a successful COMMIT no longer reports a good Drive update as `nosync`.
- The loader, the Link and the release tools check an image's initial stack against the board's own RAM (48 KB on the
  Robin E3).
- `:XNB#` is refused on every port but the Link's.
- The LCD boot splash no longer shows after an unplanned (watchdog) reset.
- `install.ps1` defaults to `C:\oafe` when the user profile path has non-ASCII letters.
- A Link HTTPS session reports `tlsmem` only for an allocation failure in its own task (the console keeps the total).
- Compiler barrier in the Drive's AccelStepper busy waits (LTO).
- Typed coordinates accept a decimal comma (`41,0082`, `12,5`); before, `41,5` was read as 41° 05′.
- Tools: `tools/wiki_shots` has a UI audit mode (`SHOT_AUDIT=1`); the shooter stops headless Edge and deletes its
  profile after a run (it used to fill the system drive).

## [v0.17.0] - 2026-12-02

Stable release of v0.17.0-beta.1 (same code; see that section). Updating from v0.16.0: the notes at the top of
v0.17.0-beta.1 apply (upload the Link image by hand once, rejoin `OAFE-Link` / `oafe12345`).

## [v0.17.0-beta.1] - 2026-12-02

> **Updating from v0.16.0:**
> (a) The telescope, eyepiece and Barlow lists you had are kept (including the built-in 76/700 kit if you never edited it).
> (b) v0.16.0 cannot download this release itself (its HTTPS bug): on the phone, download `bridge-firmware.bin` and
> its `.sig` from the release page and upload both on the Update page.
> (c) After the Link update its own WiFi comes back as `OAFE-Link` / `oafe12345` (unless you changed the password):
> join that network again on your phone, then update the Drive. To get the Drive image from a beta, the Link must be
> on the **Beta** channel (Settings > Update; Stable never offers pre-releases).

### Changed

- **The two firmware parts are renamed: OAFE Drive (the mount controller, was "Robin firmware") and OAFE Link (the
  ESP32-S3 camera module, was "bridge"),** on the phone page, the LCD (Network: "No Link", System: "Drive <version>"),
  the USB console (`update link` / `update drive`; `update bridge` / `update robin` still work), the installer
  (`--target drive|link|both`; `robin|esp32` still work), the docs and the wiki (Drive LCD Guide, Link and Phone
  Guide). Folders `firmware/drive/` and `firmware/link/` (were `firmware/robin/`, `firmware/esp32/`). Unchanged:
  release asset names, signatures, the NVS namespace, API paths, LX200 commands, `oafe.local`, SD paths.
  Custom builds: move your git-ignored local configs to the new folders
  (`firmware/drive/Configuration_local_<board>.hpp`, `firmware/link/include/Configuration_bridge_local.hpp`); git
  keeps ignoring the old folders, so a file left there is simply no longer used.
- **Own WiFi default is now `OAFE-Link` / `oafe12345`** (was `OAFE-Bridge` / `oae12345`). After the update a Link
  that still used the default comes up under the new name and password: rejoin phones with them. A password you
  changed is kept (the access point name was never stored, so it changes either way); a stored `oae12345` still
  shows the default-password warning.
- **A fresh Link has no optics defaults** (no telescope, eyepieces, Barlows or presets, only the camera's own 1.4 um
  pixels and 3.6 mm lens); the Telescope page's **Stock kit** button and its `"reset":true` request are gone. Lists
  already saved on the Link are kept as they are: v0.16.0 stored the optics only after an edit, so a Link that had
  never edited them would have come up empty; the first boot of this version gives such an upgraded Link the old
  76/700 kit once (a fresh Link stays empty). Plate solving and polar alignment refuse to start with "set up the
  telescope and a preset first" while there is no pixel scale (guiding keeps its calibration's scale).

### Fixed

- **The phone page did not load on an iPhone** (WebKit: every label and button stayed empty). The page was about 20
  separate script modules fetched at once, more than the Link's 5 web connections. The Link now serves one bundled
  script (`firmware/link/tools/app_bundle.py` builds it from `app/` at build time; `app/` stays plain modules for local
  work), so a first load is index.html, style, script and the manifest/icon. Every file has an ETag (304 when
  unchanged); the script, style and language files have content-hashed names and are cached for good; index.html is
  asked for on every open (a 304 of a few bytes), so a phone never keeps a page that names a script the Link no longer
  has, even after rolling the Link back. If a page from another build is shown anyway, it notices (GET `/api/info`
  `"page"`) and refreshes itself once.
- **A page that cannot load now says so instead of staying blank:** if the script has not started within 8 s, or the
  page cannot fetch itself again after a Link update (tried three times), a red bar "Could not load the page from the
  Link." with **Reload** appears (in the phone's language).
- **Switching the phone page to Français, Deutsch or Español did nothing** (the menu snapped back). The language file
  is fetched from the Link at the switch; when that failed (all connections busy) the browser also remembered the
  failure for the page, so trying again could not work. Now it is tried three times under a new address each time,
  and if it still does not arrive a banner says so, with **Try again**.
- **A preset tick on the Telescope page could untick itself with "no reply from the Link".** The page now dims the
  lists while a change is being saved, tries once more when the Link gives no answer (an add or delete first asks the
  Link whether it landed, so nothing doubles), and says "Not saved: no answer from the Link" before showing what the
  Link stored. The same eyepiece with and without a Barlow was always allowed (two cells).
- **Turkish: the Adjust page is "Hareket"** on the phone tab bar and the Drive LCD (was "Ayar", next to "Ayarlar" =
  Settings); Spanish "Mover" on the phone and the LCD (was "Ajustar"/"Ajuste", next to "Ajustes").
- **"Check for update" failed with "download failed" on a running Link** (Link and Drive updates from GitHub, any
  other HTTPS): the prebuilt core's mbedTLS took every TLS buffer from internal RAM (~40 KB per session, two ~17 KB
  blocks), which the Link with its camera, tasks and WiFi could not give (`mbedtls_ssl_setup returned -0x7F00`). The
  Link now gives mbedTLS its own allocator (`net/TlsMem`): blocks of 256 bytes and more from PSRAM first, small ones
  from internal RAM, each falling back to the other. A session that still runs out of memory says so ("no memory for
  HTTPS", code `tlsmem`, retried like a network error) instead of "download failed". The boot log, every HTTPS
  session (`heap tls open` / `tls up (session low N)`) and the USB console's `status` (`memory` line) show the free
  internal RAM, its largest block and PSRAM; the self-test opens one session to api.github.com with the camera up and
  checks the margin. The catalog build's and planes fetch's internal-RAM gates went from 60 KB to 24 KB.

## [v0.16.0] - 2026-12-01

### Added

- **Your setup is stored on the board and kept across updates.** New settings rows (LCD and phone, from the one
  table): RA limits left / right, tracking limit and ring end (0.01 h; the ring end only shorter than built), DEC limits up / down (degrees, the mount's own stored
  limits mirrored), Start tracking at power-on, Knob invert and MPU-6050 use (Settings > System). The compile-time
  values (`RA_LIMIT_*`, `DEC_LIMIT_*`, `TRACK_ON_BOOT`, `ENCODER_INVERT`) are only first-boot defaults now; boards in
  the field keep every saved row, new rows start at the build's default (block 0xA7, 48 rows, 99 of 182 bytes).
  What stays compile-time and why (axes, driver types, microstepping, GPS, pins): `docs/configuration.md`.
- **Official vs custom build, shown everywhere.** Robin LCD: a 3 s boot splash and Settings > System (version, board,
  "Official build" / "Custom build"). Bridge: its own image is official only when built by the release workflow
  (`-DOAFE_RELEASE`); the phone's Update page shows both boards' build and channel. **A custom build gets no WiFi
  updates**: the page disables its boxes ("Custom build: update with the installer") and the bridge refuses its own
  GitHub install, the `.bin` + `.sig` upload and `/update` (error `custom`), as it already refused an official Robin
  image over a custom Robin.
- **Update channels on the device.** Settings > Update > Update channel: Stable (`vX.Y.Z`, default) or Beta
  (`vX.Y.Z-beta.N` pre-releases and stable ones, whichever is newer), kept in the bridge's NVS; the release check, the
  bridge's install and the Robin's install follow it. Semver with `-beta.N` ordering in `core/UpdateApi` (tested).
  Switching Beta -> Stable never downgrades on its own: the page explains and offers "Install X.Y.Z (older)" with the
  downgrade confirm. `POST /api/update {"channel":"beta"}`; `GET /api/update` adds `channel`, `official`, `ahead`.
- **Five LCD languages in the official images.** `OAFE_LCD_LANG3..5` (fr, de, es) join LANG1/2; the Language row picks
  any of them (slots 0/1 keep their meaning, so a stored language survives). robin_e3: 197.2 KB (8.4 KB more than en +
  tr), RAM 10528 bytes (+320). A custom build may trim them with `none`.
- **Restore Robin settings** (Settings > Update): lists `/OAFE/BACKUP/robin-settings-*.json` (`GET /api/robin/backups`),
  **Restore** writes one back after a confirm (`POST /api/robin/update {"restore":"<name>"}`): rows matched by key,
  unknown or out-of-range rows skipped and listed.
- **USB console on the bridge** (ESP32-S3 native USB, never the Robin UART): `help`, `status`, `channel`, `update
  check|bridge|robin [--yes] [--downgrade] [--card]`, `progress`, `log [n]`, `wifi`, `wifi join`, `reboot`, with the
  page's gates. `tools/oafe_console.py` (pyserial, DTR/RTS low, finds the ESP32 by VID). New wiki page Advanced Usage
  (the console with the Robin link connected: disconnect the Mini-360 first).
- `tools/ota.py`: pushes a release-signed bridge or Robin image over WiFi and triggers the GitHub installs and the
  channel (custom builds go by USB / ST-Link: `docs/releasing.md` "Developer flashing").
- The Robin image header reserves a **variant** field (+40, 0 = standard) for future language-pack images.
- README: an Updates section and a Roadmap (planes, non-Latin LCD language variants, new boards); how to add a board
  (`docs/boards.md`, wiki Supported Boards).

- **Robin updates from the phone (OAFE loader).** The Robin E3 now runs a small loader of our own in the first 16 KB
  of its flash (`firmware/loader/`, env `robin_e3_loader`, bare metal, 15.4 KB) and the firmware at `0x08004000`. The
  bridge installs a signed release image over the existing cable: Settings > Update > **Robin firmware** checks the
  release, downloads (or takes an upload of `robin-robin_e3-firmware.bin` + `.sig`), keeps it in `OAFE/FIRMWARE/` on the
  card, saves every Robin setting to `OAFE/BACKUP/robin-settings-<date>.json`, restarts the Robin into its loader,
  writes, verifies and starts the new firmware, then lists the settings that differ. The loader commits only images
  signed with the release key (it checks the Ed25519 signature itself) and never erases itself; a power cut leaves the
  Robin waiting in its loader, and the next install from the card finishes it. No motion is possible during the
  update. Protocol, image header and threat model: `docs/loader-protocol.md`.
- `:XNV#` (firmware version, board, official/custom build, loader) and `:XNB#` (restart into the loader, refused while
  anything moves or tracks), both bridge-only. `GET/POST /api/robin/update` on the bridge.
- Release assets `robin-robin_e3-firmware.bin` (the app, for the bridge) and `robin-robin_e3-full.bin` (loader + app,
  the first ST-Link install), each with its `.sig`. `tools/robin_image.py` (image header, combined image).
- **Release images built by GitHub Actions** (`.github/workflows/release.yml`): a pushed tag `vX.Y.Z` builds every image in `tools/release_matrix.txt` (one line per asset) on a fresh runner, scans each for leaked local data and uploads them with a SHA-256 list. The maintainer signs them locally with `tools/sign_release.py release vX.Y.Z --upload` (takes only a successful run built from the tag's commit, checks the list, scans again, signs, verifies and attaches); the key never goes to GitHub. `docs/releasing.md`.
- `tools/leak_scan.py`: fails on absolute Windows/macOS/Linux paths, the computer's user and host names, home folder and repo path, e-mail addresses, strings from git-ignored local configs (WiFi names and passwords) and a git-ignored personal list (`.leak-scan-personal.txt`); runs in `tools/build_release.sh`, CI and before signing.
- Two release channels: `dev` = beta (tags `vX.Y.Z-beta.N`, GitHub pre-releases), `main` = stable (tags `vX.Y.Z`); `main` only fast-forwards from `dev`. The release workflow builds both tag kinds; `sign_release.py release` checks the tag is on its branch and creates a draft release (pre-release for beta). Choosing the channel on the bridge comes later.
- CI on every push and pull request to `dev` and `main` (`.github/workflows/ci.yml`): the gate on Linux plus the leak scan.
- How a board moves Planned -> Built, not tested -> Under testing -> Fully supported, who decides, and official image vs custom build (`docs/boards.md`); board report issue template and a pull request template.

### Changed

- The MPU-6050 is marked an **optional add-on** everywhere: with no sensor (or Settings > System > MPU-6050 Off) the
  Level page and the phone's level runs are hidden or greyed out with a hint, `:XLGS#` reports no sensor, nothing
  faults; home and level by hand.
- Bridge log lines also go to a ring buffer (`log` in the USB console).
- Build paths are stripped from every image (`tools/pio_strip_paths.py`: `-ffile-prefix-map` and friends for the project, PlatformIO packages, libraries and repo root). The v0.15.0 bridge image carried the build machine's `.pio-core` path in ESP32 Arduino core strings.
- `tools/gate.sh`, `tools/build_release.sh` and `tools/build_boards.sh` run on Windows and Linux (`.venv/Scripts`, `.venv/bin` or PATH). `tools/build_release.sh` writes `release/build-v<version>/` and checks `OAFE_RELEASE_TAG` against `Version.hpp`.
- Linux means native Linux (the installer warns under WSL); macOS is marked "not tested" in the README, the installer docs and the installer itself.
- The GitHub repository is now `birkanozer/oafe` (was `oae-firmware`; GitHub redirects the old address). The bridge's release check, the location page (`https://birkanozer.github.io/oafe/loc.html`), the installer one-liners, README and wiki links use the new name. Bridges on v0.15.0 still find updates through the redirect; their location page link needs the next update.
- The Robin E3 firmware is linked at `0x08004000` behind the loader: the **first install of v0.16 needs the ST-Link
  once** (the installer writes loader + app at `0x08000000`; settings in the EEPROM stay). `pio run -e robin_e3 -t
  upload` now writes the app alone at `0x08004000`. Builds made by `tools/build_release.sh` say "official", all others
  "custom"; the bridge never installs over a custom build.
- The Ed25519/SHA-512 check moved into the shared core (`firmware/common/oafe_loader`), the release public key into
  `OafeReleaseKey.hpp` (read by `tools/sign_release.py`).

### Fixed

- The Robin build reads beta versions (`x.y.z-beta.N`), so beta releases build.
- The bridge frees the 256 KB Robin image buffer after every update job (PSRAM leaked once per job).
- The Robin E3 app area stops 2 KB below the top of the 256 KB (238 KB): that page stays free for the settings' flash
  fallback (the AT24C32 holds them; this core's fallback page is elsewhere, `docs/loader-protocol.md`). The loader
  refuses an image reaching it before erasing anything; the linker, `tools/robin_image.py` and the bridge agree.
- A recovery install (the Robin does not answer `:XNV#`) is refused with "noloader" when the Robin answers any LX200
  command (an old firmware without the loader); STOP reaches the Robin even while an update owns the link; the
  downgrade check of a recovery uses the version the Robin reported earlier.
- The USB console's `reboot --yes` waits for a running controller update.
- The RA GoTo window and tracking limit never go past the RA ring end (a shorter "Ring end" or a restore).
- **`pio run -e robin_e3 -t upload` refuses a board without the OAFE loader** (it would be left unbootable): it reads
  the loader's id (`OAFELDR1` at `0x08000040`) over the ST-Link first and prints the full-image commands otherwise.
  Boards on v0.15.0 or older take loader + app once (`robin-robin_e3-full.bin`, the installer).
- Signed versions are at most 15 characters everywhere (`tools/sign_release.py` and the bridge's `.sig` check); the
  Robin upload's `.sig` fits a beta version and is no longer shared with a running job.

### Security

- Clients can never reach the loader: `:XNB#` is refused to them like every `:XN`, and the bridge drops every byte
  outside printable ASCII from client commands, so no loader frame can ride inside one.

## [v0.15.0] - 2026-12-01

### Added

- **Installer** for Windows, macOS and Linux: `install.ps1` / `install.sh` (one-liners in the README) find or install Python, set up PlatformIO and the toolchains inside the folder, ask for the boards and settings (axes, directions, currents, gears, MPU-6050, LCD and its languages, own WiFi, home WiFi, site) and write the git-ignored local config files, then build and flash the controller (ST-Link, refused below 3.0 V target voltage; SD-card steps for boards with a vendor bootloader) and/or the ESP32. `--check`, `--dry-run`, `--defaults`, `--config answers.json`, `--release` (signed release images). `docs/installer.md`.
- Bridge: `OAFE_HOME_WIFI_SSID` / `OAFE_HOME_WIFI_PASS` in `Configuration_bridge_local.hpp` add a home network to the saved list once (a delete in the app sticks).
- More controller boards, **built but not tested on hardware**: BIGTREETECH SKR Mini E3 V2.0 (`skr_mini_e3_v2`) and V1.2 (`skr_mini_e3_v1_2`), MKS Robin Nano V3.x (`robin_nano_v3`). Pins from the vendors' published pinouts; each keeps the vendor SD-card bootloader. `tools/build_boards.sh` builds them (the gate runs it).
- Marlin-style configuration: a fully commented `Configuration_local_<board>.hpp` example per controller board (axes, drivers, directions, currents, mechanics, limits, backlash, sensors, LCD, serial), one `#define` per line; on the bridge a board pins file (`include/boards/esp32s3_cam.hpp`) and a user config (`include/Configuration_bridge.hpp`, your values in the git-ignored `Configuration_bridge_local.hpp`). Every option: `docs/configuration.md`.
- Backlash defaults per motor (`RA_/DEC_/AZ_/ALT_BACKLASH_DEFAULT`) for Settings > Motors > Backlash.
- Supported-boards table (README, `docs/boards.md`) and a porting guide for people and LLMs (`docs/porting-a-board.md`).
- Phone page in French, German and Spanish besides English and Turkish: a language menu at the top right lists every language by its own name; the first visit follows the phone's language (English when it is not one of them), the choice is kept as before
- Adding a language is one file: `app/lang/<code>.js` (a copy of `en.js`, translated) plus one entry in `LANGS` in `app/text.js`; guide in `docs/adding-a-language.md`. English fills any key a language lacks
- `tools/check_app_text.py` compares every language with `en.js` (missing or extra keys, empty texts, sentences left in English, `{0}` placeholders, list lengths, the `LANGS` list) and checks that every key the page uses exists; it runs first in `tools/gate.sh`
- LCD languages chosen at build: `OAFE_LCD_LANG1` / `OAFE_LCD_LANG2` in the board config (`en`, `tr`, `fr`, `de`, `es`; default English + Turkish; `none` as the second = one language and no Language row). French, German and Spanish LCD texts are new; one file per language (`firmware/robin/src/core/ui/lang/`), only the chosen ones are linked.
- Link-time optimisation for the controller boards (`custom_oafe_lto` in `platformio.ini`, on by default).
- **User guide wiki** (English, source in `docs/wiki/`): hardware, installer and manual installation for Windows, macOS and Linux, onboarding to the first GoTo and photo, every LCD screen and phone page with pictures, camera and imaging, star catalog, updates, a field reference of every field and setting, troubleshooting, FAQ, glossary. The README is now short: quick install, index, supported boards, languages, safety, credits, licence. The screens are rendered by tools: `tools/lcd_render` (the real LCD UI code on the host), `tools/wiki_shots` (the phone page on a mock bridge), `tools/wiki_fields.py` (field tables from the sources).

### Changed

- `app/text.js` holds only the language list and loader; the texts live in `app/lang/` (one file each). The page loads English plus the chosen language only (about 18 KB gzipped each)
- Settings rows (firmware table) show their names and choices from the page's language file in every language but English, which still comes from the firmware
- Robin flash 196.7 KB -> 182.9 KB (robin_e3): an own parser for LX200 numbers replaces newlib's `strtod` (-11 KB), unused LCD texts dropped, the language tables trimmed.
- The LCD settings block grows from 80 to 182 bytes (101 free for later rows) with a stored row count (layout `0xA7`); boards keep their saved settings, the old block is rewritten once at boot (power-cut safe). The Language setting is now "first / second LCD language" (unchanged for English / Turkish builds).
- The LCD's hemisphere letters come from the language file (Turkish K/G/D/B as before; French, German and Spanish keep N/S/E/W, like the phone page).

### Fixed

- Release images are built from a clean export of HEAD (`tools/build_release.sh`, `-DOAFE_RELEASE`): a git-ignored local config (the bridge's WiFi passwords, a personal controller setup) can never reach a public image; such a build stops with an error.
- `robin-firmware.bin` is signed with the release key like the bridge image; `install --release` checks both signatures and the release version before flashing, keys its cache by tag and SHA-256 and downloads a changed file again. A release without the Robin `.sig` (v0.14.0 and older) is refused.
- The installer's controller file includes the committed example and holds only your differences, so later fixes to the example reach your build; an older full copy is offered a conversion (backup kept).
- Boards with flash-emulated EEPROM (SKR Mini E3 V1.2, Robin Nano V3, V2 without the chip) no longer stall the motors on a settings save: stores are written in one erase once the mount stands still and nothing tracks (a change made while tracking is lost at power-off until then). The Robin E3 (I2C EEPROM) is unchanged.
- A corrected home WiFi password from a later install reaches the bridge's saved list.
- Installer: gear values C would compute differently (`400 / 3`) are refused; passwords with `\"` and `//` read back exactly; LCD UI and bridge focus fall back to the firmware's defaults; a run with no terminal needs `--defaults` or `--config`; pyserial is never installed outside `.venv`; a Windows path with non-ASCII characters is refused early; it asks for the supply LED and warns about the ST-Link's 3V3 pin; the SKR Mini E3 V2 is flashed under reset; a controller-only run keeps the bridge's focus line in step.
- Phone page: the WebSocket connects at once instead of waiting for the language file (at most 3 s, then English).

## [v0.14.0] - 2026-11-30

### Added

- Backlash compensation on the Robin for RA, DEC, ALT and AZ (settings rows, editable from the LCD and the phone); the bridge handles guide-pulse DEC backlash and the focuser takes up its own backlash.
- Star catalog on the bridge's SD card (`/OAFE/CATALOG/stars.bin`): upload over WiFi from the page, or build it on the bridge from the original CDS Tycho-2 files (about 160 MB download, only after a tap on the "Star catalog missing" banner). The Tycho-2 data is never shipped with OAFE.
- SD card check and repair at every boot: missing folders are created, a file sitting where a folder belongs is renamed `.bad-n`, leftover `*.part` files are removed, never any user data; the result is in `boot-check.txt` and `/api/sd`.
- Release check: whenever the bridge gets internet (and every 6 h), it looks for a newer signed release and the page shows "Update available"; it never installs by itself.
- Telescope, eyepiece, Barlow and camera optics settings: derived pixel scale, field of view and exit pupil feed plate solving, guiding and the FITS headers (FOCALLEN, PIXSCALE, XPIXSZ, TELESCOP).
- White-balanced stack JPEG (grey-world gains from the stack, FITS data unchanged, gains in session.txt and a FITS HISTORY card; manual override in the optics settings) and an "Overexposed" warning when more than 1 % of a frame is near white.
- Public README, `THIRD_PARTY_NOTICES.md` and `licenses/`; the project is licensed GPL-3.0-or-later (upstream OAT files keep their MIT notice).

- Help everywhere on the phone page: a small ? button next to every control, heading and status field that is not self-evident (and on every row of the firmware settings table); a tap opens a short text in the current language above the STOP bar (Esc, X or a tap outside closes it, one at a time, desktop hover shows it as a tooltip). Any element with `data-help="<key>"` gets one (`app/help.js`); the texts (EN and TR, beginner level) are the `help_*` keys in `app/text.js`. `tools/check_app_text.py` checks that EN and TR have the same keys, that every help key the page uses exists and that every settings row has a text.
- Optics presets: Settings > Optics sets up the telescope (name, focal length, aperture), then its eyepieces and Barlows (add, edit, remove; "none" is always there), then a matrix of eyepiece x Barlow cells where each ticked cell is a preset with its pixel scale, field, magnification and a vignetting warning (prime focus: one preset per Barlow). Steps 2 and 3 wait for a saved telescope; **New telescope** starts empty.
- An **Optics** chip on the Status and Camera pages switches the preset in use. Every change of it (chip, Use, camera mode, unticking it, removing its eyepiece or Barlow) asks first with the new pixel scale; the bridge refuses it while an imaging session, a plate solve or guiding runs (`409 inuse`).

### Changed

- Exact library versions pinned for the Robin build; Messier positions that came from OpenNGC re-derived from SIMBAD.
- The bridge stores the optics with presets (NVS `OPT3`); a v0.13.0 copy (`OPT2`) keeps its telescope and lists, and its eyepiece / Barlow selection becomes the first preset, in use. `/api/optics` takes presets (`addPreset`, `delPreset`, `preset`, `namePreset`), list edits (`setEye`, `setBarlow`), `name` and `clear`; the old `eye` / `barlow` selection keys are gone and the Barlow list no longer holds a 1x entry. Removing an eyepiece or Barlow removes its presets; with no preset in use the pixel scale is unknown (solver: full range, guider: calibration scale, FITS: no optics cards).
- The project is now **OAFE (OpenAstroFirmware Extended)**, an unofficial project not affiliated with or endorsed by OpenAstroTech. The Robin code moved to `firmware/robin/`, the bridge to `firmware/esp32/`; the GitHub repository keeps its name `oae-firmware` for now. Entries below keep the old names (`OAE`, `bridge/`, `firmware/`).
- The bridge's own WiFi is `OAFE-Bridge` (password unchanged: rejoin it once) and the page is at `http://oafe.local`.
- SD card folder `/OAFE`: at the first mount the bridge renames an existing `/OAE` to `/OAFE` with all its data; when both exist it leaves `/OAE` alone and says so in `/OAFE/boot-check.txt`.
- Planes are switched off for now (`OAFE_PLANES` 0): the bridge makes no ADS-B requests, the plane routes answer 404 "disabled" and the page hides the Planes section. The code stays.
- Kept on purpose (formats in the field): the signed-image prefix, the `OAESTAR1` catalog header (old `stars.bin` files stay valid), `DCIM/OAE_nnnn.jpg`, the bridge's saved settings. The page's saved site and language survive only at `http://192.168.4.1` (a browser keeps them per address: `oafe.local` starts fresh, set the site once).

## [v0.13.0] - 2026-11-30

### Added

- Plate solving on the bridge: a short RAW exposure matched against Tycho-2 (`OAE/CATALOG/stars.bin`, built by `bridge/tools/make_catalog.py`, copied with a card reader) near the mount's position; Sync and Solve + GoTo again on the Camera page (`/api/cam/solve`).
- Polar alignment by plate solving: solve, turn RA (limit-checked), solve again; the ALT/AZ error in arcmin with direction hints; Correct ALT once per result through the ALT motor.
- Autoguiding: calibration against RA/DEC, guide pulses (`:Mg`) from the imaging session's frames or short exposures (`/api/guide`), and a Guide panel with a graph. Any STOP, GoTo, park, home, jog or tracking off ends it.
- Dark sessions (Session panel "Dark"): master darks in `/OAE/DARK/<exp>s_g<gain>_dark.fits`, subtracted from matching lights.
- Every stack's JPEG is the full 2556x1920 frame in colour (bilinear demosaic, own baseline JPEG encoder, strip by strip); the phone shows and downloads full-size files (RAW frames, FITS, session.txt) through a chunked `/api/cam/file`.
- Easy start: Home + level offer, the 3 best of 50 alignment stars plus the Moon and planets with Alt/Az and a compass hint, GoTo, centre (pad or Solve & Sync), SYNC, and a second body with its offset.
- The bridge sets the Robin's date and time from SNTP over a joined hotspot when no phone set it and the mount is not synced.
- Planes (experimental): ADS-B (adsb.lol) through the bridge, a list with Alt/Az, and bridge-side plane tracking with strict stops (any STOP, LCD, stale data, low, too fast, flip limit, 3 min).
- Robin: Settings > Motors (LCD and phone): current, hold, Stealth/Spread, invert, speed and acceleration per motor, and the RA/DEC steps per degree; applied at once and stored (settings block 0xA5, power-cut safe migration).
- Robin: an optional second MPU-6050 (0x69) on DEC (`:XLD#`, `:XLCD#`); Home + level runs RA, DEC, ALT.
- Bridge updates from GitHub: Settings > Update checks and installs the latest release over a joined hotspot.

### Changed

- Bridge updates accept only Ed25519-signed images (the release key is kept outside the repo); the offline form takes the `.bin` and its `.sig`; an older or the same version needs a confirm naming both.
- Updates, their reboot and WiFi scans wait while the mount moves (read from the Robin's `:XU`) and while guiding, plane tracking or a solve runs; phone updates also wait for imaging, stacking and downloads.
- Sessions drop frames for the first 60 s (the sensor settles); session.txt logs hot pixels per frame.
- One shared outbound HTTPS slot (GitHub, ADS-B); httpd sockets go from 6 to 5; the bridge has one `:XU#` poller.
- The offline catalog was checked row by row against Hipparcos, IAU star names and OpenNGC: 31 Messier positions corrected (M44 was 19' off, M25 8.5', M50 8', M45 6.6') and the M8/M23 magnitudes fixed.

### Fixed

- A client that sent only `:XSM1#` and dropped no longer leaves tracking off.
- A STOP can no longer be followed by a GoTo from Re-centre, Easy start, Point GO or Solve & Sync; the polar turn's Stop writes `:Q#` at once; Sync refuses a stale solve ("moved").

## [v0.12.0] - 2026-11-30

### Added

- `GET /api/info` adds `staIp`, `staRssi` and `join` (`idle`, `scanning`, `joining`), and the Network page shows the hotspot link (name, signal, address, or searching).
- Imaging sessions on the camera: long RAW exposures (0.01-50 s, set through the OV5640's timing registers) saved to the SD card as FITS (`OAE/RAW/<id>/`, with a `session.txt` log), then stacked on the bridge by star alignment into a 32-bit FITS and a stretched JPEG preview (`OAE/STACK/`). `POST`/`GET /api/cam/session`, `POST /api/cam/stack`, `GET /api/cam/file`. Session panel on the Camera page (EN/TR).
- Bench build `-DOAE_SESSIONTEST`: formats the card and runs a list of sessions over loopback.
- Robin MPU-6050 on the RA axis: calibrate (typed polar-axis angle), Level ALT to the latitude, Home RA by gravity, and a startup Home + Level (LCD Settings > Level, phone Setup, `:XLGS#`, `:XLH#`, `:XLA#`, `:XLR#`, `:XLC<deg>#`).
- Phone-first page: bottom tab bar, STOP pinned above it (and above the iOS keyboard), safe-area insets, 16 px inputs, 44 px targets, a sticky GO/SYNC card on Point, red sliders and checkboxes, and a live view that fits the screen.

### Changed

- Bridge auto-join with its own access point up (Own WiFi On, or Auto after its fallback): it looks for the saved hotspots 10 s after the access point comes up or empties, then every minute (was every 10 s), and joins the strongest one seen at -80 dBm or stronger (was list order; the order now only breaks ties) while the access point stays up. Nothing searches or joins while a phone is on the access point, not even after a lost link or a list edit, and a phone joining aborts a running search or join; a hotspot that fails 3 times in a row is skipped for 10 minutes. With Own WiFi Off nothing changes.
- Photos use the sensor's best: captures start at the finest JPEG quality (coarser only when the frame buffer overflows); the frame size and quality settings are the live view's only.
- The SD card runs at 40 MHz (about 2 MB/s writes instead of 1.5).
- Camera settings, captures, autofocus, SD format and phone updates wait while an imaging session or its stacking runs.
- Settings rows carry decimals (`:XCL` field 14) and `:XCN#` is 8; the stored settings block widens (marker 0xA4, old blocks still load; layout changes are power-cut safe).
- Manual slew mode: `:XSM1#` arms it and a speed starts the run; any GoTo, home, park, MoveSteps or `:Mx` disarms it, and speeds are ignored while those run. The Robin UART RX buffer goes from 64 to 256 bytes.
- An imaging session is refused (507 "space") when it would not fit the card; `/api/cam/file` is capped at 256 KB and refused during a capture write or format.

### Removed

- The microswitch homing plan and the built-in object list (user decision).

### Fixed

- `:Q#`, `:Qx#` and the LCD STOP ramp a manual slew down; `:Q#` can no longer hang the Robin; manual slew mode runs at all; a GoTo, park or home after a manual slew no longer creeps past its target.
- The bridge stops a client's manual slew (`:Qe#`/`:Qn#`) when it disconnects.
- Every STOP (`:Q#`, `:Qa#`, `:Qe/w/n/s#`, LCD, phone) ends a level or home run; Stop also cancels stacking.
- The autofocus plot shows again.

## [v0.11.0] - 2026-11-29

### Added

- Phone pages: Status, Main menu, Point (offline catalog of 110 Messier objects and 120 bright stars, Sun, Moon and planets, GO and SYNC), Adjust (step lists, hold-to-move pad, focuser, autofocus), Camera, and Settings (Setup with the clock set automatically from the phone and the site taken through the GitHub Pages GPS hop, which sends only after a tap, or typed; Mount settings from the firmware table; Network; SD; Update). STOP is on every page. English and Turkish.
- Robin: the `:XU` UI state, the `:XC` settings table and the step lists (`docs/lx200-extensions.md`), and a Polar alt row on the LCD Setup screen.
- Camera live view (MJPEG on port 81, one viewer), `GET`/`POST /api/cam`, and `POST /api/cam/capture`, which saves full-resolution JPEGs to the SD card's `DCIM/`.
- The bridge drives the camera module's focus motor (ULN2003 on GPIO 1/14/21/47) and answers the LX200 focus commands itself. The LCD Focus axis drives it through the new `:XNF` poll. `GET`/`POST /api/focus`. The Robin's own focus output is off in the example config.
- Autofocus: `POST`/`GET /api/focus/auto` sweeps the focuser, measures the star HFD in the live view, fits the V-curve and moves to best focus. STOP ends it.
- GitHub Pages workflow for the GPS hop (enable Settings > Pages > Source: GitHub Actions, and allow `main` in the github-pages environment).
- On-device self-test build (`-DOAE_SELFTEST`).

### Changed

- Motor currents and coil resistances for the fitted motors. `RA_STEPPER_SPR` is now 200 * 9 (RA moved and tracked at 2x before). A stored RA steps/deg equal to the old default is dropped at boot.
- The Robin runs at 72 MHz from the HSE crystal and falls back to 64 MHz from the HSI. The ADC clock is within spec.
- LX200 `:MS` runs the LCD's GoTo checks (date and time set, no driver fault, minimum altitude, Sun) and replies `1<reason>#` when it refuses. Synced and the last target follow LX200 syncs and time and site changes.
- The Drivers page shows per-coil open-load percentages and the sample count.
- The HTTP session pool goes from 7 to 6 sockets to make room for the live view.

### Fixed

- A client's held jog or focus run stops when that client disconnects. GoTo, tracking, park and home always continue on the Robin.
- The page latches STOP while offline and sends owed stops again after a dropped link.
- An LCD click during a phone focus move or autofocus stops only the focus.
- LCD focus STOP is repeated until confirmed and never delivered late.
- Refused POST replies reach the phone instead of a TCP reset.
- A capture too big for the camera buffer retries at a coarser JPEG quality.
- USB log prints no longer block for 2 s when the PC stops reading.
- Live view frames have a 2 s deadline, so a slow viewer cannot stall the camera.

## [v0.10.0] - 2026-11-29

### Added

- Bridge: the phone page is built into the firmware (`bridge/tools/embed_app.py` gzips `app/` at build time and the
  page is served from flash), so one `firmware.bin` updates firmware and page together and they always match.
  `http://oae.local/update` is a bare firmware uploader that works even if the page is broken.
- Bridge: up to 5 phone hotspots are saved and the bridge joins the first one in the list that it can see (list order
  is the priority; a new order applies at the next join). Add, remove and move up on the Network page
  (`GET`/`POST /api/wifi`). The hotspot saved by earlier versions becomes the first entry. Hotspot scans wait while the
  mount is moving, stop when a move starts, and run at most once a minute while a phone is on the bridge's own access point.
- Bridge: microSD size, free space and format from the phone (`GET /api/sd`, `POST /api/sd/format`, FAT32 after a confirm
  step; it may take a while on a big card). SDMMC 1-bit on GPIO 38-40. Bridge only, not on the Robin LCD. Not yet
  tried with a card.
- Bridge: WebSocket clients are pinged every 5 s; a client silent for 12 s (a locked phone) is dropped so its slot frees.
- Phone page: night theme (black and dim red, no white areas), home-screen icon and web manifest with an "Add to Home
  Screen" how-to (EN/TR; a bookmark, since plain HTTP cannot install), saved-networks list, SD section.

### Changed

- Bridge: `/api/update` takes the firmware only (`target=app`); the LittleFS page image, its upload and
  `bridge/tools/build_fs.sh` are gone. LittleFS is kept for data and is formatted if it fails to mount.
- Phone page: the page/firmware version-mismatch warning is gone (they ship in one image).
- Bridge: `/api/info` reports the real bridge version (it said 0.1.0 since v0.9.0) and the joined hotspot (`sta`).

## [v0.9.0] - 2026-11-29

### Added

- ESP32-S3 bridge (`bridge/`), first full build, host-tested and booted on the board (own access point up); not yet bench-tested with a phone and the Robin: it serves the app over plain HTTP at `http://oae.local` or `http://<ip>` (no HTTPS, no certificates, nothing to install on the phone) and carries the mount's LX200 commands over a WebSocket (`/ws`) and over TCP :4030 for Stellarium. Phones and Stellarium share the mount at once: the bridge sends one command at a time to the board, STOP always goes first, a GoTo target is held for the client that set it (2 s), and a silent or vanished client never stalls the others. Up to 2 browser pages and 2 Stellarium connections.
- Own WiFi default name and password: **`OAE-Bridge`** / **`oae12345`**. First run: join it, open `http://192.168.4.1` (or `http://oae.local`) and change the password on the Network page, where the phone hotspot name and password are also stored; a banner warns while the default password is in use. Own WiFi stays **On** by default.
- App page (`app/`, English and Turkish): connection state, Network form, default-password banner, version mismatch warning and an Update form.
- Updates from the phone with no PC: upload the bridge firmware `.bin` or the app's LittleFS image on the Update form (`/api/update`); a wrong file is refused and the old image keeps running. `bridge/tools/build_fs.sh` builds the app image.
- One config header, `bridge/include/BridgeConfig.hpp`, holds the bridge's pins and tunables (rebuild and flash to change). The ESP32 end of the Robin link is GPIO41 (RX) and GPIO42 (TX).
- A page from another website open on the phone cannot drive the mount: the WebSocket and the update and WiFi calls accept a browser only from the bridge's own address, and TCP :4030 closes connections that do not start like LX200.

### Changed

- Updates refuse while the mount was moving in the last 5 s, an upload is capped at 120 s, and the bridge's built-in page (shown when no app is loaded) has its own update form, so a failed app upload never needs a PC.
- Docs: the bridge is plain HTTP with no certificate authority (replaces the HTTPS/WSS plan), phone GPS is planned through one GitHub Pages page or typed, and several clients share the link (replaces one client at a time). `bridge/CLAUDE.md` added.

## [v0.8.1] - 2026-11-29

### Fixed

- ESP32-S3 bridge and bench spike boot on the real board: its 16 MB XMC flash made the stock bootloader reboot in a loop (no app, no WiFi, no USB output). A build step (`bridge/tools/patch_xmc_bootloader.py`) patches the bootloader to skip that startup check and fails the build if the pattern is not found; flash mode is now `dio` with 8 MB OPI PSRAM, flash size 16 MB, serial on the native USB port. The spike prints a status line every 2 s. Board facts in `docs/wiring.md`.

## [v0.8.0] - 2026-11-29

### Added

- Settings > Drivers: a TMC2209 check for RA, DEC, AZ and ALT. A click reads GSTAT over each driver's UART, proves a write lands (IFCNT), and makes a short out-and-back move in spreadCycle (150 full steps each way at 50 full steps/s, about 3 s a leg) while sampling DRV_STATUS, then restores the chopper mode and speed once the axis stands still. A driver that reports Reset is not moved. A boot driver fault does not lock the page: that driver reads No UART. Each axis shows No UART, Short A/B, Overtemp, Drv err, Reset, Open A/B/A+B, Hot, No data or OK, with the raw DRV_STATUS and GSTAT in the footer. Any STOP or other motion ends it. GSTAT is cleared at boot, so Reset means the driver lost its settings since then; Reset and Drv err stay until reboot.
- ESP32-S3 bridge, in progress (not functional on the device yet): `bridge/` PlatformIO project with host-tested core — LX200 framer and reply-shape table, an arbiter that lets several clients (web app, Stellarium) share the Robin link with STOP first and one in-order reply per command, `:XN` status polls, WiFi Auto/On/Off policy with NVS credentials and `oae.local`. A bench test sketch in `bridge/spike/`. Design and plan: `plans/archive/bridge-webui/`.

## [v0.7.3] - 2026-11-29

### Changed

- **Own WiFi defaults to On**: the ESP32 bridge always runs its own access point unless Settings > Network is set to Auto (hotspot first, own access point after ~20 s) or Off. Boards with saved settings keep their stored choice; a blank store or `:XFR` factory reset loads On.

## [v0.7.2] - 2026-11-28

### Changed

- Adjust page: long press goes to the main menu. Clicking through the axes ends on an **Options** stop; click there opens the options, which start with an **Axis** row (preset to the axis last moved) that Step size and the home row act on. The Main menu row is gone.
- **Set <axis> home** (was Set home here) sets only the chosen axis: RA zeroes RA and its sky reference, DEC zeroes DEC, AZ and ALT are zeroed and stored, Focus is zeroed. Set home all still sets every axis.
- Both home confirms return to the Adjust page on the chosen axis, with HOME SET in the header.

## [v0.7.1] - 2026-11-28

### Changed

- Time editor edits seconds too (hh:mm:ss): set the seconds to match your watch and click to save; the old "click at :00" footer is gone. Untouched seconds keep the value from when the editor opened.
- Setup's Time row and the screensaver clock show hh:mm:ss.

## [v0.7.0] - 2026-11-28

### Added

- Adjust options: **Set home all** sets home on every axis at once: RA and DEC as Set home here, AZ and ALT zeroed and stored like upstream, Focus zeroed. Same idle-only lock and confirm screen.

### Changed

- Adjust page: step size is kept per axis, with lists that suit each motor (RA and DEC 10, 100, 1 000, 10 000, 50 000 steps; AZ and ALT 100, 1 000, 10 000, 60 000, 300 000; Focus 1 to 10 000 as before). The JOG SLOW / CENTER / FIND / MAX options are gone from the onboard screen; LX200 jogging is unchanged.
- Adjust options end with a Main menu row; long press on the options returns to Adjust.
- ALT runs at 200 full steps/s and 100 full steps/s² (was 400 and 200): 6 400 microsteps/s was above the 5 kHz stepper interrupt.

### Fixed

- Long press on the Adjust options went to the main menu instead of back to Adjust.
- Stopping a move on the Adjust page jumped to the status screen; it now stays on Adjust, and knob turns are ignored while the stopped axis slows down.

## [v0.6.2] - 2026-11-28

### Fixed

- DEC moved only about 8 degrees of its 135 degree limits on the Robin E3: `DEC_TRANSMISSION` came out as 1/16 because `Configuration.hpp` sets `DEC_PULLEY_TEETH 16` before the board file's OAE default of 1, giving 125 instead of 2000 DEC steps per degree. The Robin E3 board file now sets `DEC_TRANSMISSION 1.0f` (OAE DEC is a geared motor, no belt). AZ (64 054 steps/deg) and ALT (59 479 steps/deg) were checked on the board and are correct.

## [v0.6.1] - 2026-11-27

### Changed

- Supply-sense divider bottom resistor 10 kΩ instead of 4.7 kΩ (`SUPPLY_SENSE_RBOT 10000`): about 38 ADC counts per volt instead of 28, and only two common parts; 30 V still reads below 3.3 V at PA1.

## [v0.6.0] - 2026-11-27

### Added

- Supply voltage auto-detect (`SUPPLY_SENSE 1`, on in the example config): a 100k / 4.7k divider plug on the unused bed-thermistor socket J8 (PA1, `docs/wiring.md`) is read every 500 ms (16 samples, smoothed, Vdd assumed 3.3 V). Settings > Supply gains **Auto** (the default with the sense on and a blank store; upgraded boards keep their manual voltage): it applies 12 / 15 / 20 / 24 V once a reading inside a window (10.5-14.2 / 14.2-16.5 / 18.5-21.5 / 22.5-25.5 V) holds for 2 s, with 0.3 V hysteresis at the 12/15 edge, and only while the mount is not moving; gaps, out-of-range or no valid reading keep the last voltage. The row shows the applied choice and the measurement, `Auto 15 15.1` / `Auto 15 --` (TR `Oto`); leaving Auto starts at the applied voltage, manual rows add the measurement (`15 V (15.1)`). `SUPPLY_SENSE_CAL` for a one-time meter calibration.
- `hardware/camera-cap/`: parametric OpenSCAD magnetic camera module (replaces the earlier cap and head) on kinematic eyepiece rings: one ring per eyepiece (25 / 12.5 / 8 mm; thumbscrew sleeve, three radial 90 degree V-grooves for 5 mm steel balls, three magnet pockets, key notch, light lip; its height carries the eye relief) and one module (island with balls, magnets, light-tight labyrinth and OV5640 nose; tray for the ESP32-S3 CAM, ULN2003 board and USB-C breakout; wall windows for USB-C and the motor plug; vents; lid). Parts: `ring`, `module_base`, `module_lid`, `assembly`, `exploded`; README with what to buy, magnet polarity and centring.
- `hardware/camera-arm/`: parametric OpenSCAD swing-away camera arm, a second camera mount next to the cap. Split collar on the Barlow body with a magnet-detented vertical hinge (0 and 90 degrees, printed hard stop at 0), an arm with a vertical dovetail rail (28 mm of Z travel, engraved marks for 25 / 12.5 / 8 mm), a cup with three nylon centring thumbscrews (about +-2 mm) and a light-shield skirt, and an ESP32-S3 CAM plate on the post. Heights and eye relief are estimates until measured.

### Changed

- LCD settings block marker 0xA1 -> 0xA2 (Supply 0 = Auto, 1..4 = 12/15/20/24 V). An older block still loads with every value kept (its supply index moves up by one); it is rewritten in the new layout on the next change. Downgrading to v0.5.0 or older resets the LCD settings (language, minimum altitude, beep, supply, Own WiFi) to their defaults.
- Camera module powered by its own Mini-360 buck converter (5.1 V) fed with 15 V over the USB-C cable's VBUS (the Robin no longer powers it); focus stays a stock 5 V 28BYJ-48 on the ULN2003 in the module. Module now 60 x 55.2 x 36.2 mm, about 51 g. Cable safety note updated ("15 V – NOT USB").
- `hardware/camera-cap/`: compact camera module centred on the optical axis (boards stacked: OV5640, ESP32-S3 CAM, ULN2003 driver; about 60 x 55 x 36 mm and 47 g, centre of mass 2.8 mm off the axis, was 103 x 60 x 27 mm side by side): folded camera ribbon, driver on posts (`driver = "board" | "dip"`), USB-C and the JST-XH motor socket on one end wall (`port_side`); rings unchanged.
- The focus 28BYJ-48 moves from the Robin's ULN2003 (group B) into the camera module: it plugs into a ULN2003 board there, driven by the ESP32 (decision and power budget in docs only: `docs/wiring.md`, `docs/architecture.md`; ESP32 firmware follows in the bridge slice). The Robin's focus code stays as a fallback.

## [v0.5.0] - 2026-11-26

### Added

- LCD Settings > Network page: the ESP32 bridge's mode (Hotspot, Own WiFi, Connecting, Off, or No bridge after 5 s without a status), WiFi name (up to 20 characters), IP address, clients and, in Hotspot mode, the signal; plus the Own WiFi choice (Auto / On / Off), changed with a click. Long press goes back; a click while the mount moves still stops it.
- LX200 `:XN` commands for the bridge (polled about once a second): `:XNM<mode>,<clients>,<rssi>#` status, `:XNI<a.b.c.d>#` address, `:XNN<name>#` WiFi name (`:XNM` and `:XNI` reply `1`, or `0` when malformed; `:XNN` always `1`), and `:XNG#` returning the Own WiFi choice (`0#` Auto, `1#` On, `2#` Off). Every value is checked strictly; the name is cut to 20 printable characters.

### Changed

- The LCD settings (language, minimum altitude, beep, supply voltage, Own WiFi) are kept across power cycles in their own block of the EEPROM store (AT24C32, flash fallback), written only when a value changes. The stored supply voltage is applied at boot; a blank or invalid store keeps the defaults and `SUPPLY_VOLTAGE`.
- Both phones link over WiFi (phone hotspot first, the bridge's own access point as fallback); Bluetooth is dropped. One ESP32-S3 CAM on the telescope does camera and bridge, linked to the Robin by a USB-C cable that carries serial, not USB (docs/wiring.md, README safety section).

## [v0.4.0] - 2026-11-25

### Added

- ALT motor on the Robin E3 E socket (bipolar-modded 28BYJ-48, TMC2209 UART on PC11), with the AZ numbers: 91 mA RMS, hold 30 %, released when idle, 2048 steps x 16 microsteps, steps per degree from upstream's OAE ALT formula. EN stays high until the UART current is set, a failed UART test refuses every ALT move without changing position, and the build stops with `#error` unless `UART_CONNECTION_TEST_TXRX` is 1.
- Focus motor on a ULN2003 board (stock unipolar 28BYJ-48 on ULN group B: PA7, PC4, PC5, PC10, 5 V and GND from EXP1): new `DRIVER_TYPE_ULN2003`, AccelStepper half steps with the 28BYJ-48 coil order, 4096 half steps per turn, 800 half steps/s, 1000/s^2. The coils are released when idle unless `FOCUSER_ALWAYS_ON` is 1. No UART, current setting or fault detection; the build refuses ULN2003 on RA, DEC, AZ and ALT and on other boards.
- LCD Adjust: ALT axis between AZ and Focus (only when fitted), with its position and the step in degrees. A failed ALT driver refuses only ALT moves ("ALT DRIVER FAULT"), ALT step moves count as moving and STOP stops them. LX200 `:MXl<n>#` (upstream's ALT letter) moves ALT by steps, now through the same driver check.

### Changed

- The supply setting (LCD Settings and `SUPPLY_VOLTAGE`) offers 12, 15, 20 and 24 V instead of 12 or 24 V (15 V for USB-PD power banks). Every TMC2209 UART axis gets its stealthChop PWM offset for the real voltage, and the slew speed cap is `min(1, SUPPLY_12V_SPEED_FACTOR * V / 12)`: 70 % at 12 V, 87.5 % at 15 V, full from 20 V.
- The E socket carries ALT instead of the focuser, and AZ has its own pin defines on the Z socket (it no longer borrows ALT's). The focuser moves from the E socket's TMC2209 to a ULN2003 board, and the example config enables AZ, ALT and the ULN2003 focuser.

### Fixed

- AZ TMC2209 gets the same quiet settings as RA and DEC: stealthChop at all speeds, PWM at 47 kHz, TOFF 3 with TBL 2, and hold-current ramp-down.

## [v0.3.0] - 2026-11-10

### Added

- LCD Adjust page: turn moves RA, DEC, AZ or Focus by the chosen step size (1 to 10 000 steps, coalesced per tick) or jogs at SLOW to MAX; click picks the axis, hold opens Step size, Sync on target, Set home here (idle only, confirm) and Go home. Shows the axis position and the step in degrees; a failed AZ/Focus driver refuses the move; click or hold while moving still stops.
- Firmware groundwork for the Adjust page: a move-by-steps UI action (same `Mount::moveStepperBy` as LX200 `:MX`), AZ/Focus/position fields in the UI snapshot, and Set home here that works before date and time are set.
- Focus motor on the Robin E3 E socket (bipolar-modded 28BYJ-48, TMC2209 UART, 91 mA RMS, 16 microsteps). EN stays high until the UART current is set, a failed UART test refuses every focus move without changing position, and the build stops with `#error` unless `UART_CONNECTION_TEST_TXRX` is 1.
- LCD: AZ and Focus moves count as moving (the bar shows STOP and any click or hold stops them), and step moves accumulate instead of restarting.

### Changed

- RA and DEC step moves (`:MX`) resume tracking only if it was on before; from idle they stay idle (upstream started tracking on arrival).
- LX200 park `:hP#` goes home with tracking off and unpark `:hU#` is a no-op on the Robin E3 (there is no parked state).
- LCD menus are Track here, Point, Adjust and Settings. Point merges GoTo, Sync and Sync on target: RA, Dec, then a confirm screen where the knob picks GO or SYNC. Setup (date, time, UTC offset, position) moved under Settings, Jog and Home/Park rows are gone, and a long press goes back one level on every screen (it still stops a moving mount).

### Fixed

- Go home (LCD) and park `:hP#` now end idle at the markers: RA and DEC stop exactly at step 0, tracking stays off and the tracker-off catch-up move (which blocked the main loop and ran RA past the markers) is skipped.
- Adjust moves exactly the step size per detent (the knob's fast-turn x5 now only applies in menus and editors), and a click in the same tick as a step move is STOP instead of cycling the axis.
- Focus TMC2209 uses the same TOFF/TBL, PWM frequency and supply-voltage PWM offset as the other axes, and its EN pin never goes low after a failed UART test, also with `FOCUSER_ALWAYS_ON 1`.

## [v0.2.1] - 2026-11-10

### Changed

- RA and DEC TMC2209 are quiet at standstill and while tracking on the Robin E3: stealthChop (spreadCycle only above `TMC_TPWMTHRS`), PWM at 47 kHz (`TMC_PWM_FREQ` 2), hold current 50 % of run (`RA_HOLD_PERCENT`, `DEC_HOLD_PERCENT`) after 0.44 s of standstill, and TOFF 3 with TBL 2 instead of TOFF 1.
- LCD beeps are about a third as long and quieter: tone moved off the buzzer resonance to 6 kHz (`BEEP_TONE_HZ`) and all durations scaled by `BEEP_SCALE_PERCENT` (default 35: tick 7 ms, error 2x21 ms, long 140 ms).

### Fixed

- Inverted LCD text (selected rows, alert bars) drew as solid blocks; glyphs are now transparent over the XORed box.
- The LCD redraws within about 30 ms of knob input, sends only the changed rows, and drives its pins with direct register writes (`LCD_SPI_HALF_PERIOD_NS`, optional `LCD_SHOW_FRAME_MS` timing readout).
- Knob direction inverted by default for the stock Ender 3 LCD on the Robin E3 (`ENCODER_INVERT 1`).
- TMC2209 UART reads never got a reply on the Robin E3, so every driver failed its connection test. With the board's 20 kΩ pull-down on PDN_UART, `SoftwareSerial::listen()` before the request glitched the line low ahead of the sync byte and the driver dropped the request. Now the line stays driven high for the whole request and the code listens only after it has gone out (`src/TmcHalfDuplex.cpp`).

## [v0.2.0] - 2026-11-10

### Added

- LCD safety behaviour: STOP from the screen stops all motion including tracking and leaves the mount idle (no tracker-off catch-up move); a driver fault locks GoTo, Jog, Sync and Home/Park moves (only "Stop tracking" stays live) and names the failing axis (RA, DEC or DRIVER); GO re-checks min altitude, Sun distance and input at the click; Sync confirms are armed after 600 ms like GO; Unpark needs date and time; UI "Go home" shows HOMING and ends idle. A failed AZ driver refuses every AZ move without changing its position, and AZ on TMC2209 UART requires `UART_CONNECTION_TEST_TXRX`.

- AZ axis on the Robin E3 Z socket for a bipolar-modded 5 V 28BYJ-48 on a TMC2209 in UART mode (peak 150 mA, 91 mA RMS actual, 2048 SPR at 16 microsteps, hold 30 %, released when idle): `AZ_*` pins, `AZ_COIL_RESISTANCE_OHM` for the 12/24 V PWM_OFS, and AZ stays disabled when its UART does not answer (`enableAzMotor()` no longer re-enables it on VREF current); ULN2003 stays selectable.
- LCD screens: GoTo (RA/Dec editors prefilled with the last target, Alt/Az/Sun confirm armed after 600 ms, refused below min altitude, near the Sun or on invalid input), Sync and Sync on target (offset, BIG JUMP frame above 5 deg, SYNCED), Setup (date then time fast path, hh:mm at :00, UTC offset, latitude/longitude with N/S E/W letters, "Clears Sync. Sure?" before date/time/UTC/longitude changes after a Sync), Jog (submenu, 300 ms auto-stop, stale turns dropped, SLOW/CENTER/FIND/MAX rates), Home/Park (Unpark only when parked, Set home confirm, PARKING/HOMING with STOP), Settings from a row table (language, min altitude, beep, 12/24 V supply), Turkish throughout and a width lint over every screen in both languages; host-tested.
- Onboard LCD and knob on the Robin E3 (`USE_LCD_UI`): U8g2 ST7920 canvas, EXTI encoder with click, long press and queued buzzer, `UiMountAdapter` mapping UI actions to Mount calls, non-blocking `Mount::startPark()`, `isDateSet()`/`isTimeSet()`, boot UART-test fault code, `SUPPLY_VOLTAGE` 12/24 V (`Mount::applySupplyVoltage`: 12 V speed factor and TMC2209 PWM_OFS), `TIMER_TONE=TIM4`.
- `core::UiController` for the 128x64 LCD: status screen with alert bar and transient headers, main menu with a fixed row-0 motion slot, locked rows until date and time are set, STOP on any click or long press while the mount moves, 500 ms click ignore after the motion slot changes, fault and reboot pages, screen saver; host-tested.
- `core::Canvas` drawing interface with font metrics (128x64 LCD), and `core::FieldEditor` extensions: back (previous group), hh:mm kind, hemisphere letters for latitude/longitude. The DWIN frame encoder is removed.
- EN/TR UI text table `core::uiText` (ASCII, no diacritics) and `core::FieldEditor` for time, RA, Dec, latitude, longitude, date and integer fields with range clamping, host-tested.
- `core::SkyMath`: alt/az conversion, low-precision Sun position, angular separation and `checkTarget` (refuses targets below the minimum altitude or within 15 deg of the Sun), host-tested.

### Fixed

- docs/wiring.md: Ender-3 EXP1 header pin map for the screen cable (encoder on pins 3 and 5), EXP1 pins 1 and 2 swap, EXP2 positions of PB13/PB14/PB15, EXTI lines 0 and 11 reserved by the knob; architecture diagram and bench checklist (time `canvas.flush()`) updated.

## [v0.1.1] - 2026-11-10

### Fixed

- `robin_e3` USB serial (`Serial`) now runs on USART1 PA9/PA10 as intended; it had been built on USART2
  (PA2/PA3), shared with the bridge `Serial2`, so the USB port never came up. Receive verified on the
  bench; transmit to the PC still shows nothing on our board (board-level PA9 → CH340 path, see BACKLOG).

## [v0.1.0] - 2026-11-10

### Added

- Project scaffold: README (unofficial notice), CLAUDE.md, BACKLOG.md, architecture and wiring
  docs, plans folder.
- OpenAstroTracker-Firmware v1.14.0 imported into `firmware/` (upstream commit `6a40302`).
- Local toolchain and native test gate: `tools/gate.sh` (puts the bundled MinGW on PATH, runs
  `pio test -e native`, then `pio run -e robin_e3` once that env exists); PlatformIO core dir
  pinned to `.pio-core`. Native baseline: 342/342 tests pass on GCC 16.2, no warning
  suppressions needed.
- MKS Robin E3 board `robin_e3` (STM32F103RC): `ststm32@20.0.0` (STM32duino core 4.30000.0, arduino-stm32 3.0.0), board id 3001, pins file and committed example config, stepper ISR on TIM6 at 5 kHz (`static_assert` on the period), TMC2209 single-wire UART pins for SoftwareSerial on TIM7, JTAG off / SWD on at the top of `setup()`, serial polled each loop. Builds clean: RAM 5220 B (10.6 % of 48 KB), flash 97304 B (37.1 % of 256 KB) at `-O2`.
- TMC2209 single-wire UART verified on `robin_e3`: SoftwareSerial (STM32duino core 4.30000.0) treats RX pin == TX pin as half-duplex, and RA/DEC drivers are configured before the stepper timer starts. The core gives TIM6 and TIM7 the same NVIC priority (14, no sub-priority), so the stepper timer is now set to priority 15 and cannot delay SoftwareSerial bit timing.
- Persistent store on `robin_e3`: header-only `core::I2cEeprom` (AT24C32, big-endian address, write-on-change, 10 ms ack-poll, bounded probe) behind `EEPROMStore`, with STM32duino flash emulation as fallback when the chip does not answer at boot (I2C PB7 SDA / PB6 SCL). Host-tested with a fake bus.
- LX200 on both serial ports of `robin_e3`: USB `Serial` and the bridge `Serial2` (USART2, 115200) are polled every loop, each with its own command buffer (`SerialBuffer`), so partial commands never mix. An over-long command (more than 31 characters before `#`; the longest real command, `:SY`, is 21) is now dropped up to its `#` on every board instead of its tail being run as a command; the bridge port never carries debug output.
- `robin_e3` example config enables `UART_CONNECTION_TEST_TXRX`: an RA/DEC driver whose TMC UART does not answer is disabled (EN high) instead of running on the board's VREF current. Unused Z/E driver EN pins are driven HIGH at boot, and the I2C pins come from `I2C_SDA_PIN`/`I2C_SCL_PIN`.

### Security

- LX200 `:SC` rejects month outside 1..12 and day outside 1..31 (reply `0`); the date-to-JD helper returns 0 for a month outside 1..12 instead of indexing out of bounds.
- LX200 set commands (`:Sr`, `:Sd`, `:SY`, `:St`, `:SL`, `:SH`, `:SHL`) reject hours >= 24, degrees > 90 (DEC, latitude) and minutes/seconds > 59 (reply `0`).
- GPS acquire command timeout is parsed with `strtol`; negative or unparsable values use the 2 min default and anything longer is clamped to 120000 ms.
- Serial polling is bounded to 64 bytes per port per loop, and an over-long LX200 command is ignored in full (including any ACK inside it) until its `#`.
- Settings store: a failed AT24C32 read latches a bus-failure state that blocks writes until reboot, so a transient I²C error can no longer wipe stored settings; flash fallback writes only changed bytes. A failed AT24C32 write latches the same state (a half-written marker is never rewritten), and once latched reads return immediately instead of timing out per byte.
