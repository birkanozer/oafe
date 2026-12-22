# Roadmap

Long-range directions that are not scheduled. `BACKLOG.md` holds the work that is; an item moves there (as a
milestone with its own plan) when it is picked.

## Hardware

- **Camera "Iris 2" (user 2026-12-07: kept as a plan, nothing ordered; after the software binning results; moved here from BACKLOG 2026-12-10).**
  - ESP32-P4 with a Sony IMX462 / IMX290 (2.9 µm, ~1-2.7 e- read noise against the OV5640's ~13 e-, 12-bit,
    4.3x the pixel area). Boards: Waveshare ESP32-P4-NANO / P4-WIFI6 (32 MB PSRAM, ESP32-C6 WiFi over SDIO via
    esp_hosted with softAP examples, ~30 Mbps, 2-lane CSI, 15-pin FPC, TF slot). No IMX290/462 driver exists for
    `esp_cam_sensor`: we write one from Sony datasheet facts (Linux `imx290.c` is GPL-2.0-only: never copy it; the
    Apache-2.0 `esp_cam_sensor_imx` (IMX219/708) is a template). Long exposure is the main risk: stock ~7.8 s, HMAX and
    VMAX at their limits ~116 s in principle, Sony guarantees ~1 s; at ~1 e- read noise short frames cost little, so a
    stack of 8 s frames may do. Also: chip revision v1.x vs v3.x binaries (v3 needs IDF 5.5.3+), host and C6
    esp_hosted versions must match (a second signed firmware to ship), board size, power and heat in the camera cap, a
    new afocal lens (M12 ≤5.7 mm fills the width behind a 12.5 mm eyepiece). Estimate ~6-9 weeks to parity. Spike
    purchase (~$70-90): a P4-NANO or P4-WIFI6 kit (check the chip revision; bring up the bundled OV5647 first) and an
    Arducam B0647 (IMX290, 15-pin) or B0423 (IMX462, 22-pin + 22->15 cable), no Pivariety SKUs (bridge chip). Optional:
    a Pi Zero 2 W to measure the IMX462's real long-exposure limit under Linux before writing the P4 driver.
  - Alternative to weigh (not chosen): OAC Iris (the camera module) on a Raspberry Pi Zero 2 W. `src/core` (~19.5k of 38.8k lines, C++17,
    host-tested) ports as is; `hw/` and `net/` are rewritten (libcamera, files, NetworkManager, `/dev/serial0`, a small
    HTTP server); mainline Linux drives the IMX462. Costs: ~30 s boot, SD corruption on power cuts (read-only root),
    a different install and signed-update story, 0.6-2.5 W. Arduino-class boards are too small or carry worse sensors;
    other Linux boards (Luckfox Pico, Milk-V Duo, Radxa Zero 3) have thinner IMX462 support.
