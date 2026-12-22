# LX200 extensions: UI state, settings table, GoTo safety

The LX200 commands of OAC Motus (the mount controller) the phone page uses for the LCD's state, its settings table and the GoTo
checks. This file is the contract: build the page from it, not from the firmware sources. Firmware:
`firmware/motus/src/core/meade/MeadeParserUi.cpp` (parsing), `firmware/motus/src/core/ui/UiProtocol.cpp` (reply bodies),
`firmware/motus/src/core/ui/UiSettings.cpp` (the table). OAC Iris (the camera module): `firmware/iris/src/core/ReplyShape.cpp` (reply shapes).

Iris's own `:XN` commands (WiFi status to Motus) are in [architecture.md](architecture.md) §6; `:XNF`
(the focus motor on Iris) is below.

`:XNV#` (firmware version, board, official/custom, loader) and `:XNB#` (restart into the OAC loader) are Iris-only
too; formats and rules in [loader-protocol.md](loader-protocol.md). `:XNZ#` (Iris zeroed its focus, v0.20), `:XNP` (its
focus steps per mm, v0.20), `:XNS` and `:XNC` (its saved networks and update channel for the LCD, after v0.22.0) are
below.

## General rules

- A command is `:` + text + `#`, at most **31 characters** in all (Iris's framer and Motus's serial
  buffer). Every command below is far shorter; Iris's `:XNS` with a 20-character name is exactly 31.
- **Every reply ends with exactly one `#`**, and no `#` appears inside it. Iris's arbiter ends the reply on
  that `#` (shape `Hash`); a reply never exceeds 127 characters (126 plus the `#`).
- Numbers are plain decimal ASCII. Negative numbers have a leading `-`, positive ones no sign. Text is ASCII
  (Turkish without diacritics, as on the LCD).
- Fields are separated by `,`; text groups by `|`; choice lists by `/`. No label or choice contains `|` or `#`,
  and no choice contains `/` or `,`. A label may contain `/` (`Dil/Lang`).
- An answer that names nothing (unknown id, unknown axis, malformed number, unknown leaf) is `#` alone; a refused
  or malformed set is `0#`.
- New fields are only ever **appended** at the end of a reply. Ignore fields you do not know.
- Without the LCD UI compiled in (not the Robin E3 build) `:XU#` is `#` and `:XCN#` is `0#`.

## Axis ids

Used by `:XU` (the 5-character fields) and `:XCA`. The order is the firmware's axis id, **not** the display order
(the LCD and the page show RA, DEC, AZ, ALT, Focus).

| Id | Axis | Step move command (signed microsteps, slew mode) |
|---|---|---|
| 0 | RA | `:MXr<n>#` |
| 1 | DEC | `:MXd<n>#` |
| 2 | AZ | `:MXz<n>#` |
| 3 | Focus (Iris's motor with `FOCUS_ON_IRIS`, the example config; else Motus's own) | `:MXf<n>#` (answered by Iris when it drives the focus) |
| 4 | ALT | `:MXl<n>#` |

`:MX` replies `1` (no `#`) when the move is scheduled, `0` otherwise (architecture §3a). From v0.18 an `:MXr` whose
target lies past the RA ring ends (`raphys` on both sides of home, shifted by the hours tracked) is refused with `0`
and nothing moves; a move back inside from beyond a limit is always taken. Like an accepted one, a refused `:MXr` ends
a running manual slew (`:XSM1#` + `:XSX`) first. Older Motus builds move anyway.

From v0.20 an `:MXz` or `:MXl` whose target lies past the AZ/ALT software limit (`azlim`/`altlim`, degrees each way from
home, default 5) is refused the same way: `0`, nothing moves; a move back toward home from beyond it is taken. The
other AZ/ALT move, `:MAZ<arcmin>#` / `:MAL<arcmin>#` (no reply), is refused whole by the same check and stays silent:
a client that must know reads `:XU` field 14 before and after.

## `:XU#` — UI state

Read it on connect and poll it (about once a second is plenty; it is cheap). Iris polls it too, one poll for all its uses: once a second
(its `state` gates Iris updates and WiFi scans, architecture §6) and at once before a guide pulse (only while
Tracking), the SNTP clock set and during a polar alignment's RA turn. It is built from a fresh snapshot of
the mount, so it already shows a `:CM`, `:SC` or `:MS` sent just before.

Reply: 22 comma-separated fields, then `#` (Motus before v0.18 sends the first 12, before v0.20 the first 13, before
v0.22 the first 17, v0.22 the first 18, then 19 until the saved networks came, then 20 until the LCD priority, then 21
until the LCD-move count; read field 13 as `0` and fields 14-22 as unknown when missing (unknown `lock` = no lock info:
lock nothing for it; unknown `pmEpoch` = no pointing model; unknown `stops` = no STOP count: fall back to tracking state
and your own counts; no `nets` = send no `:XNS`/`:XNC`; no `lcd` = `0`; no `lcdn` = no count: rely on `lcd` alone), and
accept more fields than you know):

```
<state>,<date>,<time>,<synced>,<rebooted>,<low>,<fault>,<axisFaults>,<fitted>,<target>,<tgtRa>,<tgtDec>,<unsaved>,<limitRefused>,<home>,<site>,<lock>,<pmEpoch>,<stops>,<nets>,<lcd>,<lcdn>#
```

