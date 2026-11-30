# LX200 extensions: UI state, settings table, GoTo safety, level

The Robin's own LX200 commands the phone page uses for the LCD's state, its settings table and the GoTo
checks. This file is the contract: build the page from it, not from the firmware sources. Firmware:
`firmware/src/core/meade/MeadeParserUi.cpp` (parsing), `firmware/src/core/ui/UiProtocol.cpp` (reply bodies),
`firmware/src/core/ui/UiSettings.cpp` (the table). Bridge: `bridge/src/core/ReplyShape.cpp` (reply shapes).

The bridge's own `:XN` commands (WiFi status to the Robin) are in [architecture.md](architecture.md) §6; `:XNF`
(the focus motor on the bridge) is below.

## General rules

- A command is `:` + text + `#`, at most **31 characters** in all (the bridge's framer and the Robin's serial
  buffer). Every command below is far shorter.
- **Every reply ends with exactly one `#`**, and no `#` appears inside it. The bridge's arbiter ends the reply on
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
| 3 | Focus (the bridge's motor with `FOCUS_ON_BRIDGE`, the example config; else the Robin's own) | `:MXf<n>#` (answered by the bridge when it drives the focus) |
| 4 | ALT | `:MXl<n>#` |

`:MX` replies `1` (no `#`) when the move is scheduled, `0` otherwise (architecture §3a).

## `:XU#` — UI state

Read it on connect and poll it (about once a second is plenty; it is cheap). It is built from a fresh snapshot of
the mount, so it already shows a `:CM`, `:SC` or `:MS` sent just before.

Reply: 12 comma-separated fields, then `#`:

```
<state>,<date>,<time>,<synced>,<rebooted>,<low>,<fault>,<axisFaults>,<fitted>,<target>,<tgtRa>,<tgtDec>#
```

| # | Field | Values |
|---|---|---|
| 1 | `state` | `0` Idle, `1` Tracking, `2` Slewing (GoTo), `3` Jogging (manual jog, a step move, AZ/ALT or the Robin's own Focus moving, or the driver check running; the bridge's focus motor never changes `state`), `4` Parking, `5` Homing (the LCD's Go home, `:hF#`, `:hP#`, until the axes stop), `6` Parked, `7` Fault. `4`, `6` and `7` do not occur on the Robin E3 (there is no park: `:hP#` goes home; a fault shows in `fault`, with `state` from the motion); treat them as moving, idle and fault if they ever appear |
| 2 | `date` | `1` the date was set since this boot, else `0` |
| 3 | `time` | `1` the time was set since this boot, else `0` |
| 4 | `synced` | `1` a Sync is in effect (LCD Point SYNC, LCD Sync on target, LX200 `:CM#` or `:SY…#`), else `0` |
| 5 | `rebooted` | `1` the last reset was unplanned (watchdog, software or low-power reset): date and time were lost |
| 6 | `low` | `1` the LCD shows BELOW MIN ALT: tracking with the mount under the minimum altitude (set below it, cleared 1° above it) |
| 7 | `fault` | `0` none, `1` RA driver, `2` DEC driver, `3` another driver (see `axisFaults`), any other value a mount fault |
| 8 | `axisFaults` | 5 characters `0`/`1` in axis-id order (RA, DEC, AZ, Focus, ALT): `1` = that driver failed its UART test at boot; never move that axis |
| 9 | `fitted` | 5 characters `0`/`1` in axis-id order: `1` = the motor is configured on the Robin (RA and DEC always `1`). Focus `1` means the Robin's own focus motor, or with `FOCUS_ON_BRIDGE` the bridge's focuser while the bridge reports it (`:XNF` within 5 s) |
| 10 | `target` | `1` there is a last target, else `0` |
| 11 | `tgtRa` | last target RA in seconds of time, `0`..`86399` (`0` when `target` is `0`) |
| 12 | `tgtDec` | last target Dec in arc-seconds, `-324000`..`324000` (`0` when `target` is `0`) |

The last target is the last of: an LCD Point GO or SYNC, an accepted LX200 `:MS#`, `:CM#` or `:SY…#`. It stays
until reboot.

`synced` drops to `0` on `:SC` (date), `:SL` (time), `:SG` (UTC offset), `:Sg` (longitude), `:SS` (LST), `:SH`
(hour angle), `:SHP#` (set home here), `:XFR#` (factory reset), and on the LCD's matching Setup edits and Set home.
Latitude (`:St`) does **not** clear it (the LCD does the same). Ask "Clears Sync" on the page before sending one of
those while `synced` is `1`; the firmware does not ask.

Examples:

```
:XU#  ->  1,1,1,0,0,0,0,00000,11000,0,0,0#                 tracking, clock set, RA and DEC only, no target
:XU#  ->  2,1,1,1,0,0,0,00000,11110,1,45296,-163800#       slewing to 12:34:56 -45:30:00, synced, AZ and Focus fitted
:XU#  ->  0,0,0,0,1,0,0,00000,11111,0,0,0#                 idle after an unplanned reset: set date and time
:XU#  ->  0,1,1,0,0,0,3,00100,11111,0,0,0#                 idle, the AZ driver failed: fault page on the LCD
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

Reply `<n>#`; rows have ids `0`..`n-1`. Today: `8#`.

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
| `group` | `S` the LCD's Settings list, `N` the LCD's Network page, `L` the LCD's Level page (the phone's Setup level box) |
| `key` | stable lower-case ASCII name: use it in code, not the id or the label |
| `unit` | ASCII unit of an `I` row (`deg`), empty otherwise |
| labels | the row's name on the LCD, English and Turkish |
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
:XCL8#  ->  #
```

| Key | Values |
|---|---|
| `lang` | `0` English, `1` Turkish: the LCD's language (the page may follow it or keep its own) |
| `minalt` | minimum altitude for GoTo and the BELOW MIN ALT warning, degrees, `-10`..`30` |
| `beep` | `0` off, `1` on: the LCD's click ticks only (safety beeps always sound) |
| `supply` | `0` Auto (supply-sense plug picks it), `1` 12 V, `2` 15 V, `3` 20 V, `4` 24 V. Without the sense plug the value follows the applied voltage (`1`..`4`) and Auto cannot be set |
| `ownwifi` | `0` Auto (own access point only when no hotspot is found), `1` On (always, the default), `2` Off (hotspot only); the bridge reads it with `:XNG#` |
| `lvlalt` | MPU-6050 ALT offset, 0.01 deg (`-2000`..`2000`); set by `:XLC` (Calibrate), editable |
| `lvlra` | MPU-6050 RA zero, 0.1 deg (`-1800`..`1800`); set by `:XLC`, editable |
| `lvltol` | Level ALT and Home RA tolerance, 0.01 deg (`5`..`100`, default `10` = 0.10 deg) |

