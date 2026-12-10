# esp32-camera 2.2.0, patched copy every env builds

A copy of the registry component `espressif/esp32-camera` 2.2.0 (commit f5257073e2a41c945eb618570a76063b8e4eed18,
Apache-2.0, `LICENSE` here), built by every env instead of the registry one: `../../CMakeLists.txt` adds this folder to
`EXTRA_COMPONENT_DIRS`, and the component manager lets a project extra component named `esp32-camera` override the
managed `espressif__esp32-camera`. `src/idf_component.yml` and `dependencies.lock` are unchanged (the manifest
`idf_component.yml` is left out of this copy on purpose, so the lock's manifest hash does not change). Left out too:
`test/`, `examples/`, README, `library.json`, `CHECKSUMS.json`.

The frame size override works like this: the app calls `esp_camera_oafe_frame_size(w, h, keep_short)` before
`esp_camera_init`; that one init sizes a non-JPEG frame as w x h; every other init (JPEG, or no call) behaves as
upstream. On a component update, copy the new sources here and re-apply the 4 patches below.

## The patch (re-apply on a component update)

1. `driver/cam_hal.c`, `driver/include/esp_camera.h`: `esp_camera_oafe_frame_size(w, h, keep_short)`. With w, h
   non-zero, the next `cam_config()` (inside `esp_camera_init`) sizes a non-JPEG frame as w x h instead of
   `resolution[frame_size]`; `keep_short` hands over a non-JPEG frame shorter than that (`fb->len` = the bytes that
   came, in whole DMA blocks) instead of dropping it (`FB-SIZE`). Both are off until the app calls it, so every existing
   framesize behaves as before. Used for the binned and subsampled 1280x960 frames (the registry driver has no
   1280x960 entry and drops any non-JPEG frame whose byte count differs from the framesize's).

2. `CMakeLists.txt`: `espressif__esp_jpeg` added to `REQUIRES` (the left-out manifest declared it a public
   dependency; `img_converters.h` includes `jpeg_decoder.h`).

3. `driver/cam_hal.c`, `driver/include/esp_camera.h`: `esp_camera_oafe_dma_buffer(buf, size)`. The app hands over one
   internal DMA block (the lab: at boot, 32 KB, for life); `cam_dma_config` uses it as `dma_buffer` whenever the
   init's DMA buffer fits (RAW 2560: 30720, live view JPEG: 16384) instead of `heap_caps_malloc`, and `cam_deinit` never
   frees it. So a RAW init after an aged heap (a USB drive remount, a TLS session) no longer needs a ~30 KB hole. A
   block too small for the init logs `OAFE: DMA buffer <n> > app block <n>, malloc` (ESP_LOGE) before the malloc. The
   release hands its RAW DMA reserve over before each RAW init and NULL after its deinit (`hw/Mem` `reserveCamera`), and
   to a live view init that finds no DMA block of its own until that live view's deinit (`reserveLive`).

4. `driver/cam_hal.c` `cam_task`: a non-JPEG frame (no PSRAM DMA mode) is handed over at the DMA EOF that completes it
   (`len == fb_size`), not at the next VSYNC; the task goes IDLE and the next VSYNC starts the next frame when a buffer
   is free. The RAW timing stretches VTS, so the readout (~0.5-0.8 s) is at the start of the frame period and the rest
   is blanking: with one 4.9 MB buffer the app saves and returns it before the next VSYNC instead of losing every other
   frame. Short frames (`keep_short`) still go at the VSYNC. `fb->timestamp` stays the frame's start (its VSYNC).
   Gated: `s_oafe_early`, set in `cam_config()` when this init used the size override (w and h set, non-JPEG),
   cleared in `cam_deinit()`, which also clears the size override itself (so every init asks for it again; the DMA
   block of patch 3 stays). Any other init (full-resolution guide, Frame and solve loops) keeps the hand-over at the
   next VSYNC as upstream.

Whitespace: `sensors/bf3005.c` and `sensors/private_include/bf3005*.h` are LF here (upstream has CRLF; the repo's
`.gitattributes` has `eol=lf`), so a component update diffs whitespace on them.