| # | Field | Values |
|---|---|---|
| 1 | `state` | `0` Idle, `1` Tracking, `2` Slewing (a GoTo, or an RA/DEC step or fine move: `:MX`, `:XCM`, the LCD's Adjust; after v0.22.0 also while a guide pulse runs during it, which upstream showed as Tracking), `3` Jogging (a manual jog or `:XSM1#` slew, AZ/ALT moving (step moves and hold runs) or Motus's own Focus moving, or the driver check running; Iris's focus motor never changes `state`: with `FOCUS_ON_IRIS` (the example config) a client that must know whether the focus moves asks Iris, `GET /api/focus` `moving`), `4` Parking, `5` Homing (the LCD's Go home, `:hF#`, `:hP#`, until the axes stop), `6` Parked, `7` Fault. `4`, `6` and `7` do not occur on the Robin E3 (there is no park: `:hP#` goes home; a fault shows in `fault`, with `state` from the motion); treat them as moving, idle and fault if they ever appear |
| 2 | `date` | `1` the date was set since this boot, else `0` |
| 3 | `time` | `1` the time was set since this boot, else `0` |
| 4 | `synced` | `1` a Sync is in effect (LCD Point SYNC, LX200 `:CM#` or `:SY…#`), else `0` |
| 5 | `rebooted` | `1` the last reset was unplanned (watchdog, software or low-power reset): date and time were lost |
| 6 | `low` | `1` the LCD shows BELOW MIN ALT: tracking with the mount under the minimum altitude (set below it, cleared 1° above it) |
| 7 | `fault` | `0` none, `1` RA driver, `2` DEC driver, `3` another driver (see `axisFaults`), any other value a mount fault |
| 8 | `axisFaults` | 5 characters `0`/`1` in axis-id order (RA, DEC, AZ, Focus, ALT): `1` = that driver failed its UART test at boot; never move that axis |
| 9 | `fitted` | 5 characters `0`/`1` in axis-id order: `1` = the motor is configured on Motus (RA and DEC always `1`). Focus `1` means Motus's own focus motor, or with `FOCUS_ON_IRIS` Iris's focuser while Iris reports it (`:XNF` within 5 s) |
| 10 | `target` | `1` there is a last target, else `0` |
| 11 | `tgtRa` | last target RA in seconds of time, `0`..`86399` (`0` when `target` is `0`) |
| 12 | `tgtDec` | last target Dec in arc-seconds, `-324000`..`324000` (`0` when `target` is `0`) |
| 13 | `unsaved` | `1` a settings change waits in RAM for the flash write (a board without an I2C EEPROM writes once the mount is idle: lost if the power goes first; the LCD shows NOT SAVED YET), else `0` (always `0` with the AT24C32) |
| 14 | `limitRefused` | how many AZ/ALT moves the software limit (`azlim`/`altlim`) refused since boot, as one digit `0`..`9` that wraps. `:MAZ`/`:MAL` get no reply, so a client compares two reads around its move: the difference (mod 10) is how many of its commands were refused (Iris's polar loop ends `altazlimit`) |
| 15 | `home` | v0.20: 5 characters in axis-id order: `1` that axis's home was set since this boot, `0` not yet, `-` the axis does not count (not fitted as `fitted` shows it: Focus counts only while it is shown). Set by the LCD's Set home rows, `:SHP#` (RA, DEC), `:hZ#` (AZ, ALT), `:XHP` (below) and, for Iris's focus, `:XNZ#`. RAM only: every power-up starts at `0` (the AZ/ALT counters themselves stay stored) |
| 16 | `site` | v0.20: `1` both halves of the site were set since this boot (`:St` and `:Sg` from any client, or the LCD's Latitude and Longitude rows), else `0`. The stored site still loads and is used; it only does not count until set or confirmed |
| 17 | `lock` | v0.20: the setup lock. `0` setup ready, else the first missing of `c` date and time, `s` site, `h` home (every counted axis in `home`) |
| 18 | `pmEpoch` | v0.22: the pointing model's geometry epoch, `0`..`65535` (wraps; a boot's own setup already bumps it once or twice); every change of the mount's geometry bumps it and drops the model (see `:XP` below) |
| 19 | `stops` | after v0.22.0: how many STOPs Motus took since boot, `0`..`255`, wrapping to `0`. One per STOP action, not per press: each LCD click or hold while anything moves (and the fault page's own stop), each `:Q#` from any client (also Iris's own halts and a STOP sent while nothing moves), and the RA tracking limit stopping tracking. Not counted: `:Qe#`/`:Qw#`/`:Qn#`/`:Qs#`/`:Qa#` (the end of a jog), `:XSQ`, `:MT0#`, a move refused by a limit (field 14). A client compares two reads: a different value means a STOP came between them (Iris's runs check it against their start, so an LCD STOP in the gap before their next move is never missed) |
| 20 | `nets` | after v0.22.0: Iris's saved-network list Motus holds for its LCD, as the list's 3-digit tag (`:XNS`, below), or `-` while it holds none (boot, or 5 s without `:XNC`). A Motus build that sends the field takes `:XNS` and `:XNC`; Iris sends them only then, and its list again whenever the tag differs from its own |
| 21 | `lcd` | after the LCD priority (m15): `1` while a move Motus's LCD started runs (a GoTo, Go home, an Adjust step move or the driver check; [below](#lcd-priority-m15)), else `0`. Not set by Track on, the boot auto-track or the Focus page |
| 22 | `lcdn` | after the LCD-move count (m15): how many LCD moves (the kinds that set field 21) started since boot, `0`..`255`, wrapping to `0`, as field 19. One per start, also a step too short to ever show `lcd` = `1`; refusals and STOPs do not count. A client compares two reads: a different value means an LCD move started between them, even one that ended before the second read |

The last target is the last of: an LCD Point GO or SYNC, an accepted LX200 `:MS#`, `:CM#` or `:SY…#`. It stays
until reboot.

`:XHS` (a taken Set home from solve) sets `synced` like a Sync.

`synced` drops to `0` on `:SC` (date), `:SL` (time), `:SG` (UTC offset), `:Sg` (longitude), `:SS` (LST), `:SH`
(hour angle), `:SHP#` (set home here), `:XFR#` (factory reset), and on the LCD's matching Setup edits and Set home.
Latitude (`:St`) does **not** clear it (the LCD does the same). Ask "Clears Sync" on the page before sending one of
those while `synced` is `1`; the firmware does not ask.

Examples:

```
:XU#  ->  1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,-,0,0#            tracking, clock set, RA and DEC only, no target
:XU#  ->  2,1,1,1,0,0,0,00000,11110,1,45296,-163800,0,0,1111-,1,0,0,0,-,0,0#  slewing to 12:34:56 -45:30:00, synced, AZ and Focus fitted
:XU#  ->  0,0,0,0,1,0,0,00000,11111,0,0,0,0,0,00000,0,c,0,0,-,0,0#            idle after an unplanned reset: set date and time
:XU#  ->  0,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11010,1,h,0,0,-,0,0#            idle, setup waits for AZ and ALT home
:XU#  ->  0,1,1,0,0,0,3,00100,11111,0,0,0,0,0,11111,1,0,0,0,-,0,0#            idle, the AZ driver failed: fault page on the LCD
```

### The LCD's locks, from `:XU`

The page should lock the same things the LCD locks. From v0.20 the firmware enforces the setup locks on every
command below too (one rule for the LCD and LX200, `core::setupLock`); a refused command keeps its usual reply shape
and does nothing, and the reason is in `lock` / `home`:

| Action | Allowed when | Refused reply |
|---|---|---|
| GoTo (`:MS`), Sync (`:CM`, `:SY`), Track here (`:MT1`), Set home from solve (`:XHS`) | no fault (`fault` = 0, `state` ≠ 7) and `lock` = `0`: date and time, the site and home on every counted axis, all since this boot (Motus before v0.20: `date` = 1 and `time` = 1). Stop tracking is never locked | `:MS` `1<reason>#` (below), `:CM` `FAIL#`, `:SY` `0`, `:MT1` `0`, `:XHS` result `0` |
| Go home (`:hF#`, `:hP#`, `:MAA#`) | no fault and no `0` in `home` (no clock or site needed) | `:hF`/`:hP` silent as always, `:MAA` still `1`: nothing moves |
| Step move / jog of an axis, load check (`:XKS`), Stop, Adjust, Settings | that axis is fitted and its `axisFaults` character is `0`; no fault. Never setup-locked (Adjust is how the mount reaches its marks) | |
| Set home (`:SHP#` RA and DEC; `:hZ#` AZ and ALT; `:XHP<id>#` one axis, `:XHPA#` all) | `state` = 0 (Idle) | `:XHP` `0#` |
| Moving (show STOP, refuse other moves) | `state` is 2, 3, 4 or 5 (an `:MX` step move may take one poll to show) | |

`:hF#` on OAC Motus keeps its "track on arrival" only with setup ready; before that it ends idle at home, as `:hP#`.
Settings > System > Start track no longer starts at power-up: it starts tracking once, the first time setup becomes
ready, if the mount is idle then.

### LCD priority (m15)

While a move Motus's LCD started runs (`:XU` field 21 `lcd` = `1`), Motus refuses motion from every other
input: USB, Iris's UART and WiFi pass one gate (`lcdGate`, before the command is dispatched). A refused command
does nothing and answers with its own refusal shape:

| Command | Reply while `lcd` = `1` |
|---|---|
| `:MS#` | `1LCD in use#` |
| `:MXr`, `:MXd`, `:MXz`, `:MXl`, `:MXf` `<steps>#`, `:MT1#`, `:MAA#` (`0` here; otherwise always `1`), `:MHR*`, `:MHD*` | `0` |
| `:XCM<a>,<size>,<rate>#`, `:XCR<a><+/-><r>#`, `:XKS<mask>#` | `0#` |
| `:Me/:Mw/:Mn/:Ms`, `:MG*`/`:Mg*` guide pulses, `:MAZ`/`:MAL<arcmin>#`, `:hF#`, `:hP#`, `:FM<steps>#`, `:F+#`, `:F-#`, `:XSX`/`:XSY` with a speed other than 0, `:XSM1#` (arming a manual run would stop the LCD's move) | none (these commands are silent): a client that must know reads `lcd` |

Never refused: every STOP form (`:Q#`, `:Qe/:Qw/:Qn/:Qs/:Qa`, `:Qq`, `:XSQ<axis>#`, `:MT0#`, `:FQ#`, `:XSM0#` (any `:XSM` but `:XSM1`), and
`:XSX`/`:XSY` with speed 0, which is a manual run's stop; "0", "0.0", "+0", "-0" or empty). They act even when they cut
an axis of the LCD's move (`:Qe` stops RA, `:Qn` DEC, any direction ends a driver check): a swallowed STOP would be
worse. Also every read, every setting (`:XS*` other than `:XSX`/`:XSY` with a speed, `:XCS`, `:S*`), `:XN*`, `:XHC`, `:XHS`, `:XHP*` and `:CM`. Anything not listed passes: a new STOP form
is never caught. A native test runs both lists through the real parser and the gate.

The flag is set by the LCD's GoTo, Go home, Adjust step moves, the driver check and a load check started there, never by `:XCM` (which shares the
move code), Track on, the boot auto-track or the Focus page. It starts as the move is accepted and clears when the mount
has been seen moving and then not moving (Idle, Tracking, Parked or Fault: a GoTo that ends in tracking counts as ended),
or 500 ms after the start when no motion showed (a step too short). It is worked out inside the same `:XU#` reply that
first shows the move ended, so that reply already says `lcd` = `0`. Only `:Q#` and the LCD's own STOP clear it at
once; a jog release (`:Qe...`, `:XSQ`) does not, so a refused jog's release never hands control back by itself (the
motion rule clears the flag once the mount was seen stopping). Each start also counts in field 22 `lcdn`. Older Motus builds never set the field (read as `0`) and refuse nothing.

## `:XHP<id>#`, `:XHPA#` — set home per axis (v0.20)

Sets the home of one axis (`<id>` the axis id `0`..`4`, table above) or of every axis (`A`) at the current position,
exactly as the LCD's Adjust > Set <axis> home / Set home all (and sets that axis's `home` flag). Moves nothing. RA and
DEC drop a Sync as `:SHP#` does; AZ and ALT store the zeroed counter; Focus (`3`) queues Iris's zero as the LCD's
Set Focus home does (with `FOCUS_ON_IRIS`); `A` leaves Iris's focus counter where it is (its zero is the inner
limit), as the LCD's Set home all, but sets its flag. Reply `1#` done, `0#` refused: the mount not idle, the axis not
fitted (Focus while not shown), or a malformed command. Motus before v0.20 answers `#`.

```
:XHP4#  ->  1#     ALT home set
:XHPA#  ->  0#     refused: the mount tracks
```

## `:XC` — the settings table

The LCD's Settings rows and the page's settings rows come from one firmware table. Ids are stable: rows are only
ever appended. The page should build its settings form from `:XCN#` + `:XCL<id>#`, using `key` to place a row (for
example `ownwifi` on the Network page) and the type to pick the control.

