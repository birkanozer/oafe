# LX200 extensions: UI state, settings table, GoTo safety, level

The Drive's own LX200 commands the phone page uses for the LCD's state, its settings table and the GoTo
checks. This file is the contract: build the page from it, not from the firmware sources. Firmware:
`firmware/drive/src/core/meade/MeadeParserUi.cpp` (parsing), `firmware/drive/src/core/ui/UiProtocol.cpp` (reply bodies),
`firmware/drive/src/core/ui/UiSettings.cpp` (the table). Link: `firmware/link/src/core/ReplyShape.cpp` (reply shapes).

The Link's own `:XN` commands (WiFi status to the Drive) are in [architecture.md](architecture.md) §6; `:XNF`
(the focus motor on the Link) is below.

`:XNV#` (firmware version, board, official/custom, loader) and `:XNB#` (restart into the OAFE loader) are Link-only
too; formats and rules in [loader-protocol.md](loader-protocol.md).

## General rules

- A command is `:` + text + `#`, at most **31 characters** in all (the Link's framer and the Drive's serial
  buffer). Every command below is far shorter.
- **Every reply ends with exactly one `#`**, and no `#` appears inside it. The Link's arbiter ends the reply on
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
| 3 | Focus (the Link's motor with `FOCUS_ON_BRIDGE`, the example config; else the Drive's own) | `:MXf<n>#` (answered by the Link when it drives the focus) |
| 4 | ALT | `:MXl<n>#` |

`:MX` replies `1` (no `#`) when the move is scheduled, `0` otherwise (architecture §3a). From v0.18 an `:MXr` whose
target lies past the RA ring ends (`raphys` on both sides of home, shifted by the hours tracked) is refused with `0`
and nothing moves; a move back inside from beyond a limit is always taken. Like an accepted one, a refused `:MXr` ends
a running manual slew (`:XSM1#` + `:XSX`) first. Older Drives move anyway.

## `:XU#` — UI state

Read it on connect and poll it (about once a second is plenty; it is cheap). The Link polls it too, one poll for all its uses: once a second
(its `state` gates Link updates and WiFi scans, architecture §6) and at once before a guide pulse (only while
Tracking), a plane-track update, the SNTP clock set and during a polar alignment's RA turn. It is built from a fresh snapshot of
the mount, so it already shows a `:CM`, `:SC` or `:MS` sent just before.

Reply: 13 comma-separated fields, then `#` (a Drive before v0.18 sends the first 12; read field 13 as `0` when it is
missing, and accept more fields than you know):

```
<state>,<date>,<time>,<synced>,<rebooted>,<low>,<fault>,<axisFaults>,<fitted>,<target>,<tgtRa>,<tgtDec>,<unsaved>#
```

