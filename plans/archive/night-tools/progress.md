# Night tools: progress (ledger)

## Task 1: file send profiling (in progress)

Build: `PLATFORMIO_BUILD_FLAGS=-DOAFE_FILES_PROF` (net/Files: one `files prof:` log line per download with read and
send time, chunk count, min/max send; `GET /api/prof/blast?mb=N`; knobs `chunk=KB`, `buf=i|p`, `nodelay=0|1` on
blast and `/api/cam/file`). Bench scripts: `bench/files.sh` (one run), `bench/apjob.sh` (background: joins OAFE-Link,
camera on/off, rejoins home; the access point has no internet). Test file: the 875 KB
`OAFE/NIGHTS/NODATE/SESSIONS/S0005_MORNING_0.1s_x1_n10/stack.jpg` (the `2026-12-06/.../044014_UMA_50s_x4_n20/stack.jpg`
is 6.5 MB).

### 2026-12-07 measurements (PC client, Windows, curl, 40 s cap)

| Net | Camera | nodelay | blast 4 MB | stack.jpg 875 KB | ping avg | read share |
|---|---|---|---|---|---|---|
| home (uptime ~1 h) | on | - | 14 KB/s | 5 KB/s | 37 ms | ~1 % |
| home | on | 1 | 5 KB/s | 3 KB/s | 215 ms | ~1 % |
| AP, fresh reboot | on | - | 45 KB/s | 28-31 KB/s | 22 ms | 6 % |
| AP | on | 1 | 32 KB/s | 24-30 KB/s | 252 ms | 5 % |
| AP | off | - | 35 KB/s | (cut by a Windows roam) | 50 ms | |
| AP | off | 1 | 34 KB/s | 24-27 KB/s | 45 ms | 5 % |

Findings:
- Send-bound everywhere: the SD read is 24-29 ms per 16 KB chunk (PSRAM buffer, ~600 KB/s), 1-6 % of a download.
  A single 16 KB `httpd_resp_send_chunk` takes 55 ms to 19 s (retransmission-timeout-sized stalls).
- The RAM blast (no card) is as slow as the file: the ceiling is the network path, not net/Files.
- TCP_NODELAY on the download socket: no gain (rules out the Nagle + delayed-ACK stall).
- Camera off: no gain.
- lwIP in the prebuilt core: `TCP_SND_BUF` 5744 (4 MSS), `TCP_WND` 5760, no window scaling, `ESP_PER_SOC_TCP_WND` 0,
  WiFi/lwIP buffers may go to PSRAM (`SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y`). At 22 ms RTT 4 MSS allow ~250 KB/s, so the
  window is not what holds it at 30-45 KB/s; loss and retransmissions are.
- The Link degrades with uptime: home ping 54-2300 ms (avg ~900) before a reboot, 5-120 ms after it.
- `cam off` / `cam on` leaves the largest PSRAM block at 3.9-4.2 MB, below the 4.9 MB RAW buffer: sessions refuse
  until a reboot (diagnostic command only; BACKLOG).
- The PC side is not clean: Windows roams off the no-internet AP and scans; security and VPN software adapters
  are installed. A phone client is needed to separate PC from Link.

### 2026-12-07 afternoon: TX power A/B, chip temperature

Own access point, PC on OAFE-Link, Link also joined home (station + AP on channel 11), uptime 2-8 min:

| TX power | blast 4 MB | stack.jpg 875 KB | ping avg |
|---|---|---|---|
| 20 dBm | 2 KB/s (cut) | 8 KB/s, 0.3 KB/s (cut) | 257 ms |
| 8 dBm | 10 KB/s (cut) | 11 KB/s, 7 KB/s (cut) | 223 ms |
| 20 dBm | 8 KB/s (cut) | 14 KB/s, 9 KB/s (cut) | 434 ms |

The PC's rejoin to home failed at the end of that run (left on OAFE-Link, no internet). From here the bench uses
The bench 4G modem, a dedicated network (user, 2026-12-07): the Link joins it (it was first in its saved list after
`wifi join <modem>`, then a reboot), the PC stays on it with internet. The Link is at its modem IP, rssi -28 dBm, channel 1,
access point still up (Auto), fresh boot:

| TX power | blast 4 MB | stack.jpg 875 KB | ping avg | read share |
|---|---|---|---|---|
| 20 dBm | 190 KB/s | 115, 147 KB/s | 8 ms | 20-25 % |
| 8 dBm | 166 KB/s | 106, 117 KB/s | 4 ms | 18-20 % |
| 20 dBm | 166 KB/s | 118, 97 KB/s | 6 ms | 17-20 % |
| 8 dBm | 138 KB/s | 110, 100 KB/s | 5 ms | 17-19 % |

- TX power: no gain from 8 dBm (if anything slower). Stays at 20.
- Chip temperature (`temperatureRead()`): 59.4-62.4 C across every run, from 7 s to 65 min uptime; flat while the
  speed swung 10x. Heat is not the cause.
- The same firmware moves the jpg at 100-147 KB/s over the bench modem against 5-30 KB/s over home WiFi and the PC on the
  access point: the earlier lows were the path (home router, Windows on the access point), not net/Files.
- With a good path the SD read is now 17-25 % of a download (27 ms per 16 KB, serial with the send): overlapping the
  read with the send (double buffer) would bring the file close to the blast ceiling (~140-190 KB/s).
- Knobs rerun on the bench modem (TX 20 dBm, uptime 9 min; blast 2 MB, jpg 875 KB):

  | Knob | blast | jpg | send min/max per chunk |
  |---|---|---|---|
  | default (16 KB, PSRAM) | 226 KB/s | 189 KB/s | 13 / 110 ms |
  | nodelay=1 | 240 | 189 | 27 / 113 |
  | chunk=32 | 235 | 136 | 88 / 260 |
  | chunk=64 | 142 | 160 | 42 / 474 |
  | **chunk=4** | **284** | **214** | **2 / 26** |
  | buf=i (internal) | 241 | 161 | 17 / 144 |

  Sends larger than `TCP_SND_BUF` (5744) stall; 4 KB sends fit it and run smooth. nodelay and internal RAM: no gain.
  The jpg read is 1.5-1.9 s of a 4-4.5 s download (33-45 %), serial with the send.
- Fix direction: read 16 KB (or more) from the card, send it in 4 KB slices, and read the next block while sending
  (double buffer). Expected: the jpg near the blast ceiling, ~280 KB/s, about 3x the 89 KB/s baseline.
- **1b result (af7fdc0, 4 KB slices + read overlap, bench modem):** jpg 875 KB 242-254 KB/s (3.4-3.6 s, 2.7-2.9x the
  89 KB/s baseline), FITS 9.8 MB 246-252 KB/s, blast 277-282 KB/s. Downloaded JPEG intact (874753 B, FFD8..FFD9).
  `slice=16` on the same build: 202-204 KB/s.
  - STOP (`lx.py :Q#`, round trip incl. its reply wait): 3372-3408 ms idle, 3397-3407 ms during a FITS: unchanged.
  - `wsburst 8`: the WS is closed by the burst idle as well as during a download, with slice 4 or 16: pre-existing
    (socket limit), not from 1b. Occasional resets of burst GETs during a download, both slice sizes.
  - Internal heap min 8140 B is reached during boot before any download (TLS update check with internet) and no
    download lowers it; TLS alloc fails 0.
  - Review (Sonnet): low only. Applied: no second buffer while a session runs. To BACKLOG: posted reads wait behind
    back-to-back `sd::job` traffic (bench shows no stall); a card pull mid-download leaks the FILE* (pre-existing).
- **1c result (spike, worktree branch `worktree-agent-aae2f3d11c0d8feae` commit 44590cf, env `esp32s3cam_lwip`:
  `framework = arduino, espidf`, `TCP_SND_BUF`/`TCP_WND` 23360; app + ota_data flashed, its bootloader NOT flashed),
  bench modem, fresh boot:**

  | | blast 2 MB | jpg 875 KB | FITS 9.8 MB |
  |---|---|---|---|
  | slice 4 KB | 678-682 KB/s | 294-306 KB/s | 306-314 KB/s |
  | slice 16 KB | 731-737 KB/s | 392 KB/s | 388-397 KB/s |
  | slice 16, chunk 32 | 801 KB/s | | |

  - The jpg at 392 KB/s is 4.4x the 89 KB/s baseline; the network ceiling rose 2.4-2.9x. Now card-read bound: 55
    reads take 2.1-2.8 s of a 2.2-2.9 s download (the 512 B bounce copies into PSRAM).
  - Downloaded jpg byte-identical to the stock-lwIP one. STOP during a FITS 3366-3419 ms (unchanged). wsburst: same as
    before. Internal heap min 8144 (same as the stock build), PSRAM unchanged, chip 59-60 C.
  - Costs (agent): clean build 11 min vs 2 min, +34 KB image, +456 B static RAM, IDF + ~35 registry components
    (need a committed `dependencies.lock`), `-Werror=all` off for the env, a source-built bootloader that would go
    into first-install images (never booted yet), a stale generated sdkconfig silently overrides edits.