### `:XCN#` — row count

Reply `<n>#`; rows have ids `0`..`n-1`. Today: `55#`.

### `:XCL<id>#` — one row

`<id>` is 1 to 3 digits. Reply (one line):

```
<id>,<type>,<min>,<max>,<def>,<value>,<group>,<key>,<unit>|<label EN>|<label TR>|<choices EN>|<choices TR>|<decimals>#
```

| Field | Meaning |
|---|---|
| `id` | the row id (as asked) |
| `type` | `E` enum (pick one of the choices), `I` integer (`min`..`max`, `unit`), `B` bool (`0` off, `1` on; choices give the words) |
| `min`, `max` | the allowed range of the value, inclusive |
| `def` | the default value (after a factory reset) |
| `value` | the current value |
| `group` | `S` the LCD's Settings list, `N` the LCD's Network page, `L` a retired row (the MPU-6050 level, removed in v0.19: kept in the table and the stored block, shown nowhere, no label; ignore it) or one Motus keeps for itself (`loadsupply`), `M` the LCD's Motors pages (Settings > Motors > RA/DEC/AZ/ALT). The LCD's System page (Settings > System) sends `S` too: the phone lists those rows with the Settings ones |
| `key` | stable lower-case ASCII name: use it in code, not the id or the label |
| `unit` | ASCII unit of an `I` row (`deg`, `mA`, `%`, `st/s`), empty otherwise; may contain `/`, never `,` or `|` |
| labels | the row's name on the LCD, English and Turkish (an `M` row's label starts with its motor: `RA Current`; the LCD shows it without, under the motor's own page). A build without Turkish on its LCD sends English in the Turkish slot; French, German and Spanish LCD texts never go on the wire |
| choices | for `E` and `B`: the words of the values `min`..`max` in order, `/`-separated (English, Turkish); empty for `I` |
| `decimals` | `I` rows: the value, `min`, `max` and `def` are in units of 10^-decimals of `unit` (`2`: `123` = 1.23 deg); `0` for the others. Added after the choices (an older firmware has no such field: read it as `0`) |

`:XCL<id>#` for an unknown id replies `#`.

Today's rows (defaults shown as `value`):

```
:XCL0#  ->  0,E,0,1,0,0,S,lang,|Dil/Lang|Dil/Lang|English/Turkce|English/Turkce|0#
:XCL1#  ->  1,I,-10,30,0,0,S,minalt,deg|Min alt|Min yukseklik|||0#
:XCL2#  ->  2,B,0,1,1,1,S,beep,|Beep|Bip|Off/On|Kapali/Acik|0#
:XCL3#  ->  3,E,0,4,0,0,S,supply,|Supply|Besleme|Auto/12 V/15 V/20 V/24 V|Otomatik/12 V/15 V/20 V/24 V|0#
:XCL4#  ->  4,E,0,2,1,1,N,ownwifi,|Own WiFi|Kendi WiFi|Auto/On/Off|Otomatik/Acik/Kapali|0#
:XCL5#  ->  5,I,-2000,2000,0,0,L,lvlalt,deg|||||2#           retired
:XCL6#  ->  6,I,-1800,1800,0,0,L,lvlra,deg|||||1#            retired
:XCL7#  ->  7,I,5,100,10,10,L,lvltol,deg|||||2#              retired
:XCL8#  ->  8,I,1000,9999,8812,8812,M,rasteps,st/deg|RA Steps|RA Adim|||1#
:XCL9#  ->  9,I,100,707,707,707,M,racur,mA|RA Current|RA Akim|||0#
:XCL10# ->  10,I,0,100,30,30,M,rahold,%|RA Hold|RA Tutma|||0#
:XCL11# ->  11,E,0,1,0,0,M,rachop,|RA Mode|RA Mod|Stealth/Spread|Sessiz/Guclu|0#
:XCL12# ->  12,B,0,1,0,0,M,rainv,|RA Invert|RA Ters|Off/On|Kapali/Acik|0#
:XCL13# ->  13,I,100,2400,1200,1200,M,raspd,st/s|RA Speed|RA Hiz|||0#
:XCL14# ->  14,I,100,9999,6000,6000,M,raacc,st/s2|RA Accel|RA Ivme|||0#
:XCL15# ->  15,I,100,9999,2000,2000,M,decsteps,st/deg|DEC Steps|DEC Adim|||0#
            16..21 deccur (707, 100..707), dechold, decchop, decinv, decspd (1300, max 2600), decacc (6000) as RA's
            22..27 azcur (162, 50..162), azhold (30), azchop, azinv, azspd (6400), azacc (3200, max 6400)
            28..33 altcur (162, 50..162), althold (30), altchop, altinv, altspd (3200, max 6400), altacc (1600, max 3200)
:XCL34# ->  34,I,-1800,1800,0,0,L,lvldec,deg|||||1#          retired
:XCL35# ->  35,I,0,2000,0,0,M,rabl,st|RA Backlash|RA Bosluk|||0#
:XCL36# ->  36,I,0,2000,0,0,M,decbl,st|DEC Backlash|DEC Bosluk|||0#
:XCL37# ->  37,I,0,9999,0,0,M,azbl,st|AZ Backlash|AZ Bosluk|||0#
:XCL38# ->  38,I,0,9999,0,0,M,altbl,st|ALT Backlash|ALT Bosluk|||0#
:XCL39# ->  39,I,100,900,500,500,M,raliml,h|RA Limit L|RA Sinir sol|||2#
:XCL40# ->  40,I,100,900,700,700,M,ralimr,h|RA Limit R|RA Sinir sag|||2#
:XCL41# ->  41,I,100,900,675,675,M,ratrklim,h|RA Track lim|RA Takip snr|||2#
:XCL42# ->  42,I,100,900,700,700,M,raphys,h|RA Ring end|RA Halka uc|||2#
:XCL43# ->  43,I,1,180,135,135,M,declimu,deg|DEC Limit up|DEC Sinir ust|||0#
:XCL44# ->  44,I,1,180,135,135,M,declimd,deg|DEC Limit dn|DEC Sinir alt|||0#
:XCL45# ->  45,B,0,1,0,0,S,trackboot,|Start track|Basta takip|Off/On|Kapali/Acik|0#
:XCL46# ->  46,B,0,1,1,1,S,knobinv,|Knob invert|Dugme ters|Off/On|Kapali/Acik|0#
:XCL47# ->  47,B,0,1,1,1,L,mpu,|||Off/On|Kapali/Acik|0#     retired
:XCL48# ->  48,I,1,15,5,5,M,azlim,deg|AZ Limit|AZ Sinir|||0#
:XCL49# ->  49,I,1,15,5,5,M,altlim,deg|ALT Limit|ALT Sinir|||0#
:XCL50# ->  50,I,0,510,0,0,M,raloadf,|RA Load +|RA Yuk +|||0#
:XCL51# ->  51,I,0,510,0,0,M,raloadr,|RA Load -|RA Yuk -|||0#
:XCL52# ->  52,I,0,510,0,0,M,decloadf,|DEC Load +|DEC Yuk +|||0#
:XCL53# ->  53,I,0,510,0,0,M,decloadr,|DEC Load -|DEC Yuk -|||0#
:XCL54# ->  54,I,0,24,0,0,L,loadsupply,V|||||0#              not shown
:XCL55# ->  #
```

The Motors rows' `def` (and the AZ/ALT current ceiling, the speed and acceleration maxima) are the board's own
compile-time values; the ones above are the Robin E3 example config's.