| # | Field | Values |
|---|---|---|
| 1 | `state` | `0` Idle, `1` Tracking, `2` Slewing (GoTo), `3` Jogging (manual jog, a step move, AZ/ALT or the Drive's own Focus moving, or the driver check running; the Link's focus motor never changes `state`: with `FOCUS_ON_BRIDGE` (the example config) a client that must know whether the focus moves asks the Link, `GET /api/focus` `moving`), `4` Parking, `5` Homing (the LCD's Go home, `:hF#`, `:hP#`, until the axes stop), `6` Parked, `7` Fault. `4`, `6` and `7` do not occur on the Robin E3 (there is no park: `:hP#` goes home; a fault shows in `fault`, with `state` from the motion); treat them as moving, idle and fault if they ever appear |
| 2 | `date` | `1` the date was set since this boot, else `0` |
| 3 | `time` | `1` the time was set since this boot, else `0` |
| 4 | `synced` | `1` a Sync is in effect (LCD Point SYNC, LCD Sync on target, LX200 `:CM#` or `:SY…#`), else `0` |
| 5 | `rebooted` | `1` the last reset was unplanned (watchdog, software or low-power reset): date and time were lost |
| 6 | `low` | `1` the LCD shows BELOW MIN ALT: tracking with the mount under the minimum altitude (set below it, cleared 1° above it) |
| 7 | `fault` | `0` none, `1` RA driver, `2` DEC driver, `3` another driver (see `axisFaults`), any other value a mount fault |
| 8 | `axisFaults` | 5 characters `0`/`1` in axis-id order (RA, DEC, AZ, Focus, ALT): `1` = that driver failed its UART test at boot; never move that axis |
| 9 | `fitted` | 5 characters `0`/`1` in axis-id order: `1` = the motor is configured on the Drive (RA and DEC always `1`). Focus `1` means the Drive's own focus motor, or with `FOCUS_ON_BRIDGE` the Link's focuser while the Link reports it (`:XNF` within 5 s) |
| 10 | `target` | `1` there is a last target, else `0` |
| 11 | `tgtRa` | last target RA in seconds of time, `0`..`86399` (`0` when `target` is `0`) |
| 12 | `tgtDec` | last target Dec in arc-seconds, `-324000`..`324000` (`0` when `target` is `0`) |
| 13 | `unsaved` | `1` a settings change waits in RAM for the flash write (a board without an I2C EEPROM writes once the mount is idle: lost if the power goes first; the LCD shows NOT SAVED YET), else `0` (always `0` with the AT24C32) |

The last target is the last of: an LCD Point GO or SYNC, an accepted LX200 `:MS#`, `:CM#` or `:SY…#`. It stays
until reboot.

`synced` drops to `0` on `:SC` (date), `:SL` (time), `:SG` (UTC offset), `:Sg` (longitude), `:SS` (LST), `:SH`
(hour angle), `:SHP#` (set home here), `:XFR#` (factory reset), and on the LCD's matching Setup edits and Set home.
Latitude (`:St`) does **not** clear it (the LCD does the same). Ask "Clears Sync" on the page before sending one of
those while `synced` is `1`; the firmware does not ask.

Examples:

```
:XU#  ->  1,1,1,0,0,0,0,00000,11000,0,0,0,0#                 tracking, clock set, RA and DEC only, no target
:XU#  ->  2,1,1,1,0,0,0,00000,11110,1,45296,-163800,0#       slewing to 12:34:56 -45:30:00, synced, AZ and Focus fitted
:XU#  ->  0,0,0,0,1,0,0,00000,11111,0,0,0,0#                 idle after an unplanned reset: set date and time
:XU#  ->  0,1,1,0,0,0,3,00100,11111,0,0,0,0#                 idle, the AZ driver failed: fault page on the LCD
```

### The LCD's locks, from `:XU`

The page should lock the same things the LCD locks (the firmware still enforces the GoTo ones on `:MS`):

| Action | Allowed when |
|---|---|
| GoTo (`:MS`), Sync (`:CM`, `:SY`), Track here (`:MT1`) | `date` = 1 and `time` = 1, and no fault (`fault` = 0, `state` ≠ 7). Stop tracking is never locked |
| Step move / jog of an axis | that axis is fitted and its `axisFaults` character is `0`; no fault |
| Sync on target | `target` = 1 and the clock is set |
| Set home (`:SHP#` sets RA and DEC home here; `:hZ#` sets AZ and ALT home; there is no LX200 command for one axis alone) | `state` = 0 (Idle) |
| Go home (`:hF#`, `:hP#`) | no fault |
| Moving (show STOP, refuse other moves) | `state` is 2, 3, 4 or 5 (an `:MX` step move may take one poll to show) |

## `:XC` — the settings table

The LCD's Settings rows and the page's settings rows come from one firmware table. Ids are stable: rows are only
ever appended. The page should build its settings form from `:XCN#` + `:XCL<id>#`, using `key` to place a row (for
example `ownwifi` on the Network page) and the type to pick the control.

### `:XCN#` — row count

Reply `<n>#`; rows have ids `0`..`n-1`. Today: `48#`.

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
| `group` | `S` the LCD's Settings list, `N` the LCD's Network page, `L` the LCD's Level page (the phone's Setup level box), `M` the LCD's Motors pages (Settings > Motors > RA/DEC/AZ/ALT). The LCD's System page (Settings > System) sends `S` too: the phone lists those rows with the Settings ones |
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
:XCL5#  ->  5,I,-2000,2000,0,0,L,lvlalt,deg|ALT offset|ALT ofset|||2#
:XCL6#  ->  6,I,-1800,1800,0,0,L,lvlra,deg|RA zero|RA sifir|||1#
:XCL7#  ->  7,I,5,100,10,10,L,lvltol,deg|Tolerance|Tolerans|||2#
:XCL8#  ->  8,I,1000,9999,8812,8812,M,rasteps,st/deg|RA Steps|RA Adim|||1#
:XCL9#  ->  9,I,100,707,707,707,M,racur,mA|RA Current|RA Akim|||0#
:XCL10# ->  10,I,0,100,50,50,M,rahold,%|RA Hold|RA Tutma|||0#
:XCL11# ->  11,E,0,1,0,0,M,rachop,|RA Mode|RA Mod|Stealth/Spread|Sessiz/Guclu|0#
:XCL12# ->  12,B,0,1,0,0,M,rainv,|RA Invert|RA Ters|Off/On|Kapali/Acik|0#
:XCL13# ->  13,I,100,2400,1200,1200,M,raspd,st/s|RA Speed|RA Hiz|||0#
:XCL14# ->  14,I,100,9999,6000,6000,M,raacc,st/s2|RA Accel|RA Ivme|||0#
:XCL15# ->  15,I,100,9999,2000,2000,M,decsteps,st/deg|DEC Steps|DEC Adim|||0#
            16..21 deccur (707, 100..707), dechold, decchop, decinv, decspd (1300, max 2600), decacc (6000) as RA's
            22..27 azcur (162, 50..162), azhold (30), azchop, azinv, azspd (6400), azacc (3200, max 6400)
            28..33 altcur (162, 50..162), althold (30), altchop, altinv, altspd (3200, max 6400), altacc (1600, max 3200)