### `:XCG<id>#` — get

Reply `<value>#` (e.g. `-5#`), or `#` for an unknown id.

### `:XCS<id>,<value>#` — set

`<id>` 1 to 3 digits, `<value>` an optional `-` and 1 to 4 digits (the row's units: `:XCS7,20#` is 0.20 deg), nothing
after it. Reply `1#` when applied,
`0#` when refused. A set goes through the LCD's own rules and is stored in the EEPROM like an LCD change.

Refused (`0#`, nothing changes):
- unknown id, malformed command, value outside `min`..`max` (never clamped);
- `supply` while the mount moves (`state` 2..5, or a step move just sent);
- `supply` = `0` (Auto) on a board without the supply-sense plug.

Effects:
- `lang` switches the LCD's texts at once.
- `supply` `1`..`4` applies that voltage (motor current scaling and the slew speed cap) within one main-loop
  pass; a `:XCG3#` sent in the same few milliseconds can still read the old value. `0` (Auto) applies the sensed
  voltage once the reading is stable and nothing moves.
- `ownwifi`: the bridge sees it at its next `:XNG#` poll.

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
Meade's `2…#`, so the bridge's `GotoReply` shape ends on any first byte other than `1`):

| Reply | Meaning |
|---|---|
| `0` (no `#`) | accepted, slewing |
| `1Driver fault#` | a fault is active (`:XU` `fault` ≠ 0 or `state` = 7) |
| `1Set date and time first#` | the clock is not set since boot |
| `1Invalid target#` | impossible input |
| `1Too close to the Sun#` | within 15° of the Sun |
| `1Below minimum altitude#` | below the minimum altitude setting |

The bridge may also answer `:MS#` itself with `1Queue full#`, `1Stopped#` or `1Target expired#` (arbiter, see
`bridge/src/core/Arbiter.cpp`). Match the exact strings to show your own text (EN/TR).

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
<sensor>,<alt>,<ra>,<temp>,<run>,<result>#
```

| Field | Values |
|---|---|
| `sensor` | `0` no sensor (looked for again every 5 s), `1` reading, `2` no usable reading (just started, implausible magnitude, or the polar axis above 80 deg) |
| `alt` | calibrated polar-axis elevation, degrees, two decimals (`0.00` unless `sensor` is `1`) |
| `ra` | RA angle from the calibrated home, `-180.00`..`180.00` (`0.00` unless `sensor` is `1`) |
| `temp` | sensor temperature, whole deg C (`0` without a sensor) |
| `run` | `0` none, `1` Home RA, `2` Level ALT, `3` Home RA then Level ALT |
| `result` | the last run or calibration: `0` none since boot, `1` running, `2` done, `3` stopped (STOP, or something else moved the mount), `4` no sensor or no fresh reading, `5` timeout (16 moves, a move or a reading too long), `6` the sensor did not follow the move (stalled, scale far off), `7` refused: not idle or a driver fault, `8` refused: RA more than 5 deg from home (Home RA first), `9` out of range (target outside 5..80 deg, ALT more than 15 deg or RA more than 120 deg to go, calibration offsets too big), `10` refused: never calibrated (no `:XLC` or LCD Calibrate stored; editing `lvlalt`/`lvlra` by hand does not count) |

While a run goes `:XU` `state` is `5` (Homing), also between its moves.

### `:XLH#`, `:XLA#`, `:XLR#` — runs