| Key | Values |
|---|---|
| `lang` | the LCD's language, a slot: `0` `OAC_LCD_LANG1`, `1` `OAC_LCD_LANG2`, then `OAC_LCD_LANG3..5` (official images: English, Turkish, French, German, Spanish, `max` `4`; the choices name them). A one-language build has `max` `0` and no row on the LCD. The page may follow it or keep its own |
| `minalt` | minimum altitude for GoTo and the BELOW MIN ALT warning, degrees, `-10`..`30` |
| `beep` | `0` off, `1` on: the LCD's click ticks only (safety beeps always sound) |
| `supply` | `0` Auto (supply-sense plug picks it), `1` 12 V, `2` 15 V, `3` 20 V, `4` 24 V. Without the sense plug the value follows the applied voltage (`1`..`4`) and Auto cannot be set |
| `ownwifi` | `0` Auto (hotspot first: own access point only while no saved hotspot is joined), `1` On (always), `2` Off (hotspot only); the default is Auto since v0.20; Iris reads it with `:XNG#` |
| `lvlalt` `lvlra` `lvltol` `lvldec` `mpu` | retired (group `L`): the MPU-6050 level of v0.17/v0.18. Their ids, ranges and stored values stay (a board updated from v0.18 loads every row as before, and a backup's diff sees no change); nothing reads them. Ids never reused |
| `rasteps`, `decsteps` | slew microsteps per degree: RA in 0.1 (`1000`..`9999` = 100.0..999.9), DEC whole (`100`..`9999`). The mount's own value (the same as `:XGR#`/`:XGD#`, stored by the mount, set by `:XSR`/`:XSD` too); the row follows it. AZ and ALT have no steps row (tens of thousands per degree, past four digits) |
| `racur` `deccur` `azcur` `altcur` | TMC2209 run current, mA RMS requested (the driver rounds to its 1/32 steps). RA/DEC from `100`, AZ/ALT from `50`, never above the configured value (already the motor's rating: lower only; a higher ceiling needs the config changed and a rebuild) |
| `rahold` ... `althold` | standstill current, % of the run current (`0`..`100`; RA and DEC `30` since v0.20, `50` before: a board that stored its rows keeps them; AZ and ALT `30`) |
| `rachop` ... `altchop` | `0` Stealth (stealthChop; RA and DEC hand over to spreadCycle above `TMC_TPWMTHRS`), `1` Spread (spreadCycle always: more torque, louder) |
| `rainv` ... `altinv` | `1` reverses the motor (the TMC2209 shaft bit) on top of the configured direction |
| `rabl` `decbl` `azbl` `altbl` | gear backlash, slew microsteps (`0`..`2000` RA and DEC, `0`..`9999` AZ and ALT; `0` = off, the default): taken up uncounted on every reversal, so the counted position stays true (architecture, "Backlash"). The last row of each LCD motor page. `rabl` is also `:XGB#` / `:XSB<n>#` on Motus. Guide pulses never get it: Iris's guider owns DEC backlash on pulses |
| `raspd` ... `altspd`, `raacc` ... `altacc` | slew max speed (microsteps/s; RA and DEC still scaled by the supply voltage) and acceleration (microsteps/s²), `100`..twice the configured value (at most `9999`) |

| `raliml` `ralimr` | RA software limits left / right of home (as `RA_LIMIT_LEFT` / `RA_LIMIT_RIGHT`; which side is east depends on the hemisphere), 0.01 h (`100`..`900`): where a GoTo flips (`RA_LIMIT_LEFT` / `RA_LIMIT_RIGHT` the first-boot defaults); the mount takes a change at once (also while tracking, not while slewing) |
| `ratrklim` | how far RA may track past home, 0.01 h (`RA_TRACKING_LIMIT`) |
| `raphys` | where the RA ring ends, 0.01 h from home (`100`..`RA_PHYSICAL_LIMIT`: only shorter than built); slews stop there, and Iris's polar RA turn reads it (`:XCL42#`) to stay inside it |
| `declimu` `declimd` | DEC software limits up / down from home, whole degrees (`1`..`180`): the mount's own stored limits (as `:XSDLU`/`:XSDLL`, mirrored like the steps rows), `DEC_LIMIT_UP` / `DEC_LIMIT_DOWN` until set |
| `azlim` `altlim` | AZ and ALT software limits, whole degrees each way from home (`1`..`15`, default `5`: the OAE's AZ and ALT turn about 5 deg; the last row of their LCD motor pages). A move whose target lies past the window is refused whole, never clamped: `:MXz`/`:MXl` answer `0` and nothing moves, `:MAZ`/`:MAL` stay silent and move nothing (see `:XU` field 14), the LCD's Adjust page beeps and says "Past the limit"; a move back toward home from outside the window (a lowered limit) is taken. The window counts from the AZ/ALT counter's zero, the last home (Set home, the stored counters): a wrong home moves it. The window is checked on the counted position, so the gear backlash (`azbl`/`altbl`) comes on top of it: the axis can physically go that much further. The mount takes a change at once, also while tracking |
| `raloadf` `raloadr` `decloadf` `decloadr` | the load check's baseline (`:XK`): the mean of the `+` and `-` leg, `SG_RESULT` counts, `0` none (the default). Saved by `:XKB#`; a changed Current, Steps or Invert row of the axis clears its two |
| `loadsupply` | the supply voltage the baseline was saved at, V (`0` none). Group `L`: no screen shows it, a settings backup carries it |
| `trackboot` | `1` starts tracking once, the first time setup becomes ready after power-on (date and time, site, home; from idle). `TRACK_ON_BOOT` is the first-boot default |
| `knobinv` | `1` reverses the LCD knob (`ENCODER_INVERT` the first-boot default) |

These rows are the user's setup: stored on the board, never overwritten by a firmware update (an update that adds a row
starts it at the build's default; `docs/configuration.md`).

Microstepping is not a row: the firmware's step maths (steps/deg storage, the RA tracking switch, the driver check) uses
the compile-time values throughout. Motor steps per revolution and gear ratios are in the steps rows.

### `:XCG<id>#` — get

Reply `<value>#` (e.g. `-5#`), or `#` for an unknown id.

### `:XCS<id>,<value>#` — set

`<id>` 1 to 3 digits, `<value>` an optional `-` and 1 to 4 digits (the row's units: `:XCS7,20#` is 0.20 deg), nothing
after it. Reply `1#` when applied,
`0#` when refused. A set goes through the LCD's own rules and is stored in the EEPROM like an LCD change.

Refused (`0#`, nothing changes):
- unknown id, malformed command, value outside `min`..`max` (never clamped);
- `supply` while the mount moves (`state` 2..5, or a step move just sent);
- `supply` = `0` (Auto) on a board without the supply-sense plug;
- an `M` row unless the mount is idle (`:XU` `state` `0`: not tracking, nothing moving); a backlash row (`rabl` ...
  `altbl`), a limit row (`raliml` ... `altlim`) or a load row (`raloadf` ... `decloadr`) only while the mount moves
  (`state` 2..5): it may change while tracking, e.g. during guiding.

Effects:
- `lang` switches the LCD's texts at once.
- `supply` `1`..`4` applies that voltage (motor current scaling and the slew speed cap) within one main-loop
  pass; a `:XCG3#` sent in the same few milliseconds can still read the old value. `0` (Auto) applies the sensed
  voltage once the reading is stable and nothing moves.
- `ownwifi`: Iris sees it at its next `:XNG#` poll.
- backlash rows apply at once (no driver write); a take-up already under way finishes with the old value.
- `M` rows apply at once, without a reboot, from the main loop: only what changed is written to that motor's driver
  (a driver that failed its UART test gets nothing), speeds and accelerations take effect with the next move. A steps
  row is stored by the mount as `:XSR`/`:XSD` would; a `:XCG` sent in the same few milliseconds can still read the old
  value. `:XFR#` brings every row back to its default and applies it once the motors stand still. Once the settings
  block has been stored, its values win over a later change of the compile-time values; `:XFR#` takes the new ones.

Examples:

```
:XCS1,12#   ->  1#        minimum altitude 12 degrees
:XCS1,40#   ->  0#        out of range (-10..30)
:XCS3,2#    ->  1#        15 V (refused with 0# while slewing)
:XCS0,1#    ->  1#        LCD in Turkish
:XCS9,1#    ->  0#        no row 9
```

### `:XCA<axis>#` — Adjust step list of an axis

The LCD's Adjust step sizes, so the page offers the same list. `<axis>` is the axis id `0`..`4`. Reply:

```
<letter>,<fitted>,<stepsPerDeg>,<default>|<s0>,<s1>,<s2>,<s3>,<s4>#
```

| Field | Meaning |
|---|---|
| `letter` | the `:MX` letter of the axis (`r`, `d`, `z`, `f`, `l`) |
| `fitted` | `1` the motor is configured, else `0` (do not offer the axis) |
| `stepsPerDeg` | slew-mode microsteps per degree, one decimal, may be negative; `0.0` = unknown or none (Focus): show steps only |
| `default` | index `0`..`4` of the size the LCD starts on |
| `s0`..`s4` | the step sizes in microsteps, smallest first |

```
:XCA0#  ->  r,1,1422.2,2|10,100,1000,10000,50000#
:XCA2#  ->  z,1,320.0,2|100,1000,10000,60000,300000#
:XCA3#  ->  f,0,0.0,2|1,10,100,1000,10000#
:XCA5#  ->  #
```

(The `stepsPerDeg` values above are examples; the board reports its configured ones.) One step of size `s` on
axis `r` in the minus direction is `:MXr-<s>#`; degrees per step = `s / stepsPerDeg`.

Since v0.20 the LCD moves by angles (`:XCI`, `:XCM` below); `:XCA` and its lists stay exactly as they were for the
v0.19 page (it sends them as `:MX` steps) and Iris's solver (it reads `:XCA0`).

### `:XCI<axis>#` — angle step sizes of an axis (v0.20)

The Adjust step sizes as angles, the ones the LCD's Adjust page shows and moves by, so the phone offers the same list.
`<axis>` is the axis id `0`..`4`. Reply:

```
<fitted>,<default>|<s0>,<s1>,...#
```

| Field | Meaning |
|---|---|
| `fitted` | `1` the motor is configured (Focus: while it is shown), else `0` (do not offer the axis) |
| `default` | index of the size the LCD starts on (`2`) |
| `s0`.. | the sizes, smallest first: arc-seconds for RA, DEC, AZ and ALT (six each), micrometres of drawtube for Focus (five) |

```
:XCI0#  ->  1,2|5,30,120,600,3600,36000#     RA (DEC the same): 5" 30" 2' 10' 1° 10°
:XCI2#  ->  1,2|1,10,60,600,3600,7200#       AZ (ALT the same): 1" 10" 1' 10' 1° 2°
:XCI3#  ->  1,2|100,500,1000,2000,5000#      Focus: 0.1 0.5 1 2 5 mm
:XCI5#  ->  #
```

An unknown axis, a board without the LCD UI, and v0.19 Motus answer `#`.

### `:XCM<axis>,<size>,<rate>#` — move by an angle (v0.20)

Moves axis `<axis>` (`0`..`4`) by `<size>`: signed arc-seconds for RA, DEC, AZ and ALT, micrometres for Focus, 1 to 6
digits, not `0`. `<rate>` `0`..`3` is Guide, Centre, Find, Max: the factors 0.05, 0.2, 0.5 and 1 of `:RG`, `:RC`, `:RM`
and `:RS`, applied to that axis's own max speed (RA, DEC: the slew speed; AZ, ALT: their Motors row speed; Focus: its
own speed). The rate is taken from the command: the speed the last `:R` (or GoTo) left on RA/DEC comes back when the
mount arrives, and AZ/ALT's other moves (`:MAZ`, `:MAL`, `:MX`, Go home) run at their Motors speed again. Motus converts the angle to steps
itself (a non-zero size moves at least one step). Reply `1#` taken, `0#` refused (past the RA ring ends, past the AZ/ALT
software limit `azlim`/`altlim`, the axis not fitted or its driver failed) or malformed; v0.19 Motus answers `#`.
The signs are the pad's: RA `+` is the direction RA increases, east, as `:Me#` (the hemisphere handled as `:Me#` does:
the RA step counter goes down for it at northern sites, up at southern ones; the LCD's RA Pos counts `+` east); DEC `+`
toward the pole, as `:Mn#` (the DEC counter goes up); AZ and ALT `+` take their counters up, as `:XCR<id>+`. The LCD's
Adjust page moves with the same signs.

- **Fine microstepping.** An RA or DEC move of 120″ (2′) or less runs at the fine microstepping (RA: the tracking
  microsteps, 256; DEC: the guide microsteps, 256), so 5″ is ~39 RA / ~44 DEC steps instead of 1 to 3. Larger moves run at
  slew microsteps, as step moves always did. The position counters stay in slew microsteps: a fine move is booked into
  them once it stops (the rest below one slew microstep is carried to the next one, so small moves never drift). Moves
  on one axis add up: a slew-microstep move still running is joined (the new one runs at slew microsteps too); a fine
  move still running is ended and what it still owed goes with the new one. A step move (`:MX`, `:XCM`) of the same
  axis ends its fine move first (it decelerates, a fraction of a second, and is booked); one of the other axis leaves
  it running (each axis has its own driver). A GoTo, home, park, jog, manual mode, tracking on, a sync or position
  re-base (`:CM`, `:SY`, `:XHC`, `:XSD`, `:hZ#`) and every Set home, of any axis (AZ, ALT and Focus too), end both first, so no counter is read or re-based under an unbooked fine move.
- Like every step move it ends in the state it started (tracking resumes on arrival, idle stays idle), takes up gear
  backlash after a reversal, stops tracking only for the RA axis, ends a manual slew (`:XSM1#`) on RA/DEC, and is never
  held by the setup locks. Every STOP (`:Q#`, `:Qe#`... for that axis) ends it.
- **Focus (`3`).** With Iris driving the focus, Iris answers `:XCM3,...#` itself (it never reaches Motus),
  converting micrometres to half steps with its own focus settings (the phone's Focus card: half steps per motor turn,
  gear, drawtube mm per knob turn). With Motus's own focus motor Motus converts with `FOCUS_STEPS_PER_MM_X10`
  (`docs/configuration.md`).

```
:XCM0,5,1#        ->  1#     RA +5" at Centre (fine microsteps)
:XCM1,-600,3#     ->  1#     DEC -10' at Max (slew microsteps)
:XCM2,7200,2#     ->  0#     AZ +2°: past azlim
:XCM3,500,0#      ->  1#     Focus out 0.5 mm, slowly (Iris answers)
:XCM0,0,1#        ->  0#     malformed: size 0
```

### `:XCR<axis><dir><rate>#`, `:XSQ<axis>#` — AZ/ALT hold run (v0.20)

The phone's hold-to-move for the polar adjusters (the LCD moves AZ/ALT by step sizes only). `:XCR` starts a continuous
run of AZ (`2`) or ALT (`4`) in direction `+` or `-` at rate `0`..`3` (Guide, Centre, Find, Max: that factor of the
axis's Motors row speed, as `:XCM`). The run is a move to the axis's software limit (`azlim` / `altlim`, degrees each way
from home), so it stops there by itself and never passes it. Reply `1#` started, `0#` refused: not AZ/ALT, not fitted,
its driver failed, or already at or beyond the limit that way (a run back toward home from beyond it is taken), or
malformed; v0.19 Motus answers `#`. A second `:XCR` while it runs aims it again (the other way: it ramps down and
reverses). Never setup-locked.

`:XSQ<axis>#` stops it (ramps down). It is **silent**, as every `:XS` set (v0.19 Motus ignores it too), so Iris can
write it beside a reply in flight. At Iris it is STOP class for its own client, as a jog's `:Qe#`: that client's
queued motion (an `:XCR` still waiting behind another client's command) answers failure and never reaches Motus
after it, and the stop goes out at once (other clients' queues stay). On Motus it acts only while that axis still runs a hold run: a step move, `:MAZ`/`:MAL` or
`:XCM` on the axis since the start takes over and is left alone. Every STOP ends a run too: `:Q#`, the LCD's click; a
STOP halts AZ and ALT at once, with no ramp (after v0.22.0; a step move too), only `:XSQ` ramps down.
Iris stops a client's run (one Motus answered `1#`, or whose reply is still in flight) with `:XSQ<axis>#` when that
client disconnects, is kicked or overflows; a refused or v0.19-answered `:XCR` leaves the run's owner as it was. A
client's `:XSQ` while another client owns the run on that axis (or has its `:XCR` in flight) is dropped at Iris:
Motus keys the stop on the axis, so a late release would stop the newer run; a start with no clear answer is
nobody's, and then anyone's release goes out. A run
pauses guiding (the start is motion; it resumes after the settle time, v0.21).

```
:XCR2+1#  ->  1#     AZ runs + at Centre until :XSQ2#, a STOP, or azlim
:XSQ2#    ->         (silent) stopped
:XCR4-3#  ->  0#     ALT is at -altlim already
:XCR0+1#  ->  0#     RA has no hold run (the pad's RA/DEC squares use :Me# ... :Qe#)
```

### `:XCD<id>#` — driver check result of an axis (v0.20)

The result of the last Settings > Drivers check (started on the LCD, with the mount idle; this command only reads and
never starts one). `<id>` is the axis id `0`..`4` (RA, DEC, AZ, Focus, ALT). Reply:

```
<health>,<A%>,<B%>,<n>,<gstat>#
```

| Field | Meaning |
|---|---|
| `health` | the verdict, a number: `0` not checked (or cancelled), `1` not fitted (Focus is never checked), `2` testing now, `3` no UART answer, `4` OK, `5` no valid samples, `6` hot, `7` open coil A, `8` open coil B, `9` open coils A and B, `10` driver was reset, `11` driver error (drv_err or uv_cp), `12` overtemperature, `13` short on coil A, `14` short on coil B |
| `A%`, `B%` | share of the valid samples that flagged coil A / coil B as open, whole percent as the LCD footer shows it: `0` when none, never `0` when one did, `100` only when every sample did; `0` when `n` is `0` |
| `n` | valid open-load samples of the check (stealthChop and standstill samples do not count) |
| `gstat` | the driver's raw GSTAT as a decimal number (bit 0 reset, 1 drv_err, 2 uv_cp) |

```
:XCD0#  ->  4,0,0,214,0#     RA: OK, 214 samples
:XCD2#  ->  7,100,0,196,0#   AZ: coil A open on every sample
:XCD3#  ->  1,0,0,0,0#       Focus: not fitted
:XCD5#  ->  #                no such axis
```

An unknown id, or a board without a driver check, answers `#`; so does v0.19 Motus (the phone then says it does not
report driver results). Iris has no JSON route for it: a PC reads the same command over TCP :4030. During a check
the axis under test runs in spreadCycle at 50 full steps per second (AZ and ALT are much louder than in normal use).

## `:XK` — the load check of RA and DEC (v0.24.0, experimental)

Motus turns RA, then DEC, 256 full steps (about 2.3 deg and 2 deg) out and back at 60 full steps/s and reads the motor load
from the TMC2209 (StallGuard4, `SG_RESULT`, in stealthChop) on the way: about 19 s for both axes. **A lower `SG_RESULT`
count is more load.** The means can be saved as this rig's baseline (rows `raloadf` ... `decloadr`); later runs are judged
against it. Every limit is provisional (`firmware/motus/src/core/LoadCheck.hpp`).

The out leg goes `+`, the back leg `-`, as `:XCM` counts them (RA `+` is east). Tracking stops for the run; the missed steps
are caught up and tracking resumes once the last leg has arrived, so pointing is kept (to a few arc-seconds and the DEC gear
play, as after any move). `:XU#` `state` is `3` for the whole
run. The check is not setup-locked: it ends where it began.

| Command | Reply | Meaning |
|---|---|---|
| `:XKS<mask>#` | `1#` started, `0#` refused | `1` RA, `2` DEC, `3` both |
| `:XKR#` | 15 fields, below | the state and the last result |
| `:XKP<R\|D><+\|->#` | `<n>,<slack>,<64 hex>#` | the profile of one leg |
| `:XKB#` | `1#` saved, `0#` refused | save the last run as the baseline |

`:XKS` is refused (`0#`) when the mask is malformed, the mount moves (`state` 2..5) or is parked, a driver fault is active, the RA or DEC
driver is not a working TMC2209 on UART, or a driver check runs; while a move started on the LCD runs it gets `0#` too
(LCD priority). A run started on the LCD is itself such a move.

`:XKR#` always has 15 comma fields; one without a value is empty:

```
<state>,<seq>,<why>,<raF>,<raR>,<decF>,<decR>,<raV>,<decV>,<raBal>,<decBal>,<raPos>,<decPos>,<raFpd>,<decFpd>#
```

| Field | Meaning |
|---|---|
| `state` | `0` none since boot, `1` RA runs, `2` DEC runs, `3` done, `4` cancelled |
| `seq` | `0`..`65535`, wrapping: +1 whenever a run ends (done or cancelled) |
| `why` | why a cancelled run ended: `s` a STOP, `m` other motion or a new slew rate (`:RS#` ...), `t` a leg took over 15 s, `l` a limit (the leg would begin or end past the RA ring end or a DEC limit: it does not start), `f` a driver fault, no usable reading, or a driver that reset or whose own mode could not be proven restored (then `:XU#` `fault` is set until a restart); empty otherwise, also in `state` 1 and 2 while a cancelled run still restores the driver |
| `raF` `raR` `decF` `decR` | the load mean of the `+` and the `-` leg over full steps 24..223 (one motor turn), `SG_RESULT` counts x10 |
| `raV` `decV` | the verdict: `0` not measured, `1` normal, `2` high (over 20 % more load than the baseline in a direction), `3` low (over 20 % less), `4` near stall (a mean under 10 counts, whatever the baseline), `5` no baseline, `6` profile only (home not set, or the run started over 5 deg from it on an axis), `7` no baseline for this supply voltage (`loadsupply` 0, rows typed in by hand: judged at any) |
| `raBal` `decBal` | the balance: `0` not in the pose, `1` balanced, `2` heavier in the `+` direction (that way carries over 25 % more load), `3` heavier in the `-` direction. The pose: home set, RA 60 to 120 deg from home; for DEC also the tube within 30 deg of horizontal (from the latitude) |
| `raPos` `decPos` | where the run started, 0.1 deg from home, signed (RA `+` east, tracked angle included); empty while home is not set |
| `raFpd` `decFpd` | motor full steps per degree of the axis, x10 |

`:XKP` : `n` readings used, `slack` full steps after the reversal with a load over 20 % lighter than the mean (whole bins of
8, `0`..`56`; experimental), then 32 bins of 8 full steps in the order the leg ran, each `SG_RESULT / 2` as two hex digits
(`00`..`FE`), `FF` an empty bin. Nothing measured: `0,0,` and 64 `F`. A malformed axis or direction answers `#`.

`:XKB` needs a run that is done, was started at home (as for a verdict), and is newer than the last change of a motor
current, steps or direction row; a near-stall run is refused. It saves the axes that run measured and the supply voltage of the run; the other axis's
baseline is cleared when it was taken at another voltage.

On a board without TMC2209 UART drivers `:XKS#`/`:XKB#` answer `0#` and `:XKR#`/`:XKP` answer `#`. An older Motus answers
nothing at all.

```
:XKS3#   ->  1#
:XKR#    ->  1,4,,,,,,0,0,0,0,2,-1,1102,1250#                       RA runs
:XKR#    ->  3,5,,1217,1214,695,701,1,1,0,0,2,-1,1102,1250#         done, both normal
:XKR#    ->  4,6,s,1220,1211,,,1,0,0,0,2,-1,1102,1250#              a STOP during the DEC legs
:XKPR+#  ->  231,0,3A3C3D...#
```

## `:MS#` — GoTo with the LCD's safety checks

`:Sr…#` and `:Sd…#` set the target as before; `:MS#` now runs the LCD Point screen's checks first, in this order,
against the board's clock, site and the `minalt` setting:

1. a driver or mount fault → refused;
2. date or time not set since boot → refused; then (v0.20) the site, then home on every counted axis;
3. impossible input (year outside 2000..2099, coordinates out of range) → refused;
4. the target within 15° of the Sun → refused (this wins over the altitude check);
5. the target below `minalt` now → refused;
6. a target neither side of the meridian flip reaches within the RA ring ends (`raphys` each side of home, tracked hours
   included; possible only with `raphys` under 6 h) → refused (the LCD's GoTo: error beep and "Past the limit"). The
   flip limits `raliml`/`ralimr` count only within 12 h minus `raphys` to `raphys`, so the GoTo takes a side that fits
   whenever one does.

Only an accepted GoTo moves anything. Replies (the refused form is Meade's `1<message>#`; the firmware never uses
Meade's `2…#`, so Iris's `GotoReply` shape ends on any first byte other than `1`):

| Reply | Meaning |
|---|---|
| `0` (no `#`) | accepted, slewing |
| `1Driver fault#` | a fault is active (`:XU` `fault` ≠ 0 or `state` = 7) |
| `1Set date and time first#` | the clock is not set since boot |
| `1Set the site first#` | v0.20: the site is not set since boot (`:St`/`:Sg` or the LCD) |
| `1Set home first#` | v0.20: home is not set since boot on every counted axis (`:XU` `home`) |
| `1Invalid target#` | impossible input, or a target no side reaches within the RA ring ends (`raphys` under 6 h) |
| `1Too close to the Sun#` | within 15° of the Sun |
| `1Below minimum altitude#` | below the minimum altitude setting |
| `1LCD in use#` | a move Motus's LCD started is running (`:XU` `lcd`, [LCD priority](#lcd-priority-m15)) |

Iris may also answer `:MS#` itself with `1Queue full#`, `1Stopped#`, `1Target expired#` or `1Not in control#`
(a watching phone: another phone controls the mount, m12) (arbiter, see `firmware/iris/src/core/Arbiter.cpp`). Match the exact strings to show your own text (EN/TR).

This applies to every LX200 client, Stellarium included: set date, time and site (`:SC`, `:SL`, `:SG`, `:St`,
`:Sg`) and home (the LCD, the phone, or `:XHP`) after every power-up before the first GoTo, or `:MS#` refuses with
`1Set date and time first#`, `1Set the site first#` or `1Set home first#`.

## `:XHC<raSec>,<decArcSec>#`, `:XHS<raSec>,<decArcSec>#` — set home from a plate solve

Home is set at the OAE marks by eye. A Sync (`:CM#`) then only shifts the sky reference; the step counters stay on the
home set by eye, and the RA software limits and the meridian flip count from there. `:XHS` moves the counters instead:
with the sky reference back at its home value (DEC 0; RA the LST + 6 h, less what tracking turned since home), the RA
and DEC counters become what the mount needs to show the given position. In effect home = current position minus the
solved offset. Moves no motor. `:XHC` answers the same without changing anything (the phone asks it to decide
whether to offer the button).

`<raSec>`: the solved RA (JNow) in seconds of time, `0`..`86399`; `<decArcSec>`: the solved Dec in arc-seconds,
`-324000`..`324000` (as `:XU`'s `tgtRa`/`tgtDec`). Reply:

```
<result>,<raShift>,<decShift>#
```

| Field | Values |
|---|---|
| `result` | `1` taken (`:XHS`) / would be taken (`:XHC`); `0` refused: the mount not idle or tracking, setup not ready (v0.20: `:XU` `lock` says which; before, the clock alone), or a fault (also a malformed command); `2` not near home: an axis more than 30° from home by the counters (RA with the tracked hours); `3` the solve within 15° of the pole (the RA angle cannot be read there: move DEC 15-30° from home); `4` the correction over 5° on an axis (a home set by eye is not that far off: a bad solve or the other side of the pole); `5` DEC turned the other way from home than GoTos turn it (the mount's position model, +12 h when DEC is below home, and its GoTo maths disagree there, upstream: the corrected counters would not be where a GoTo goes); southern sites are taken like northern ones (untested on a real mount); `6` the mount does not track: start tracking, then solve (the solve was taken a while before `:XHS`; tracking cancels the sky's turn meanwhile, idle nothing would: 0.25° of RA home a minute) |
| `raShift`, `decShift` | how far the counters move (or would move, for `2`..`5`; `0` for `6`), axis arc-minutes, signed (`0` when `result` is `0`) |

A taken one counts as a Sync (`:XU` `synced` 1, the position is the last target) and makes the home reference final.
Motus before v0.19 does not answer: treat no reply as not supported. Iris sends `:XHS` itself for the Align
page (`POST /api/cam/solve {"sync":true,"home":true}`, after the same "moved since the solve" check as a Sync). A STOP does not drop a `:XHS` already queued in the arbiter
(it moves no motor, so it is not a motion command): it still applies after the STOP.

```
:XHC20117,252000#  ->  1,118,-34#    DEC 20° from home: the counters would move RA +1.97°, DEC -0.57°
:XHS20117,252000#  ->  1,118,-34#    done
:XHC20117,288000#  ->  3,412,-35#    Dec 80°: too near the pole (refused; the shifts say what it would move)
```

## `:XP` — the pointing model (v0.22)

Iris fits a pointing model (six TPoint terms) from its plate solves and sends it here; Motus applies it to
every GoTo (any client, the LCD's Point GO, Centre's offset GoTo) and to its position readings. Design:
`plans/archive/m25-pointing-model/design.md`; formula: `firmware/common/oac_pointing` (shared by both parts); state:
`firmware/motus/src/core/PointingState.cpp`. RAM only: a Motus boot starts with no model.

| Command | Reply | Meaning |
|---|---|---|
| `:XPR#` | `<raArcsec>,<decArcSec>,<side>,<epoch>,<lstSec>#` | the raw position (the counters, never the model): RA in arc-seconds `0`..`1295999` (1″ steps, not the 15″ of a time second), Dec in arc-seconds `-324000`..`324000`, `side` `0` home side (the DEC counter at or above home) / `1` flipped, the geometry `epoch` `0`..`65535`, Motus's LST in seconds of time `0`..`86399` |
| `:XPT<k>,<arcsec>#` | `1#` / `0#` | stage term `k`: `0` IH, `1` ID, `2` CH, `3` NP, `4` MA, `5` ME; `arcsec` a whole number `-7200`..`7200` |
| `:XPA<epoch>,<sides>#` | `1#` / `0#` | the staged terms become the model if `epoch` is the current one (else `0#`: the geometry changed since the points); `sides` `1`..`3` is the pier sides the fit's points cover, bit 0 the home side, bit 1 flipped (`3` both). The staging resets to zeros either way, so a model is never half sent |
| `:XPC#` | `1#` | no model; the epoch stays |
| `:XPG#` | `<on>,<epoch>,<ih>,<id>,<ch>,<np>,<ma>,<me>,<sides>#` | the state (console, bench): `on` `0`/`1`, the terms in arc-seconds, `sides` as `:XPA` (`0` with no model) |

- Any client may send them; Motus validates every value: a term past 7200″, `k` past 5, `sides` not `1`..`3`, a
  missing comma, a sign on `k`, junk or anything after the last field answers `0#` and changes nothing. Unstaged terms
  are zero. The longest command, `:XPA65535,3#`, is 12 characters.
- **The model** (TPoint form, `oac_pointing.hpp`): it is a function of the raw position, sky = raw + shift, with the
  hour angle H = LST - RA and s = +1 on the home side, -1 flipped:
  `dH = IH + s·CH·sec d + s·NP·tan d - MA·cos H·tan d + ME·sin H·tan d`, `dD = s·ID + MA·sin H + ME·cos H`;
  RA_sky = RA_raw - dH, Dec_sky = Dec_raw + dD; sec and tan use d clamped to ±85°; the shift on the sky is capped at 2°.
- **Sides**: on a pier side outside `sides` the model is the identity there (no correction on GoTos or readings):
  CH, NP and ID change sign with the side, so a fit from one side's points can be tens of arcminutes off on the other.
- **GoTo**: the side is picked from the target as without a model, then the raw position for that side is computed;
  if it lies past that side's limit (the home side: `raliml`/`ralimr`; the flip side: the RA ring end) the GoTo takes
  the other side once if it fits there, never back. The ring guard (`raphys`), the DEC limits and the flip see the corrected steps; the
  minimum altitude and the Sun check stay on the sky target. `:Gr`/`:Gd`, `:XU` `tgtRa`/`tgtDec` stay the client's target.
- **Readings**: `:GR`/`:GD`, `:GX`'s RA and Dec and the LCD show the sky position through the model (side from the DEC
  counter) while one is on, so the mount reads the target after a corrected GoTo; they jump by the model's shift when
  it loads or clears. `:XPR#` always reads raw.
- **Geometry epoch** (`:XPR#`, `:XPG#`, `:XU` field 18): every one of these bumps it and drops the model and the
  staging: a Sync (`:CM#`, the LCD), Set home (`:SHP#`, `:XHP` RA or DEC, the LCD), `:XHS`, `:SS`/`:SH` and every date,
  time or longitude change that resets the RA home reference (`setLST`), the pending home reference being taken, a
  hemisphere change (`:St`), `:XST` (tracking counter), a change of `rasteps`/`decsteps` (`:XSR`/`:XSD`, the LCD) or of
  the RA/DEC invert rows, `:XFR`, and the start of any AZ or ALT motor move from any source (`:MAZ`/`:MAL`, `:MAA`,
  `:XCM`, the hold run, the LCD's Adjust): those turn the polar axis. A STOP changes nothing. `:XPC#` does not bump it.

```
:XPR#           ->  786405,195322,0,4,73810#   RA 14:33:47.0, Dec +54:15:22, home side, epoch 4, LST 20:30:10
:XPT0,-312#     ->  1#
:XPT5,7201#     ->  0#                          past 7200″
:XPA4,1#        ->  1#                          the six staged terms are the model, home side only
:XPA3,3#        ->  0#                          stale epoch: refused, staging dropped
:XPG#           ->  1,4,-312,45,0,0,120,-88,1#
:XPC#           ->  1#
```

## `:XL` — removed

The MPU-6050 level commands of v0.12-v0.18 (`:XLGS#`, `:XLH#`, `:XLA#`, `:XLR#`, `:XLD#`, `:XLC<alt>#`, `:XLCD#`) were
removed in v0.19 with the sensor. Every `:XL...` now answers `0#` (upstream's digital-level family, never built on these
boards); none of them moves anything. Home is set at the OAE marks (`:SHP#`, the LCD's Set home) and refined by plate
solving.

## `:XNF<pos>,<moving>#` — the focus motor on Iris (Iris only)

The camera module's focus motor is driven by Iris (`firmware/iris/src/hw/Focus.cpp`), which answers every `:F...`
command and `:MXf<n>#` itself; the page uses `GET/POST /api/focus` (architecture §6). Iris sends this command
to Motus between client commands, every 250 ms while its focus motor moves (and for the poll that reports its stop), while an autofocus run is live and for
10 s after a reply that carried an order (`S`, `Z` or a non-zero move), else every 1 s (since v0.20; the command and
its reply are unchanged, so older and newer Iris and Motus mix); clients are refused it like every `:XN`.

- `pos`: Iris's focus position in half steps, `-99999999..99999999` (in practice `0..kFocusMaxSteps`);
  `moving`: `1` while it moves or an autofocus run is live, else `0`. Checked strictly (digits, one `-`, the `,`, nothing after).
- With `FOCUS_ON_IRIS` (Robin E3 example config) the LCD's Adjust page shows this position and state on its Focus
  axis (hidden after 5 s without the command) and queues its Focus moves, STOP and Set Focus home for Iris.
  `moving` is `1` for the whole autofocus run, gaps between samples included. It does not change `:XU` `state`: an LCD click then stops only the focus (and ends the autofocus run); a mount STOP stops it too.
- Reply: the orders queued since the last poll, `[S][Z]<n>#`: `S` stop first, then `Z` set zero, then move by `n`
  half steps (`n` may be `0`). Moves add up; a STOP drops the moves queued before it. Examples: `0#` nothing,
  `-120#`, `S0#`, `Z40#`. At most `Z-99999999#`. Without `FOCUS_ON_IRIS`: `0#`. Malformed: `#` alone (nothing
  taken). Motus sends `S` only as `S0#`; Iris still accepts the full form.
- STOP delivery (`core/FocusLink.hpp`): a garbled reply must not lose a STOP, so Motus repeats `S0#` in every reply
  until a poll that came after at least two of them reports `moving` `0` (a repeated `S` is harmless: Iris
  stops again). A reply that never arrives makes Iris pause the poll for 30 s, so the STOP expires
  undelivered. Zero and moves queued meanwhile wait for that. A STOP is never delivered late: one pressed while the
  link is stale (no poll for 5 s) is dropped, a pending one expires 2 s after the press, and the first poll after a
  stale gap drops every queued order.
- Motus firmware without the command never answers it: Iris then pauses the poll for 30 s.

```
:XNF50000,0#  ->  0#
:XNF50000,0#  ->  400#        the LCD turned the Focus knob by 400 half steps
:XNF50120,1#  ->  S0#         the LCD's STOP while it moved
:XNF50160,0#  ->  S0#         stopped, one S so far: once more
:XNF50160,0#  ->  0#          stop confirmed
```

## `:XNZ#` — Iris zeroed its focus (Iris only, v0.20)

Iris sends it, as its own command, after a client set its focus counter to 0 (the phone's focus Set zero,
`POST /api/focus {"zero":true}`, or `:FP0#`): Motus sets the Focus `home` flag. Not after the LCD's own Set Focus
home (Motus set the flag already), and only to a Motus build whose `:XU#` has the `lock` field (v0.19 Motus would cost a
reply cap per zero). Reply `1#`. Motus before v0.20 does not answer (one reply cap); Iris never
waits on it. Clients are refused it, as every `:XN`.

## `:XNZ0#` — Iris restarted (Iris only, after v0.22.0)

Iris sends it once per Iris boot, as its own command, when it drives the focus (`FOCUS_ON_IRIS`): its focus
counter starts anywhere after a restart, so Motus drops the Focus `home` flag (`:XU#` field 15) until the focus is
zeroed again (`:XNZ#`, the LCD's Set Focus home). Sent before any `:XNZ#` of that boot, and only to a Motus build whose `:XU#`
has the `stops` field (an older Motus build ignores the leaf and would cost a reply cap). Reply `1#`. Clients are refused it,
as every `:XN`.

## `:XNS<tag><count>[<index><joined><ssid>]#` — a saved network for the LCD (Iris only, after v0.22.0)

Iris hands Motus its saved networks one entry per command, for the LCD's Settings > Network > Saved networks
list: `tag` 3 digits, Iris's name for the whole list (a counter, mod 1000, Iris bumps whenever the names, their
order or the joined entry change, starting at a random value each Iris boot), `count` 1 digit (Iris keeps up to 5), then for `count` > 0 `index` 1 digit (`0`..`count`-1), `joined` `1` while
Iris's station holds that network, else `0`, and the name, cut and cleaned as `:XNN`'s (at most 20 characters, `#` and
control bytes as `?`, spaces kept: Motus's parser keeps them for `:XNS` too). An empty list is `:XNS<tag>0#`. The
longest command is exactly 31 characters. Passwords never cross the link.

Motus drops the list it holds when the tag changes (none is shown or joinable meanwhile) and holds the new one
(`:XU#` field 20) once every entry it shows (5) has come.
Iris sends the entries in turn, one every 250 ms, whenever field 20 differs from its own tag (a list edit, a join,
Motus's restart), and only to a Motus build whose `:XU#` has field 20 (an unanswered `:XU#` stops both until one answers with it). Reply `1#`, `0#` malformed. Clients are refused it, as
every `:XN`.

```
:XNS042200Home Net#     ->  1#        entry 0 of 2, list tag 042
:XNS042211Phone#        ->  1#        entry 1, the joined one
:XNS1370#               ->  1#        no saved network
```

## `:XNC<channel>#` — the update channel, and the LCD's network orders (Iris only, after v0.22.0)

Iris's update channel, `0` Stable, `1` Beta, about once a second, only to a Motus build whose `:XU#` has field 20. The reply
hands over the LCD's orders: `<channel>[J<index><tag>]#`, the channel Iris is to use (the LCD's Settings > System >
Updates pick, else the one it sent) and, when the LCD's Saved networks list asked to join one, `J`, its index and the tag
of the list it showed. Iris switches the channel when the reply differs from what it sent, and joins only when the tag
is still its own (a phone may have edited the list since): the network goes first in its list, and a link to another one
is dropped for a round once the mount rests and no session, download or update runs and, with Own WiFi On, no phone is
on its access point (60 s at most, else the new order alone stays); that round tries it first. Orders go out in three replies (a reply may be lost; a join
taken twice changes nothing, its tag has moved on), a channel pick ends as soon as `:XNC` reports it; one not sent within
10 s is dropped, and 5 s without `:XNC` drops the list, the channel and the orders on Motus (its LCD rows lock: **No
Iris**, or **Iris too old** while `:XNM` still comes). `#` alone: malformed, nothing taken.

```
:XNC0#  ->  0#          nothing asked
:XNC0#  ->  1#          the LCD picked Beta
:XNC1#  ->  1J0042#     join entry 0 of list 042
```

## `:XNP<n>#` — Iris's focus steps per mm (Iris only, v0.20)

Iris sends it, as its own command, at boot and whenever the phone's Focus card settings change: `<n>` is Iris's
focus half steps per mm of drawtube, times 10, `1`..`9999999` (half steps per motor turn x gear / drawtube mm per knob
turn x 10; `8192` = 819.2 by default). The LCD's Focus sizes in mm move by it; Motus keeps 819.2 until told (RAM
only). Sent only to a Motus build whose `:XU#` has the `lock` field (v0.19 Motus would cost a reply cap), and again once
Motus answers after a lost `:XU#` reply (it may have restarted). Reply `1#`, `0#` malformed. Clients are refused it, as every `:XN`.

```
:XNP8192#  ->  1#
:XNP0#     ->  0#
```

## Commands Iris sends for plate solving (Iris only)

No new commands but `:XHS` (above): Iris's plate solver and polar alignment (`firmware/iris/src/hw/Solve.cpp`, architecture §6) send
standard ones as Iris's own, through the arbiter, one at a time between client commands:

| Command | Reply Iris expects | Use |
|---|---|---|
| `:GR#`, `:GD#` | `HH:MM:SS#`, `sDD*MM'SS#` | the mount's position, the search hint (JNow) |
| `:SrHH:MM:SS#`, `:SdsDD*MM:SS#`, `:CM#` | `1`, `1`, `NONE#` | Sync to the solved position, each only after the previous reply |
| `:XHS<raSec>,<decArcSec>#` | `<result>,<raShift>,<decShift>#` | Set home from solve (above): instead of the Sync triple |
| `:XCA0#` | `r,1,<stepsPerDeg>,...#` | polar alignment: RA microsteps per degree |
| `:GX#`, `:XGT#` | `<state>,<motion>,<raSteps>,<decSteps>,<trkSteps>,...#`, `<float>#` | polar alignment: where the RA axis is (steps + tracked hours), so the turn stays inside the RA limit |
| `:MXr<n>#` | `1` | polar alignment: the RA turn between the two frames |
| `:XU#` | `<state>,...#` | the automatic polar loop, Sync and Set home from solve: refused before anything else when `lock` is not `0` (`noclock`, `locksite`, `lockhome`; no `lock` field: no refusal); polar alignment: wait for `state` 0 or 1 after the turn; before an ALT/AZ move `fitted` and `axisFaults` (AZ, ALT usable) and `limitRefused`, then wait until the state before the move is back (tracking -> idle meanwhile = the LCD's STOP), then `limitRefused` again (a change = Motus's AZ/ALT limit refused a move) |
| `:MAL<arcmin>#` | none (silent) | Correct ALT, once per polar result (positive raises if the ALT motor's direction is set right); also each round of the automatic polar loop and the guider's polar nudge. Refused whole, silently, when its target passes the ALT limit (`altlim`): Iris then reads `:XU` field 14 and ends the run `altazlimit` |
| `:MAZ<arcmin>#` | none (silent) | Correct AZ, once per polar result, in AZ-axis arcmin (the sky error / cos latitude; positive turns right, `kMazRightSign`, not bench-verified); also the automatic loop and the guider's nudge. Refused as `:MAL`, past `azlim` |
| `:XGL#`, `:Gt#` | `HHMMSS#`, `sDD*MM#` | the guider's polar nudge: Motus's LST and latitude (with `:GR#`: the hour angle of the guided field) |
| `:hF#` | none (silent) | the automatic alignment (v0.20): Go home after the polar loop and again at the end; then the wait until the mount tracks again at home (with setup ready Motus starts tracking on arrival; tracking -> idle meanwhile = the LCD's STOP); before it, and before `:MXd`, the first `:MXr` and `:XHS`, an `:XU#` read must say Tracking |
| `:XCA1#`, `:MXd<n>#` | `d,1,<stepsPerDeg>,...#`, `1` | the automatic alignment: DEC 20° off the pole (positive steps per Motus's own DEC sign, the side `:XHS` takes), then the wait as after the RA turn |
| `:Gr#`, `:Gd#` | `HH:MM:SS#`, `sDD*MM'SS#` | Centre on target (v0.21) with no target given: the mount's GoTo target (Iris's own last Centre aim read back as the target it centred on) |
| `:SrHH:MM:SS#`, `:SdsDD*MM:SS#`, `:MS#` | `1`, `1`, `0` | Centre on target (v0.21): a GoTo in the mount's own coordinates by the solved offset (no Sync), at most 3, each after an `:XU#` read that says Tracking with no client move or STOP since the start; then the wait as after the RA turn and the settle time |
| `:XCM0,<+-5>,0#`, `:XCM1,<+-5>,0#` | `1#` | the Frame page's nudge (v0.21): 5" at the Guide rate, the pad's signs (RA + = east = `:Me#`), after an `:XU#` read that says idle or tracking |
| `:Q#` | none | the halt of the RA turn, an ALT/AZ move, a Go home, the DEC turn or a Centre GoTo on a panel Stop, a timeout or a failed step (written at once, outside the idle gate) |

The phone sends nothing between the automatic alignment's stages (tracking is started by the user beforehand, a readiness item). A STOP from any client ends
a running solve, polar run or automatic alignment.

## LCD: Polar alt row

Settings > Setup shows a read-only **Polar alt** row after Latitude: |latitude| to 0.1° (the polar axis elevation
the mount needs), e.g. `Polar alt     41.0°`. The page shows the same value next to Latitude (it has it from
`:Gt#`); it is not a setting and has no command.