:XCL34# ->  34,I,-1800,1800,0,0,L,lvldec,deg|DEC zero|DEC sifir|||1#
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
:XCL47# ->  47,B,0,1,1,1,S,mpu,|MPU-6050|MPU-6050|Off/On|Kapali/Acik|0#
:XCL48# ->  #
```

The Motors rows' `def` (and the AZ/ALT current ceiling, the speed and acceleration maxima) are the board's own
compile-time values; the ones above are the Robin E3 example config's.

| Key | Values |
|---|---|
| `lang` | the LCD's language, a slot: `0` `OAFE_LCD_LANG1`, `1` `OAFE_LCD_LANG2`, then `OAFE_LCD_LANG3..5` (official images: English, Turkish, French, German, Spanish, `max` `4`; the choices name them). A one-language build has `max` `0` and no row on the LCD. The page may follow it or keep its own |
| `minalt` | minimum altitude for GoTo and the BELOW MIN ALT warning, degrees, `-10`..`30` |
| `beep` | `0` off, `1` on: the LCD's click ticks only (safety beeps always sound) |
| `supply` | `0` Auto (supply-sense plug picks it), `1` 12 V, `2` 15 V, `3` 20 V, `4` 24 V. Without the sense plug the value follows the applied voltage (`1`..`4`) and Auto cannot be set |
| `ownwifi` | `0` Auto (own access point only when no hotspot is found), `1` On (always, the default), `2` Off (hotspot only); the Link reads it with `:XNG#` |
| `lvlalt` | MPU-6050 ALT offset, 0.01 deg (`-2000`..`2000`); set by `:XLC` (Calibrate), editable |
| `lvlra` | MPU-6050 RA zero, 0.1 deg (`-1800`..`1800`); set by `:XLC`, editable |
| `lvltol` | Level ALT, Home RA and Home DEC tolerance, 0.01 deg (`5`..`100`, default `10` = 0.10 deg) |
| `lvldec` | DEC sensor zero (the optional second MPU-6050), 0.1 deg (`-1800`..`1800`); set by `:XLCD#`, editable |
| `rasteps`, `decsteps` | slew microsteps per degree: RA in 0.1 (`1000`..`9999` = 100.0..999.9), DEC whole (`100`..`9999`). The mount's own value (the same as `:XGR#`/`:XGD#`, stored by the mount, set by `:XSR`/`:XSD` too); the row follows it. AZ and ALT have no steps row (tens of thousands per degree, past four digits) |
| `racur` `deccur` `azcur` `altcur` | TMC2209 run current, mA RMS requested (the driver rounds to its 1/32 steps). RA/DEC from `100`, AZ/ALT from `50`, never above the configured value (already the motor's rating: lower only; a higher ceiling needs the config changed and a rebuild) |
| `rahold` ... `althold` | standstill current, % of the run current (`0`..`100`) |
| `rachop` ... `altchop` | `0` Stealth (stealthChop; RA and DEC hand over to spreadCycle above `TMC_TPWMTHRS`), `1` Spread (spreadCycle always: more torque, louder) |
| `rainv` ... `altinv` | `1` reverses the motor (the TMC2209 shaft bit) on top of the configured direction |
| `rabl` `decbl` `azbl` `altbl` | gear backlash, slew microsteps (`0`..`2000` RA and DEC, `0`..`9999` AZ and ALT; `0` = off, the default): taken up uncounted on every reversal, so the counted position stays true (architecture, "Backlash"). The last row of each LCD motor page. `rabl` is also `:XGB#` / `:XSB<n>#` on the Drive. Guide pulses never get it: the Link's guider owns DEC backlash on pulses |
| `raspd` ... `altspd`, `raacc` ... `altacc` | slew max speed (microsteps/s; RA and DEC still scaled by the supply voltage) and acceleration (microsteps/s²), `100`..twice the configured value (at most `9999`) |

| `raliml` `ralimr` | RA software limits left / right of home (as `RA_LIMIT_LEFT` / `RA_LIMIT_RIGHT`; which side is east depends on the hemisphere), 0.01 h (`100`..`900`): where a GoTo flips (`RA_LIMIT_LEFT` / `RA_LIMIT_RIGHT` the first-boot defaults); the mount takes a change at once (also while tracking, not while slewing) |
| `ratrklim` | how far RA may track past home, 0.01 h (`RA_TRACKING_LIMIT`) |
| `raphys` | where the RA ring ends, 0.01 h from home (`100`..`RA_PHYSICAL_LIMIT`: only shorter than built); slews stop there, and the Link's polar RA turn reads it (`:XCL42#`) to stay inside it |
| `declimu` `declimd` | DEC software limits up / down from home, whole degrees (`1`..`180`): the mount's own stored limits (as `:XSDLU`/`:XSDLL`, mirrored like the steps rows), `DEC_LIMIT_UP` / `DEC_LIMIT_DOWN` until set |
| `trackboot` | `1` starts tracking at power-on (`TRACK_ON_BOOT` the first-boot default) |
| `knobinv` | `1` reverses the LCD knob (`ENCODER_INVERT` the first-boot default) |
| `mpu` | `1` uses the optional MPU-6050 (Level page, `:XL...` runs), `0` ignores it: `:XLGS#` then reports no sensor and runs are refused. `max` `0` in a build without the sensor code. No sensor answering behaves as `0` without a fault |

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
  `altbl`) only while the mount moves (`state` 2..5): it may change while tracking, e.g. during guiding.

