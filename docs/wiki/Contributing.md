# Contributing

Issues and pull requests are welcome. Before changing code, read
[CLAUDE.md](https://github.com/birkanozer/openastrocam/blob/dev/CLAUDE.md) (the rules and traps),
[firmware/iris/CLAUDE.md](https://github.com/birkanozer/openastrocam/blob/dev/firmware/iris/CLAUDE.md) before touching
`firmware/iris/`, and [firmware/motus/CLAUDE.md](https://github.com/birkanozer/openastrocam/blob/dev/firmware/motus/CLAUDE.md)
(upstream OAT's guide) before touching `firmware/motus/`. Design and roadmap:
[docs/architecture.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/architecture.md). Open work:
[BACKLOG.md](https://github.com/birkanozer/openastrocam/blob/dev/BACKLOG.md).

- Run `bash tools/gate.sh` before sending a change: phone page text check, installer tests, host tests of both
  firmwares, the `robin_e3` and `esp32s3cam` builds and the other controller boards. It runs on Windows and Linux
  (`.venv/Scripts` or `.venv/bin`); the same gate runs on every push and pull request to `dev` (`.github/workflows/ci.yml`).
- Keep changes to upstream OpenAstroTracker files small and guarded (`#if OAC_STM32`) so merging upstream stays easy.
- OAC Motus (the mount controller) and OAC Iris (the camera module) parity: a firmware change to anything Iris or the phone page also handles (LX200 commands,
  settings, reply shapes, STOP rules) updates the Iris side in the same change.
- Do not copy code from other projects without checking its licence; record what you use in
  [THIRD_PARTY_NOTICES.md](https://github.com/birkanozer/openastrocam/blob/dev/THIRD_PARTY_NOTICES.md). Never add the
  Tycho-2 catalog or other non-commercial data.
- **Images:** shared stacks live in their own repository, `openastrocam-images` (private until the database opens); the
  compare page makes the files ([Gallery and Share](Compare-Images#gallery-and-share)), a pull request there adds them.
- **Documentation:** this wiki's source is `docs/wiki/` in the repository. A change to the phone page or the LCD updates
  the wiki pages it touches, re-renders the screens and regenerates the field tables (below).

## Flashing while you develop

Iris's own USB port (`pio run -e esp32s3cam -t upload`, Motus link unplugged: it carries 15 V) and Motus's
ST-Link (`pio run -e robin_e3 -t upload`, board on its supply) always work. **Custom (unsigned) builds go only this
way**: a custom Iris refuses every WiFi update and Motus's loader commits only release-signed images. For images
Iris accepts (release-signed), `tools/ota.py` pushes them over WiFi and triggers Iris's and Motus's
updates; `tools/oac_console.py` does the same over Iris's USB console ([Advanced Usage](Advanced-Usage)).
Details: [docs/releasing.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/releasing.md#developer-flashing-usb-st-link-wifi).

## Project layout

| Folder | What |
| --- | --- |
| `firmware/motus/` | OAT firmware fork, STM32 port (PlatformIO, Arduino/STM32duino) |
| `firmware/iris/` | Iris (ESP32-S3 CAM): WiFi, phone page server, camera, solver, guider (PlatformIO, Arduino) |
| `app/` | Phone web page (one file per language in `app/lang/`), built into the Iris firmware |
| `hardware/` | Printed parts: camera module with eyepiece rings, camera arm, focus motor mount |
| `docs/` | Architecture, wiring (the single source for pins), LX200 extensions, configuration, boards, installer |
| `docs/wiki/` | This wiki's pages and images |
| `tools/` | `gate.sh`, `installer.py`, `sign_release.py`, `lcd_render/`, `wiki_shots/`, `wiki_fields.py`, bench pages |
| `pages/` | The static GitHub Pages site: imaging calculator, explainer, image compare |
| `licenses/` | Full texts of the other licences |
| `backup/` | Factory flash image of the board (git-ignored) |
| `install.ps1`, `install.sh` | The installer's entry points |

## Updating the wiki pictures and tables

```bash
bash tools/lcd_render/render.sh    # LCD screens -> docs/wiki/images/lcd-*.png, and the Field Reference tables
bash tools/wiki_shots/run.sh       # phone page screens -> docs/wiki/images/web-*.png (headless Edge or Chrome)
```

- `tools/lcd_render` runs the real LCD UI code (`firmware/motus/src/core/ui`) on the host with U8g2's ST7920 buffer in
  memory and writes one 4x PNG per screen. It needs the U8g2 library from a robin_e3 build
  (`pio pkg install -e robin_e3` in `firmware/motus/`) and a native `g++`. New screen: add a scene to its `scenes()`.
- `tools/wiki_shots` serves `app/` with a mock Iris (`serve.py`: the `/api` replies and an LX200 WebSocket with the
  firmware's real settings rows) and shoots the jobs in `jobs.py` at 375 px, 2x, in English. New shot: add a job.
  A phone shot is the screen as the phone shows it, plus as many further screens as a long page needs (`-2`, `-3`, ...);
  `FOLD_REPORT=<file>` also writes the controls below the first screen.
  `compare_shots.py` makes the synthetic FITS and JPEG files and serves `pages/` for the Compare Images pictures
  (`cmp-*.png`, taken by hand in a browser; `compare_shots.py --phone docs/wiki/images` shoots the phone screens).
- `tools/wiki_fields.py` (run by `render.sh`) rewrites the generated tables in `Field-Reference.md` from
  `app/index.html`, `app/lang/en.js` and the firmware settings table.

The phone page's icon `app/icon-180.png` is drawn by `firmware/iris/tools/make_icon.py`.

## Publishing the wiki

The wiki is a separate git repository (`https://github.com/birkanozer/openastrocam.wiki.git`). Copy `docs/wiki/*` into
its root (the `images/` folder included) and push. Page names are the file names without `.md`; `_Sidebar.md` and
`_Footer.md` show on every page.
