# Contributing

Issues and pull requests are welcome. Before changing code, read
[CLAUDE.md](https://github.com/birkanozer/oafe/blob/dev/CLAUDE.md) (the rules and traps),
[firmware/esp32/CLAUDE.md](https://github.com/birkanozer/oafe/blob/dev/firmware/esp32/CLAUDE.md) before touching
`firmware/esp32/`, and [firmware/robin/CLAUDE.md](https://github.com/birkanozer/oafe/blob/dev/firmware/robin/CLAUDE.md)
(upstream OAT's guide) before touching `firmware/robin/`. Design and roadmap:
[docs/architecture.md](https://github.com/birkanozer/oafe/blob/dev/docs/architecture.md). Open work:
[BACKLOG.md](https://github.com/birkanozer/oafe/blob/dev/BACKLOG.md).

- Run `bash tools/gate.sh` before sending a change: phone page text check, installer tests, host tests of both
  firmwares, the `robin_e3` and `esp32s3cam` builds and the other controller boards. It runs on Windows and Linux
  (`.venv/Scripts` or `.venv/bin`); the same gate runs on every push and pull request to `dev` (`.github/workflows/ci.yml`).
- Keep changes to upstream OpenAstroTracker files small and guarded (`#if OAFE_STM32`) so merging upstream stays easy.
- Robin and bridge parity: a firmware change to anything the bridge or the phone page also handles (LX200 commands,
  settings, reply shapes, STOP rules) updates the bridge side in the same change.
- Do not copy code from other projects without checking its licence; record what you use in
  [THIRD_PARTY_NOTICES.md](https://github.com/birkanozer/oafe/blob/dev/THIRD_PARTY_NOTICES.md). Never add the
  Tycho-2 catalog or other non-commercial data.
- **Documentation:** this wiki's source is `docs/wiki/` in the repository. A change to the phone page or the LCD updates
  the wiki pages it touches, re-renders the screens and regenerates the field tables (below).

## Flashing while you develop

The bridge's own USB port (`pio run -e esp32s3cam -t upload`, Robin link unplugged: it carries 15 V) and the Robin's
ST-Link (`pio run -e robin_e3 -t upload`, board on its supply) always work. **Custom (unsigned) builds go only this
way**: a custom bridge refuses every WiFi update and the Robin's loader commits only release-signed images. For images
the bridge accepts (release-signed), `tools/ota.py` pushes them over WiFi and triggers the bridge's and the Robin's
updates; `tools/oafe_console.py` does the same over the bridge's USB console ([Advanced Usage](Advanced-Usage)).
Details: [docs/releasing.md](https://github.com/birkanozer/oafe/blob/dev/docs/releasing.md#developer-flashing-usb-st-link-wifi).

## Project layout

| Folder | What |
| --- | --- |
| `firmware/robin/` | OAT firmware fork, STM32 port (PlatformIO, Arduino/STM32duino) |
| `firmware/esp32/` | ESP32-S3 CAM bridge: WiFi, phone page server, camera, solver, guider (PlatformIO, Arduino) |
| `app/` | Phone web page (one file per language in `app/lang/`), built into the bridge firmware |
| `hardware/` | Printed parts: camera module with eyepiece rings, camera arm, focus motor mount |
| `docs/` | Architecture, wiring (the single source for pins), LX200 extensions, configuration, boards, installer |
| `docs/wiki/` | This wiki's pages and images |
| `tools/` | `gate.sh`, `installer.py`, `sign_release.py`, `lcd_render/`, `wiki_shots/`, `wiki_fields.py`, bench pages |
| `pages/` | The one static GitHub Pages page that hands the phone's GPS fix to the bridge page |
| `licenses/` | Full texts of the other licences |
| `backup/` | Factory flash image of the board (git-ignored) |
| `install.ps1`, `install.sh` | The installer's entry points |

## Updating the wiki pictures and tables

```bash
bash tools/lcd_render/render.sh    # LCD screens -> docs/wiki/images/lcd-*.png, and the Field Reference tables
bash tools/wiki_shots/run.sh       # phone page screens -> docs/wiki/images/web-*.png (headless Edge or Chrome)
```

- `tools/lcd_render` runs the real LCD UI code (`firmware/robin/src/core/ui`) on the host with U8g2's ST7920 buffer in
  memory and writes one 4x PNG per screen. It needs the U8g2 library from a robin_e3 build
  (`pio pkg install -e robin_e3` in `firmware/robin/`) and a native `g++`. New screen: add a scene to its `scenes()`.
- `tools/wiki_shots` serves `app/` with a mock bridge (`serve.py`: the `/api` replies and an LX200 WebSocket with the
  firmware's real settings rows) and shoots the jobs in `jobs.py` at 375 px, 2x, in English. New shot: add a job.
- `tools/wiki_fields.py` (run by `render.sh`) rewrites the generated tables in `Field-Reference.md` from
  `app/index.html`, `app/lang/en.js` and the firmware settings table.

The phone page's home-screen icon `app/icon-180.png` is drawn by `firmware/esp32/tools/make_icon.py`.

## Publishing the wiki

The wiki is a separate git repository (`https://github.com/birkanozer/oafe.wiki.git`). Copy `docs/wiki/*` into
its root (the `images/` folder included) and push. Page names are the file names without `.md`; `_Sidebar.md` and
`_Footer.md` show on every page.