Effects:
- `lang` switches the LCD's texts at once.
- `supply` `1`..`4` applies that voltage (motor current scaling and the slew speed cap) within one main-loop
  pass; a `:XCG3#` sent in the same few milliseconds can still read the old value. `0` (Auto) applies the sensed
  voltage once the reading is stable and nothing moves.
- `ownwifi`: the Link sees it at its next `:XNG#` poll.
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

## `:MS#` — GoTo with the LCD's safety checks

`:Sr…#` and `:Sd…#` set the target as before; `:MS#` now runs the LCD Point screen's checks first, in this order,
against the board's clock, site and the `minalt` setting:

1. a driver or mount fault → refused;
2. date or time not set since boot → refused;
3. impossible input (year outside 2000..2099, coordinates out of range) → refused;
4. the target within 15° of the Sun → refused (this wins over the altitude check);
5. the target below `minalt` now → refused.

Only an accepted GoTo moves anything. Replies (the refused form is Meade's `1<message>#`; the firmware never uses
Meade's `2…#`, so the Link's `GotoReply` shape ends on any first byte other than `1`):

| Reply | Meaning |
|---|---|
| `0` (no `#`) | accepted, slewing |
| `1Driver fault#` | a fault is active (`:XU` `fault` ≠ 0 or `state` = 7) |
| `1Set date and time first#` | the clock is not set since boot |
| `1Invalid target#` | impossible input |
| `1Too close to the Sun#` | within 15° of the Sun |
| `1Below minimum altitude#` | below the minimum altitude setting |

