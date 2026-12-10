# Task 3: vendor the patched esp32-camera for every env

No bench. Behaviour must stay exactly as today: nothing calls the new API in this task.

## Goal

The release build compiles a patched copy of esp32-camera 2.2.0 instead of the registry component, so task 4 can use
the frame size override (patch 1), the app's DMA block (patch 3) and the early hand-over (patch 4).

## Source

Branch `spike/camera-lab` (bench only, never merged): the pristine copy is commit `ddf7518`
(`firmware/link/lab/esp32-camera/`, registry commit f5257073e2a41c945eb618570a76063b8e4eed18, Apache-2.0); the patches
are in `eb73db3` (patch 1, 2) and `fec460c` (patch 3, 4); `PATCHES.md` there describes all four. Take the files with
`git show spike/camera-lab:<path>` (or `git checkout spike/camera-lab -- <path>` then move them); do not merge the
branch.

## Exact changes

- New folder **`firmware/link/vendor/esp32-camera/`**: the lab copy at `spike/camera-lab` head, same file list (no
  `idf_component.yml`, `test/`, `examples/`, README, `library.json`, `CHECKSUMS.json`: leaving the manifest out keeps the
  `dependencies.lock` manifest hash unchanged).
- `firmware/link/CMakeLists.txt`: before `include($ENV{IDF_PATH}/tools/cmake/project.cmake)`, unconditionally
  `list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/vendor/esp32-camera")` with a two-line comment (the
  project component named `esp32-camera` overrides the managed `espressif__esp32-camera`; registry entry and lock
  unchanged). The lab's `if(OAFE_CAMLAB)` block does not exist on `dev`; do not add it.
- **Patch 4 gated** (the one change against the lab copy): in `driver/cam_hal.c`, a `static bool s_oafe_early` set in
  `cam_config()` to whether the size override was used for this init (`s_oafe_w && s_oafe_h` and non-JPEG, the branch
  at lab `cam_hal.c:657`), cleared in `cam_deinit()`; the patch 4 condition (lab `cam_hal.c:396`) adds `&& s_oafe_early`.
  So a full-res init (guide loop, Frame loop, solve) keeps the hand-over at the next VSYNC as today.
- `PATCHES.md` in the folder: rewrite its first paragraph for the release (used by every env, how the override works,
  re-apply the 4 patches on a component update) and describe the patch 4 gate.
- `THIRD_PARTY_NOTICES.md:99` (esp32-camera row): version "2.2.0, vendored and patched in
  `firmware/link/vendor/esp32-camera` (`PATCHES.md`)".
- `firmware/link/CLAUDE.md` Layout: one bullet: `vendor/esp32-camera/` the patched esp32-camera 2.2.0 every env builds
  (`PATCHES.md`: frame size override, the app's DMA block, early hand-over of an override frame); a component update
  re-applies the patches.

## Tests

- `bash tools/gate.sh` green (the `esp32s3cam` build compiles the vendored copy; IDF builds every source with
  `-Werror=all`, so the patched code must be warning-free).
- The build log or `firmware/link/.pio/build/esp32s3cam/` shows the component from `vendor/esp32-camera` (e.g. the
  `esp-idf/esp32-camera` object paths or CMake's component list), not `managed_components/espressif__esp32-camera`.
- `git diff dev -- firmware/link/dependencies.lock firmware/link/src/idf_component.yml` is empty.
- `tools/build_release.sh` takes the folder (it is tracked) and the leak scan passes on the image (the gate's
  `leak_scan --repo` covers the sources).

## Done

Gate green, lock unchanged, the release image identical in behaviour (nothing calls `esp_camera_oafe_*` yet). A flash is
not needed for this task; task 4's bench run covers it.

## Do not

Touch `hw/`, `core/` or any caller; change `sdkconfig.defaults`, `platformio.ini` or the registry manifest; reformat the
vendored sources (keep upstream's style so a component update diffs cleanly).