- Above that ceiling only lwIP (TCP_SND_BUF/TCP_WND in a custom core) or the httpd setup can help: standing rule, ask
  the user first.

## State 2026-12-07 ~23:45 (before compaction)

Branch `feature/night-tools` at c346624 (+ docs commits): tasks 1 (instrumentation 7e023c9, slicing/overlap af7fdc0,
d9bdb14, lwIP release build a6516e2 e5fa1da e9f4b9c 20957e4 7000ed9), 2 (names, merge 8b18cb8), 3 (nights at 10:00
local solar, merge 9e86031), 4 (STACKED/RAWS layout, no migration, Format/Use anyway, writes-only block, merge
c346624) all reviewed, merged, gate green. Decisions in root CLAUDE.md (2026-12-07 lines), plan.md, design.md.

Running: task 5 (shots as 1-frame sessions), Opus agent in worktree from c346624; brief
scratchpad `t5-shots-brief.md`. Then: Sonnet review, merge, task 6 (dark runs to DARKS/RUNS, no migration), task 7
(banner), Opus final review, bench pass.

Releases: `v0.21.1-beta.1` then `v0.21.2-beta.1` ... only when the user says when (plan.md "Releases").
Ask before every flash (memory). Worktree agents need `PLATFORMIO_CORE_DIR='<repo>\.pio-core'` (the main checkout's).
`BACKLOG.md` has an uncommitted camera-binning entry from the image-quality session: not ours, leave it.

Bench 23:30, build 9e86031 (tasks 1-3, new source-built bootloader boots fine), bench modem, the Link at its modem IP:
jpg 875 KB 414-434 KB/s (4.6-4.9x the 89 KB/s baseline), FITS 9.8 MB 438 KB/s (22 s), jpg byte-identical, STOP during a
download 3369-3620 ms (unchanged), internal heap min 8152, chip 61-65 C.
Open:
- mDNS: no answer to `oafe.local` (Windows ping and a direct mDNS query) on the bench modem. Modem multicast block or the
  newer mdns 1.15.1 component: test on home WiFi.
- Home WiFi test not done: the Link joins the strongest saved network (bench modem -29 dBm beats home -47), list order
  ignored at boot. Needs the bench modem off ~5 min (user to decide).
- Final bench needs a card in the new layout (the user's card is the 2026-12-06 layout -> Format/Use anyway prompt
  on builds from c346624; old test paths are not listed after Use anyway).
- The image-quality session merges into this one after compaction (user).

## State 2026-12-08 ~02:30

- Task 5 (shots as 1-frame sessions) merged (0d0f336), reviewed (Sonnet, low only, fixed in 9b01e01), gate green.
- Release: v0.21.1-beta.1 tag burnt (leak scan hit chance bytes `Z@N.Ld` in bridge-firmware.bin); exact allow entry
  (`CHANCE_HITS`), test build ok, `v0.21.1-beta.2` tagged on dev and pushed (tasks 1-4); dev merged back here.
- Image-quality work merged into this session: lab build `spike/camera-lab` (worktree agent-aabff79c1e12cbed2,
  7058669/0aa7fc3) flashed on the bench Link; report `<desktop>\OAFE-test-2026-12-07\camera-report.md`, viewer
  `...\viewer\index.html`. Found: exposures > 9 s cut (BACKLOG Bugs), HW bin averages, gain caps at x8, alignment on hot
  pixels. The bench Link runs the lab build (not a release); reflash a normal build before the final bench.
- Next: user decision on 30/40/50 s presets, then the exposure fix task; tasks 6, 7; final review; bench.