The Link may also answer `:MS#` itself with `1Queue full#`, `1Stopped#` or `1Target expired#` (arbiter, see
`firmware/link/src/core/Arbiter.cpp`). Match the exact strings to show your own text (EN/TR).

This applies to every LX200 client, Stellarium included: set date, time and site (`:SC`, `:SL`, `:SG`, `:St`,
`:Sg`) before the first GoTo, or `:MS#` refuses with `1Set date and time first#`.

## `:XL` — level: MPU-6050 on the RA axis (Robin E3)

The MPU-6050 on the RA housing gives the polar-axis elevation and the RA angle from home (architecture §4a). These are
new leaves of upstream's digital-level family `:XL`; upstream's own `:XLGC#`, `:XLGR#`, `:XLGT#`, `:XLSP…#`,
`:XLSR…#`, `:XL1#`, `:XL0#` still answer as upstream documents them (pitch/roll, not the values below). Every `:XL`
reply ends with `#`; a firmware built without the sensor support (`USE_GYRO_LEVEL 0`) answers every `:XL` with `0#`.

### `:XLGS#` — status

Poll it while the level controls show (about once a second). Reply:

```
<sensor>,<alt>,<ra>,<temp>,<run>,<result>,<decSensor>,<dec>#
```

| Field | Values |
|---|---|
| `sensor` | `0` no sensor (looked for again every 5 s), `1` reading, `2` no usable reading (just started, implausible magnitude, or the polar axis above 80 deg) |
| `alt` | calibrated polar-axis elevation, degrees, two decimals (`0.00` unless `sensor` is `1`) |
| `ra` | RA angle from the calibrated home, `-180.00`..`180.00` (`0.00` unless `sensor` is `1`) |
| `temp` | sensor temperature, whole deg C (`0` without a sensor) |
| `run` | `0` none, `1` Home RA, `2` Level ALT, `3` the startup sequence (Home RA, Home DEC when a calibrated DEC sensor reads, Level ALT), `4` Home DEC |
| `result` | the last run or calibration: `0` none since boot, `1` running, `2` done, `3` stopped (STOP, or something else moved the mount), `4` no sensor or no fresh reading, `5` timeout (16 moves, a move or a reading too long), `6` the sensor did not follow the move (stalled, scale far off), `7` refused: not idle or a driver fault, `8` refused: RA more than 5 deg from home (Home RA first), `9` out of range (target outside 5..80 deg, ALT more than 15 deg or RA more than 120 deg to go, calibration offsets too big), `10` refused: never calibrated (no `:XLC` or LCD Calibrate stored; editing `lvlalt`/`lvlra` by hand does not count) |

| `decSensor` | the optional DEC sensor (second MPU-6050 at I²C 0x69 on the DEC body): `0` none (looked for again every 5 s), `1` reading, `2` no usable reading. Added after v0.12.0 (v0.12.0 sends six fields: read the two as `0`) |
| `dec` | DEC angle from the calibrated pole, `-180.00`..`180.00` (`0.00` unless `decSensor` is `1`) |

For Home DEC the `result` codes mean: `4` the DEC (or RA) sensor has no reading, `8` RA more than 1 deg from home (Home
RA first), `9` more than 120 deg to go, `10` the DEC sensor was never calibrated (`:XLCD#`).

While a run goes `:XU` `state` is `5` (Homing), also between its moves.

### `:XLH#`, `:XLA#`, `:XLR#`, `:XLD#` — runs

