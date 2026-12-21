# m30 camera-temp: plan

Design: `design.md`. Branch `feature/m30-camera-temp`. Estimate: about 3-4 h elapsed.

| Task | What | Who |
|---|---|---|
| t00 | `CONFIG_CAMERA_CORE1`; ribbon length in `docs/wiring.md` (done, 918560e) | main loop |
| t01 | Trace and fix the Frame loop vs session / dark start ("not ready"), then the Later path (design §2, §3) | opus/high |
| t03 | Temperature log on the Link: sample, ring, card writer task, `/api/temps`, card check knows `LOGS` (design §4) | sonnet/high |
| t04 | Temperatures card on the phone, all languages, wiki (design §4) | sonnet/high |
| t05 | Stack FITS `CCD-TEMP` median, JPEG EXIF Temperature (design §5) | sonnet/high |
| t06 | Camera page UX (design §6), wiki shots of the Camera page | sonnet/high |
| t08 | Only if the boot run says so: live view stops capture with no viewer (design §1) | sonnet/high |
| t07 | Docs pass, gate, final review (opus/high), beta | main loop |

Order: t01 -> t06 (all touch the Camera page: one after another); t03 -> t04; t05. Firmware builds share one
`.pio`: tasks that build firmware run one at a time.

Exit: gate green; the Link is NOT flashed (no OK while the user is away), it stays on the core-1 custom build; host tests for the ring, CSV line, stack median and EXIF tag; bench items in design "Tests" listed
for the next bench session.
