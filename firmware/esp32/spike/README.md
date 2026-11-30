# Bridge bench spike (throwaway, never merged)

Answers the checklist in `plans/bridge-webui/plan.md` "Slice 1: spike-bridge". Separate PlatformIO
project; does not touch `firmware/esp32/src`.

## 1. Set before flashing

In `src/main.cpp`, top of file:

| Define | What to do |
| --- | --- |
| `ROBIN_RX_PIN` / `ROBIN_TX_PIN` | **Placeholders (1 / 2). Pick two free GPIOs for your board.** Not camera pins (Freenove: 17/18 are camera data), not 26-37, not 19/20. Cross-wire: ESP32 RX to Robin PA2, ESP32 TX to Robin PA3, common GND. |
| `SPIKE_STA_SSID` / `SPIKE_STA_PASS` | Phone hotspot to join first. Empty = AP only. Falls back to the AP after 20 s. |
| `SPIKE_AP_SSID` / `SPIKE_AP_PASS` | Default `OAE-Bridge` / `oae12345`. |
| `SPIKE_CAPTIVE_RESPONDER` | `1` for the Android "stay connected?" test (DNS catch-all, `/generate_204`, `/hotspot-detect.html`). |
| `SPIKE_CAMERA` | `1` for the MJPEG test (`http://<ip>:81/stream`, fps printed to serial). Pin map is a Freenove ESP32-S3 WROOM CAM placeholder: check your board. |
| `PAGES_ORIGIN` / `PAGES_HOP_URL` | Already `https://birkanozer.github.io` and `/oae-firmware/loc.html`. |

Serial output (flash size, PSRAM size, chip model) is at 115200 baud on the first boot lines.

## 2. Build and flash

From `firmware/esp32/spike` (toolchains are shared from the main checkout's `.pio-core`, see `core_dir`
in `platformio.ini`):

```
../../../.venv/Scripts/pio.exe run -t upload      # Serial on UART0 (board with a UART bridge port)
../../../.venv/Scripts/pio.exe run -e esp32s3cam_cdc -t upload   # Serial on the native USB-C port
../../../.venv/Scripts/pio.exe device monitor
```

Both envs build. The board id, `qio_opi` and 8 MB are guesses carried over from `firmware/esp32/platformio.ini`;
if PSRAM reads 0 or it boot-loops, that is a checklist finding (try `qio_qspi` / another board id).
`ESPAsyncWebServer` is LGPL-3.0 (fine for a throwaway; decide before `bridge-core`).

## 3. What it serves

- `http://192.168.4.1/` or `http://oae.local/` (page with WebSocket send box, `:GR#/:GD#` poll toggle,
  location hop buttons, user agent, `isSecureContext`, URL).
- WebSocket `/ws`: text to the Robin UART; bytes back within 300 ms.
- TCP `:4030`: raw pipe to the UART (Stellarium Mobile, host = bridge IP, port 4030, LX200).
- `:81/stream` MJPEG with `SPIKE_CAMERA 1`.

## 4. Publish the location hop on GitHub Pages

`pages/loc.html` must end up at `https://birkanozer.github.io/oae-firmware/loc.html`. Simplest, a
`gh-pages` branch with only that file (from the repo root):

```
git worktree add --detach ../pages-tmp
cd ../pages-tmp && git checkout --orphan gh-pages && git rm -rf . -q
cp <spike>/bridge/spike/pages/loc.html . && git add loc.html
git commit -m "spike: location hop" && git push origin gh-pages
```

Then repo Settings > Pages > Source: branch `gh-pages`, folder `/ (root)`. Wait ~1 min. Remove the branch
and disable Pages after the test.

## 5. Checklist (fill in: yes/no, browser + OS version, notes)

| Item | iPhone Safari | Android Chrome | Android Firefox | Notes |
| --- | --- | --- | --- | --- |
| Board facts: module name, flash size, PSRAM size, the two UART GPIOs that work with the camera attached | | | | |
| Minimal sketch works: AP `OAE-Bridge`, mDNS `oae`, page + WebSocket to UART and back, TCP :4030 | | | | |
| `http://192.168.4.1` opens with no warning | | | | |
| `http://oae.local` opens with no warning | | | | |
| Same two addresses on the phone's own hotspot (Android hotspot included) | | | | |
| WebSocket `:GVP#` answers | | | | |
| Own AP: stays joined? | | | | |
| Own AP: keeps cellular data? | | | | |
| Own AP: reaches `192.168.4.1`? | | | | |
| If Android drops it: retry with `SPIKE_CAPTIVE_RESPONDER 1`, result | | | | |
| Pages hop, `window.opener.postMessage` (popup button), from a browser tab | | | | |
| Pages hop, redirect with `#loc=` (same-tab button), from a browser tab | | | | |
| Pages hop, both ways, from an iOS home-screen icon | | | | |
| Stellarium Mobile (iOS) GoTo over :4030 while a browser tab polls `:GR#`/`:GD#` via the WebSocket | | | | |
| MJPEG fps at 640x480 over HTTP with the WebSocket busy (`SPIKE_CAMERA 1`; the plan says stock `CameraWebServer`, this sketch's stream is equivalent) | | | | |