`:XLH#` Home RA (RA turns until the sensor reads 0, then RA home is set there, as the LCD's Set RA home; tracking stays
off), `:XLA#` Level ALT (ALT moves until the polar-axis elevation equals |latitude| within `lvltol`; needs RA within 5
deg of home), `:XLD#` Home DEC (needs the DEC sensor, calibrated: DEC turns until it reads 0, then DEC home is set there,
as the LCD's Set DEC home; needs RA within 1 deg of home), `:XLR#` the startup sequence: Home RA, then Home DEC when a
calibrated DEC sensor reads (else DEC is left alone, as before), then Level ALT. Reply `1#` started, `0#` refused (the reason is in `:XLGS`
`result`). Only from idle (`:XU` `state` 0: not tracking) with no driver fault and a reading. Any STOP (`:Q#`, `:Qa#`,
`:Qe#`, `:Qw#`, `:Qn#`, `:Qs#`, the LCD, the page) ends a run and halts the RA, DEC or ALT move it was on; motion commands for
the axes during a run end it too, and manual speeds (`:XSX`/`:XSY`) are ignored meanwhile. Refused until a calibration
(`:XLC` or the LCD's Calibrate) is stored: a calibration flag kept with the settings, not the offsets themselves (Home
DEC: `:XLCD#` or Calibrate DEC). DEC moves stop at the DEC software limits, counted from wherever DEC was at boot until
DEC home is set: a Home DEC that ends Stopped near a limit needs DEC turned roughly home by hand first. The Link
treats the four as motion.

### `:XLC<alt>#` — calibrate

RA at the OAE home mark (counterweight down), `<alt>` the polar-axis elevation measured another way, degrees: 1 or 2
digits, optionally `.` and 1 or 2 digits (`:XLC41.25#`), 5..80. Stores `lvlalt` and `lvlra` (EEPROM, like an LCD
change) so the reading shows `<alt>` and RA 0, and marks the level calibrated (unlocks the runs). Reply `1#` done, `0#` malformed or refused (no reading, not idle, offsets
beyond the rows' range; the reason is in `:XLGS` `result`). Calibrate near the site latitude, and once more after the
first Level ALT.

### `:XLCD#` — calibrate the DEC sensor

RA at home (Home RA first) and the telescope pointing at the pole (along the polar axis), set by hand or by eye: stores
`lvldec` so the DEC sensor reads 0 there, and marks it calibrated (unlocks Home DEC and DEC in the sequence). Reply `1#`
done, `0#` refused (no reading on either sensor, not idle, RA level never calibrated or RA more than 1 deg from home,
the zero beyond the row's range; the reason is in `:XLGS` `result`). The zero holds whatever the polar-axis elevation:
with RA at home the DEC axis lies in the meridian plane, so Level ALT does not change the DEC reading.

Examples (the two DEC fields follow the six of v0.12.0):

```
:XLGS#      ->  1,38.72,12.40,24,0,0,0,0.00#     reading, nothing run yet, no DEC sensor
:XLGS#      ->  1,41.06,0.02,24,0,2,1,-23.40#    with the DEC sensor: DEC 23.4 deg from the pole
:XLCD#      ->  1#                                pointing at the pole now: DEC reads 0.00
:XLD#       ->  1#                                later: Home DEC started (run 4)
```

v0.12.0 examples (now with `,0,0.00` appended when there is no DEC sensor):

```
:XLGS#      ->  1,38.72,12.40,24,0,0#     reading, nothing run yet
:XLC41.00#  ->  1#                        calibrated at the home mark: now 41.00 and 0.00
:XLGS#      ->  1,41.00,0.00,24,0,2#      (calibration is an outcome too: result 2)
                                          later, the mount moved and set up again:
:XLGS#      ->  1,38.40,14.20,23,0,2#
:XLR#       ->  1#                        started
:XLGS#      ->  1,38.40,3.10,23,3,1#      homing RA (the run field stays 3 through both parts)
:XLGS#      ->  1,41.06,0.02,24,0,2#      done
:XLA#       ->  0#                        e.g. while tracking
:XLGS#      ->  1,41.06,0.02,24,0,7#      refused: not idle
```

## `:XNF<pos>,<moving>#` — the focus motor on the Link (Link only)

The camera module's focus motor is driven by the Link (`firmware/link/src/hw/Focus.cpp`), which answers every `:F...`
command and `:MXf<n>#` itself; the page uses `GET/POST /api/focus` (architecture §6). The Link sends this command
to the Drive about every 250 ms, between client commands; clients are refused it like every `:XN`.

- `pos`: the Link's focus position in half steps, `-99999999..99999999` (in practice `0..kFocusMaxSteps`);
  `moving`: `1` while it moves or an autofocus run is live, else `0`. Checked strictly (digits, one `-`, the `,`, nothing after).
- With `FOCUS_ON_BRIDGE` (Robin E3 example config) the LCD's Adjust page shows this position and state on its Focus
  axis (hidden after 5 s without the command) and queues its Focus moves, STOP and Set Focus home for the Link.
  `moving` is `1` for the whole autofocus run, gaps between samples included. It does not change `:XU` `state`: an LCD click then stops only the focus (and ends the autofocus run); a mount STOP stops it too.
- Reply: the orders queued since the last poll, `[S][Z]<n>#`: `S` stop first, then `Z` set zero, then move by `n`
  half steps (`n` may be `0`). Moves add up; a STOP drops the moves queued before it. Examples: `0#` nothing,
  `-120#`, `S0#`, `Z40#`. At most `Z-99999999#`. Without `FOCUS_ON_BRIDGE`: `0#`. Malformed: `#` alone (nothing
  taken). The Drive sends `S` only as `S0#`; the Link still accepts the full form.
- STOP delivery (`core/FocusLink.hpp`): a garbled reply must not lose a STOP, so the Drive repeats `S0#` in every reply
  until a poll that came after at least two of them reports `moving` `0` (a repeated `S` is harmless: the Link
  stops again). A reply that never arrives makes the Link pause the poll for 30 s, so the STOP expires
  undelivered. Zero and moves queued meanwhile wait for that. A STOP is never delivered late: one pressed while the
  link is stale (no poll for 5 s) is dropped, a pending one expires 2 s after the press, and the first poll after a
  stale gap drops every queued order.
- A Drive firmware without the command never answers it: the Link then pauses the poll for 30 s.

```
:XNF50000,0#  ->  0#
:XNF50000,0#  ->  400#        the LCD turned the Focus knob by 400 half steps
:XNF50120,1#  ->  S0#         the LCD's STOP while it moved
:XNF50160,0#  ->  S0#         stopped, one S so far: once more
:XNF50160,0#  ->  0#          stop confirmed
```

## Commands the Link sends for plate solving (Link only)

No new commands: the Link's plate solver and polar alignment (`firmware/link/src/hw/Solve.cpp`, architecture §6) send
standard ones as the Link's own, through the arbiter, one at a time between client commands:

| Command | Reply the Link expects | Use |
|---|---|---|
| `:GR#`, `:GD#` | `HH:MM:SS#`, `sDD*MM'SS#` | the mount's position, the search hint (JNow) |
| `:SrHH:MM:SS#`, `:SdsDD*MM:SS#`, `:CM#` | `1`, `1`, `NONE#` | Sync to the solved position, each only after the previous reply |
| `:XCA0#` | `r,1,<stepsPerDeg>,...#` | polar alignment: RA microsteps per degree |
| `:GX#`, `:XGT#` | `<state>,<motion>,<raSteps>,<decSteps>,<trkSteps>,...#`, `<float>#` | polar alignment: where the RA axis is (steps + tracked hours), so the turn stays inside the RA limit |
| `:MXr<n>#` | `1` | polar alignment: the RA turn between the two frames |
| `:XU#` | `<state>,...#` | polar alignment: wait for `state` 0 or 1 after the turn |
| `:MAL<arcmin>#` | none (silent) | Correct ALT, once per polar result (positive raises if the ALT motor's direction is set right) |
| `:Q#` | none | the RA turn's halt on a panel Stop, a timeout or a failed step (written at once, outside the idle gate) |

The phone adds `:Gr#`/`:Gd#` (the target, for Solve + GoTo again). A STOP from any client ends a running solve or
polar run.

## LCD: Polar alt row

Settings > Setup shows a read-only **Polar alt** row after Latitude: |latitude| to 0.1° (the polar axis elevation
the mount needs), e.g. `Polar alt     41.0°`. The page shows the same value next to Latitude (it has it from
`:Gt#`); it is not a setting and has no command.
