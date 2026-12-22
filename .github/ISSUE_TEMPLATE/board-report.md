---
name: Board report
about: Propose a board, or report a bench test of one (docs/boards.md, "How a board gets on the list and moves up")
title: "Board report: <board name and revision>"
labels: board
---

<!-- One issue per board. The maintainer changes a board's status from the evidence here (docs/boards.md). -->

## Board

- Name and revision:
- Vendor and link (pinout / schematic):
- MCU (exact part, e.g. STM32F103RCT6):
- Role: controller (Motus) / Iris + camera
- Status asked for: Planned / Under testing / Fully supported

## Why it qualifies (new boards)

<!-- docs/porting-a-board.md step A1 (controller) or Part B step 1 (Iris): drivers on UART, a free UART for
Iris, LCD header, flash and RAM, bootloader. -->

## Firmware tested

- Official release (tag) or custom build (commit):
- Config changes from the committed example (`Configuration_local_<board>.hpp` lines; leave out WiFi names, passwords
  and anything personal):
- How it was flashed (ST-Link at which address / SD card):

## Bench test (docs/porting-a-board.md A8)

Mark each step and add a note where it failed or needed a change.

- [ ] 1. Factory flash saved; image flashed
- [ ] 2. USB serial answers `:GVP#`
- [ ] 3. LCD draws; knob both ways; click and beeper
- [ ] 4. Every enabled driver answers (Settings > Drivers); a changed setting survives a power cycle
- [ ] 5. Iris connection: mount status on the phone page
- [ ] 6. Each axis jogs both ways from the LCD and the phone, right direction
- [ ] 7. STOP from the LCD, the phone and `:Q#` halts every axis at once
- [ ] 8. Tracking rate right; a GoTo arrives; software limits stop RA and DEC
- [ ] 9. Drivers cool after 30 minutes at run current

## Under the sky (for Fully supported)

- [ ] Tracking holds (how long, which optics)
- [ ] GoTo to a star lands in the field
- [ ] STOP from the phone and the LCD during a slew

## Logs and photos

<!-- Boot log, the failing command and its reply, photos of the wiring. Check them for personal data first. -->
