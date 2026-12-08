# Round v0.20 — design

Source: the BACKLOG items logged at the bench session of 2026-12-04. Their decisions are the user's and are the spec;
this file orders the work, records the stall measurements, fixes the cross-version rules and lists the rulings and the
open points. Not this round: "Finder telescope as a camera optic" (waits for the finder's specs).

## 1. Phone STOP bar flicker: what the bench showed (2026-12-04)

Measured from the PC against the Link (0.19.0-beta.1, joined the home WiFi, access point down, mount idle, no
viewer):

- Ping every 0.5 s for 130 s, three runs: median 13-17 ms, but stalls of 0.5-1.9 s and 3-5 % loss come in **bursts
  of ~20 s on an exact 60 s period** (e.g. 20-40 s, 80-100 s, 140-160 s), clean in between.
- Another ESP device on the same network, pinged at the same time: 260 pings, max 80 ms, no loss. The router and the
  air are fine.
- The console `status` reply over USB stays at 50-66 ms through every burst, and internal RAM is flat (66 KB free,
  largest 31 KB). The loop task is not starved: the stall is in the radio / lwIP path.
- The WiFi state stays "joined, access point down" through a whole burst (polled every 3 s); `JoinCycle` does nothing
  while linked. Own WiFi Auto is not the cause.
- Camera at QQVGA (1/16 of VGA's pixels) instead of VGA: the bursts are unchanged. Camera load does not drive them.
  Whether a **stopped** camera (no DMA at all) changes them is still open; there is no runtime switch today.
- Not the cause either: the Robin info poll (300 s once the Drive answers), the dark-frame settle constant.

- **Camera fully off** (A1 diagnostic build, `cam off`, 2026-12-04): bursts unchanged (130 s: same 60 s period, max
  2.3 s, 7 lost; camera on: max 2.4 s, 3 lost). The camera is **ruled out**. It does free ~23 KB internal RAM (66 -> 89
  KB free).
- The PC's ARP entry for the Link goes to Probe near some bursts but not at their start: inconclusive. Power save
  reads `none`, RSSI -44..-46 dBm, channel 11.

So the backlog's main suspect (the always-on camera) is ruled out; the cause sits in the radio/driver path or the
network side for this one client. Next suspects (bench, not this round's code): ESP-IDF WiFi driver statistics, the
router's group-key rekey / broadcast interval, a second ESP32-S3 board on the same network. The fix work in slice A2 is independent of the
cause (it makes the page robust against stalls); slice A1 adds the diagnostics that find the cause.

**Result 2026-12-05: the home network, not the Link.** Bench test 2 ran 150 s at one ping a second on each network.
- The home WiFi (WPA3-Personal only, 802.11ax, channel 11): median 153 ms, about 70 replies over 200 ms, 5 lost.
- An iPhone hotspot: median 49 ms, 9 over 200 ms, none lost.
- The router and another device stayed clean at the same moments, so the router holds packets for this client.

The other device used WiFi power saving, so it was a weak control. The Link never sleeps.

On the Link side, nothing explains it: no timer touches the radio, every core-0 task runs far below the WiFi driver's
priority, and the ARP entry stayed Reachable. No Link code change is needed. A2 keeps the page steady through such
stalls. The router settings left to try and the full table are in the BACKLOG bug item.

## 2. Cross-version rules (Update all installs the Drive first)

A v0.19 Link and page will talk to a v0.20 Drive for a while, and Stellarium talks to it on :4030.

- **No reply shape changes.** `:XCA` keeps its step lists and format (the v0.19 page sends them as `:MX` steps, the
  Link's solver reads `:XCA0`). The angle lists and the move-by-angle get **new** `:X` commands.
- `:XU#` grows only at the end (new fields after `unsaved`); the new page and Link accept a reply without them.
- Standard LX200 replies keep their shapes on refusal: `:CM` still answers its text, `:MT1`/`:hF`/`:hP` their usual
  one-character or empty forms. The refusal reason travels in `:XU#` (a lock field), so the phone can explain it.
  `:MS` already has a text refusal (`1Set home first#` etc.).
- Every new command gets its `ReplyShape` row and its line in `docs/lx200-extensions.md`, in the same slice.

## 3. Rulings made here (defaults; the user may overrule)

1. **Mount-state push.** New push topic `mnt` with the Link's own `:XU#` poll reply plus RA and DEC (the Link adds
   `:GR#`/`:GD#` to its own rotation only while a subscriber exists). Every frame carries the Link's age of the data,
   and the Link sends it **every second even when nothing changed** (a heartbeat), so the page can tell "unchanged"
   from "deaf". The page stops its own `:XU#`/`:GR#`/`:GD#` polling while subscribed (the tap-time `:XU#` stays).
2. **Bar grace.** On socket loss or staleness the bar keeps its last face for 3 s, but only as a STOP-capable face: a
   tap during grace always sends STOP, never a start action. After 3 s the existing rules apply.
3. **`:XNF` at 1 s** while the focus motor is idle and the Drive reports no open LCD focus row; 250 ms otherwise. If
   the `:XNF` reply has no "row open" flag, the Drive appends one (parity, appended at the end).
4. **AZ/ALT limits before home.** The AZ/ALT step counters stay stored across power cycles (they follow the real
   axis unless someone turns the knobs by hand), but the "home set" flag is runtime only. Before Set home the limits
   count from the stored counter's zero (the last home), so a step or hold move still cannot drive into the ends; the
   automatic polar loop, Go home and the hold run's automatic users refuse until that axis has its home set.
   Two new rows `azlim`/`altlim` (degrees from home, default 5, range 1-15), appended ids.
5. **Site since boot.** A "site set since boot" flag on the Drive, set by any client's `:St`/`:Sg` or by the LCD. A
   stored site is offered on the LCD as one click (`SET SITE` after `SET DATE & TIME`: the site editor opens on the
   stored value, a click confirms), so an LCD-only user is not made to retype it.
6. **Start track at power-on** becomes "start tracking as soon as the setup locks clear" when the row is on.
7. **Main menu, six rows:** Track here / Point / Adjust / Set home|Go home / Settings / Status. The list scrolls
   (five visible, four with the STOP bar); Status is last. Every menu state is checked in `test_ui_flows` and the
   renders.
8. **Hold run for AZ/ALT** (`:X` start/stop pair): runs at the AZ/ALT Motors speed scaled by the shared speed bar,
   stops at its limit, ends with `:Q#`, a client disconnect (`Arbiter::drop`) and every guiding stop rule.
9. **Speed bar** Guide / Centre / Find / Max = `:RG`/`:RC`/`:RM`/`:RS` factors. The move-by-angle command takes the
   rate as an argument (it does not depend on the last `:R` sent). AZ/ALT and Focus scale their own speeds by the same
   factors.
10. **Focus mm** from three Link settings (half steps per motor turn 4096, gear 4, drawtube mm per knob turn 20),
    assumed until the user measures; the Link hands steps per mm to the Drive for the LCD's Focus step list.
11. **Southern sites:** the help texts state the northern case and add one line: "At southern sites RA turns the other
    way."
12. **Release:** one beta at the end, `v0.20.0-beta.1`. Tagging, signing and publishing wait for the user's go.

## 4. Open points that need the user

- **A. Flash a diagnostic Link build over COM8?** A custom build has no WiFi updates until the official image is
  flashed back over USB, and `firmware/link/CLAUDE.md` says to unplug the 15 V link cable first. Default: the user
  runs the bench step in `docs/bench-test.md` after A1 lands.
- **B. Own WiFi Auto at boot.** Today's decision (2026-11-30) is Own WiFi On by default. The item asks the Drive to set
  Auto at boot. Options: (1) Auto becomes the row's default (fresh boards and a settings reset; a stored choice stays),
  or (2) the Drive sets Auto at every boot (overrides the user's stored choice). Recommended: (1).

## 5. Binding constraints (into every brief that touches the area)

- Settings rows: append only, retired ids stay reserved, the store block stays readable; defaults change only for
  fresh stores (a stored 50 % hold stays 50 % until the user changes it).
- Drive <-> Link parity in the same slice; every new `:X` command with its `ReplyShape` row and doc line.
- Every new string in all five `app/lang/*.js` and all five LCD `lang/*.hpp` (TextId order); LCD fit tests stay green.
- Wiki pages, LCD renders (`tools/lcd_render/render.sh`) and Field Reference in the same slice as the UI they show;
  phone shots (`tools/wiki_shots/run.sh`) re-shot once at the end (as in v0.19).
- STOP: one tap stops from every page, also with a stale state, a grace face or a lost link; never a start action from
  a stale or grace face.
- Bench checks go into `docs/bench-test.md`; nothing is marked verified without the board.
- Gate per slice: `bash tools/gate.sh`.
