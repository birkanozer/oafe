# m20-mount-check: plan

Estimate 3-4 h elapsed. `design.md` with its amendments is the spec; this file fixes the contracts so the parts can be built at
the same time.

- [x] t01 bench spike (numbers in BACKLOG); its hand part is open
- [ ] t02 Motus: `core/LoadCheck`, Mount port, tracking hold, `:XK`, settings rows, native tests, `docs/lx200-extensions.md`
- [ ] t03 Motus LCD: Load check and Save as baseline, five languages, `lcd_render`, wiki (after t02)
- [ ] t04 Iris: `core/MountCheck`, command rows, the job, the Align step, card log, routes, tests
- [ ] t05 Iris: `core/MountWatch` and the `hw/Guide` feed, tests
- [ ] t06 page: Adjust > Check, graph, Camera hint, five languages, wiki, mock server, tests
- [ ] t07 merge, reviews, gate, bench without hands (repeat, STOP, tracking kept, save a baseline), beta
- [ ] t08 the user's hand test: finger drag, belt a notch each way, balance pose with a weight; then fix the limits or stop

## Contract 1: `:XK` (Motus and Iris)

- `:XKS<1|2|3>#` -> `1#` started, `0#` refused. `:XKB#` -> `1#` saved, `0#` no finished run at home to save.
- `:XKR#` -> 15 comma fields and `#`, always 15, a field without a value is empty:
  `state,seq,why,raF,raR,decF,decR,raV,decV,raBal,decBal,raPos,decPos,raFpd,decFpd`
  - `state` 0 none since boot, 1 RA runs, 2 DEC runs, 3 done, 4 cancelled; `seq` 0-65535, +1 at each end (done or cancelled)
  - `why` `s` STOP, `m` other motion, `t` leg timeout, `l` limit (a leg refused or clamped), `f` driver fault or no reading
  - means in SG counts x10; `pos` 0.1 deg from home, signed; `Fpd` full steps per degree x10
  - verdict: 0 not measured, 1 normal, 2 high, 3 low, 4 near stall, 5 no baseline, 6 profile only (not at home),
    7 no baseline for this supply
  - balance: 0 not in the pose, 1 balanced, 2 heavier in the + direction, 3 heavier in the - direction
- `:XKP<R|D><+|->#` -> `n,slack,<64 hex>#`: `n` reads used, `slack` full steps, 32 bins of `SG/2` (00-FE), `FF` = empty bin.
  Nothing measured: `0,0,` and 64 `F`.
- No TMC UART in the build (`MOUNT_DRIVER_CHECK` 0), or an old Motus: `:XKR#` answers `#`, or nothing at all.
- While it runs `:XU#` state is `3`, as for the driver check.

## Contract 2: `/api/mount/check` (Iris and page)

- `GET` -> `{"motus":true,"state":"idle|run","axis":"ra|dec|","auto":false,"last":RUN|null,"base":{"utc":N,"sg":[4],"blMs":N|null,"prof":[4]}|null,"runs":[RUN...]}`;
  `motus` false: the board cannot do it (hide the page). `runs`: newest first, at most 14, without `prof`.
- `RUN` = `{"utc":N,"kind":"manual|align|lcd","ok":true,"why":"","sg":[raF,raR,decF,decR],"v":[ra,dec],"bal":[ra,dec],"pos":[ra,dec]|null,`
  `"fpd":[ra,dec],"tension":["..","..",],"spots":[[deg..],[deg..]],"slack":[4],"blMs":N|null,"tempC":N|null,"prof":[4 hex]}`.
  `sg` in counts (one decimal), order RA +, RA -, DEC +, DEC -; null where not measured. `v` and `bal` are contract 1's codes.
  `tension`: `none`, `ok`, `tight`, `loose`, `lighter`, `backlash`, `stall`, `belt` (RA low: check the belt).
- `POST {"start":1|2|3}`, `{"base":true}`, `{"auto":true|false}` -> `{"ok":true}` or `{"ok":false,"error":"busy|moving|nocheck|notprime|refused|norun"}`.
  A started run ends with `POST /api/jobs/cancel` or any STOP like the other solve jobs. A push on `ws` when the state changes:
  topic `mchk` with the GET's body without `runs`.
- The guiding watch's flag: `"mountHint":"" | "raPeriod" | "decBacklash"` in `/api/guide` and the `guide` push.
- NVS key `mntbase` (Iris's part of the baseline), `mntauto` (0/1, default 0).
- **One owner of the baseline means (ruling 2026-12-23):** the four Motus rows. `base.sg` in the GET is what Iris last read from them
  (after each finished run, after a save and when they change), so the percent never contradicts Motus's verdict. Iris's own
  record adds the profile, the backlash and the time; `prof`, `blMs` and `utc` are null when its means no longer equal the rows.
- `why` in a RUN is contract 1's letter or, for a run that never started or was lost, `refused`, `moved`, `lcd`, `busy`, `nomount`,
  `stopped`, `lost`. `POST {"start":N,"time":"YYYYMMDDTHHMMSSZ"}`: the time as the other job starts send it. `POST {"base":true}` answers
  `{"ok":true}` when queued; the result shows as `base` in the next GET, or as `"baseErr":"refused"` until the next run or save.
- **The guiding watch has no DEC rule (ruling 2026-12-23):** with drift (polar error) taken out it found a grown backlash in 1 of 20
  simulated nights, before that it gave false hints on healthy mounts. `mountHint` is `""` or `"raPeriod"`. A grown DEC backlash is
  found by the check, from the guider's calibration against the baseline.
- **The tracking catch-up after a check blocks like every GoTo's** (ruling 2026-12-23): in pieces with STOP between them the mount
  read Idle, and Iris took that for a STOP in Align, Go home and Centre. Reverted; a STOP waits up to about 1 s there.