`:XLH#` Home RA (RA turns until the sensor reads 0, then RA home is set there, as the LCD's Set RA home; tracking stays
off), `:XLA#` Level ALT (ALT moves until the polar-axis elevation equals |latitude| within `lvltol`; needs RA within 5
deg of home), `:XLR#` both, RA first (the startup sequence). Reply `1#` started, `0#` refused (the reason is in `:XLGS`
`result`). Only from idle (`:XU` `state` 0: not tracking) with no driver fault and a reading. Any STOP (`:Q#`, `:Qa#`,
`:Qe#`, `:Qw#`, `:Qn#`, `:Qs#`, the LCD, the page) ends a run and halts the RA or ALT move it was on; motion commands for
the axes during a run end it too, and manual speeds (`:XSX`/`:XSY`) are ignored meanwhile. Refused until a calibration
(`:XLC` or the LCD's Calibrate) is stored: a calibration flag kept with the settings, not the offsets themselves. The
bridge treats the three as motion.

### `:XLC<alt>#` — calibrate

RA at the OAE home mark (counterweight down), `<alt>` the polar-axis elevation measured another way, degrees: 1 or 2
digits, optionally `.` and 1 or 2 digits (`:XLC41.25#`), 5..80. Stores `lvlalt` and `lvlra` (EEPROM, like an LCD
change) so the reading shows `<alt>` and RA 0, and marks the level calibrated (unlocks the runs). Reply `1#` done, `0#` malformed or refused (no reading, not idle, offsets
beyond the rows' range; the reason is in `:XLGS` `result`). Calibrate near the site latitude, and once more after the
first Level ALT.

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

## `:XNF<pos>,<moving>#` — the focus motor on the bridge (bridge only)

The camera module's focus motor is driven by the bridge (`bridge/src/hw/Focus.cpp`), which answers every `:F...`
command and `:MXf<n>#` itself; the page uses `GET/POST /api/focus` (architecture §6). The bridge sends this command
to the Robin about every 250 ms, between client commands; clients are refused it like every `:XN`.

- `pos`: the bridge's focus position in half steps, `-99999999..99999999` (in practice `0..kFocusMaxSteps`);
  `moving`: `1` while it moves or an autofocus run is live, else `0`. Checked strictly (digits, one `-`, the `,`, nothing after).
- With `FOCUS_ON_BRIDGE` (Robin E3 example config) the LCD's Adjust page shows this position and state on its Focus
  axis (hidden after 5 s without the command) and queues its Focus moves, STOP and Set Focus home for the bridge.
  `moving` is `1` for the whole autofocus run, gaps between samples included. It does not change `:XU` `state`: an LCD click then stops only the focus (and ends the autofocus run); a mount STOP stops it too.
- Reply: the orders queued since the last poll, `[S][Z]<n>#`: `S` stop first, then `Z` set zero, then move by `n`
  half steps (`n` may be `0`). Moves add up; a STOP drops the moves queued before it. Examples: `0#` nothing,
  `-120#`, `S0#`, `Z40#`. At most `Z-99999999#`. Without `FOCUS_ON_BRIDGE`: `0#`. Malformed: `#` alone (nothing
  taken). The Robin sends `S` only as `S0#`; the bridge still accepts the full form.
- STOP delivery (`core/FocusLink.hpp`): a garbled reply must not lose a STOP, so the Robin repeats `S0#` in every reply
  until a poll that came after at least two of them reports `moving` `0` (a repeated `S` is harmless: the bridge
  stops again). A reply that never arrives makes the bridge pause the poll for 30 s, so the STOP expires
  undelivered. Zero and moves queued meanwhile wait for that. A STOP is never delivered late: one pressed while the
  link is stale (no poll for 5 s) is dropped, a pending one expires 2 s after the press, and the first poll after a
  stale gap drops every queued order.
- A Robin firmware without the command never answers it: the bridge then pauses the poll for 30 s.

```
:XNF50000,0#  ->  0#
:XNF50000,0#  ->  400#        the LCD turned the Focus knob by 400 half steps
:XNF50120,1#  ->  S0#         the LCD's STOP while it moved
:XNF50160,0#  ->  S0#         stopped, one S so far: once more
:XNF50160,0#  ->  0#          stop confirmed
```

## LCD: Polar alt row

Settings > Setup shows a read-only **Polar alt** row after Latitude: |latitude| to 0.1° (the polar axis elevation
the mount needs), e.g. `Polar alt     41.0°`. The page shows the same value next to Latitude (it has it from
`:Gt#`); it is not a setting and has no command.
