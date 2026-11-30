#pragma once

#include <cstdint>

// One place for the bridge's pins and tunables. Protocol facts (LX200 command length, :XN field limits) stay with the
// code that implements them; everything here can change without touching the logic. Pure C++: the native tests build it.
namespace bridge::cfg
{
// ---- Robin link (docs/wiring.md "ESP32-S3 CAM bridge") ----
// Freenove-style ESP32-S3 WROOM CAM: camera 4-13 and 15-18, SD 38-40, octal PSRAM 35-37, USB 19/20, straps 0/3/45/46.
// GPIO43/44 (UART0) are avoided: the ROM boot log goes out on 43 and would reach the Robin at every boot.
constexpr uint8_t kRobinUartNum = 1;        // ESP32-S3 UART number for the Robin; 1 or 2 (0 carries the boot log)
constexpr int kRobinRxPin       = 41;       // ESP32 RX <- Robin PA2 (USART2 TX); a free GPIO, not a camera/flash pin
constexpr int kRobinTxPin       = 42;       // ESP32 TX -> Robin PA3 (USART2 RX)
constexpr uint32_t kRobinBaud   = 115200;   // must match the Robin's USART2, 8N1

// ---- Focus: stock 28BYJ-48 on the camera module's ULN2003, IN1..IN4 (docs/wiring.md) ----
constexpr bool kFocusOnBridge  = true;    // false: the bridge leaves the motor alone and forwards :F... to the Robin's focus
constexpr int kFocusIn1Pin     = 1;
constexpr int kFocusIn2Pin     = 14;
constexpr int kFocusIn3Pin     = 21;
constexpr int kFocusIn4Pin     = 47;
constexpr bool kFocusInvert    = false;   // true: the motor turns the other way (instead of swapping IN1/IN4 and IN2/IN3)
constexpr float kFocusSpeed    = 800;     // half steps/s at rate 4 (:F4#, :FF#); the 28BYJ-48 at 5 V stalls near 1000/s
constexpr float kFocusAccel    = 1000;    // half steps/s^2, start and stop ramps
constexpr int32_t kFocusMaxSteps = 100000;  // position limit: moves stay within 0..this; 4096 half steps per output turn
constexpr int32_t kFocusStartPos = 50000;   // position on a fresh NVS (as OAT's focuser): room both ways until set zero
constexpr uint32_t kFocusHoldMs  = 500;     // coils stay on this long after a move, then all four pins go low
constexpr uint32_t kXnFocusPollMs = 250;    // :XNF poll (focus position to the Robin, LCD focus moves back)
constexpr uint32_t kXnFocusBackoffMs = 30000;  // this many unanswered :XNF in a row (Robin firmware without it)...
constexpr uint8_t kXnFocusMisses     = 3;      // ...pause the poll kXnFocusBackoffMs

// ---- Camera (hw/Cam; Freenove ESP32-S3 WROOM CAM map, -1 = not wired; pins worked in the spike) ----
// The driver also takes LEDC timer 0 / channel 0 (XCLK) and I2C port 1 (SCCB).
constexpr int kCamXclkPin  = 15;
constexpr int kCamSiodPin  = 4;   // SCCB SDA
constexpr int kCamSiocPin  = 5;   // SCCB SCL
constexpr int kCamD0Pin    = 11;  // Y2
constexpr int kCamD1Pin    = 9;   // Y3
constexpr int kCamD2Pin    = 8;   // Y4
constexpr int kCamD3Pin    = 10;  // Y5
constexpr int kCamD4Pin    = 12;  // Y6
constexpr int kCamD5Pin    = 18;  // Y7
constexpr int kCamD6Pin    = 17;  // Y8
constexpr int kCamD7Pin    = 16;  // Y9
constexpr int kCamVsyncPin = 6;
constexpr int kCamHrefPin  = 7;
constexpr int kCamPclkPin  = 13;
constexpr int kCamPwdnPin  = -1;
constexpr int kCamResetPin = -1;
constexpr uint32_t kCamXclkHz         = 20000000;  // sensor clock, as in the spike; the driver's sensor timings assume 20 MHz
constexpr const char *kCamStreamSize  = "VGA";     // live view frame size at boot, a core/CamApi kCamFramesize name
constexpr int kCamJpegQuality         = 12;        // JPEG quality at boot, 4..63 (lower = better and bigger)
constexpr uint16_t kCamStreamPort     = 81;        // MJPEG live view http://<bridge>:81/stream, one viewer
constexpr uint32_t kCamFrameMs        = 2000;      // a viewer that has not taken a whole frame within this is dropped
constexpr uint32_t kCamRequestMs      = 1000;      // a live view connection must send its request head within this
constexpr uint8_t kCamCaptureDrop     = 3;         // frames dropped after the switch to full size, before the capture frame
constexpr uint32_t kCamIdlePollMs     = 50;        // live view task's poll for a new viewer / request while it streams nothing

// ---- Autofocus (hw/Autofocus, core/Autofocus) ----
constexpr int kAfCrop             = 256;    // square centre crop (pixels of the live view frame) searched for the star
constexpr int32_t kAfBacklash     = 200;    // half steps: each sample and the final move are approached upward from this far below
constexpr int kAfMinSamples       = 5;      // positions per sweep after the clamp to 0..kFocusMaxSteps; fewer or more = 400
constexpr int kAfMaxSamples       = 41;
constexpr uint32_t kAfSettleMs    = 300;    // after a move, before the frame request (vibration)
constexpr uint8_t kAfDropFrames   = 2;      // frames the camera task drops before the one it hands over (may predate the stop)
constexpr uint32_t kAfFrameTimeoutMs = 10000;  // one frame request, drops included

// ---- microSD (SDMMC 1-bit; Freenove layout, unverified on the bench board until a card is fitted) ----
constexpr int kSdCmdPin            = 38;
constexpr int kSdClkPin            = 39;
constexpr int kSdD0Pin             = 40;
constexpr uint32_t kSdProbeMs      = 3000;   // card re-probe period (no card-detect line): insert, removal, swap
constexpr uint32_t kSdAllocUnit    = 32768;  // format cluster size, 512..65536 (power of 2); bigger = smaller FAT, faster format
constexpr int kSdFreqKhz           = 40000;  // SDMMC clock (1-bit): 40 MHz high speed; bench: ~2 MB/s writes vs ~1.5 at 20 MHz
// GET /api/cam/file answers at most this (413 above): the read and the send hold the httpd task, so WebSocket frames
// (STOP) wait behind them. Stack previews are at most 128 KB; full-size DCIM captures are read from the card instead.
constexpr uint32_t kCamFileMaxBytes = 256 * 1024;

// ---- Network ----
constexpr const char *kApSsid        = "OAE-Bridge";  // own access point name; 1..32 chars
constexpr const char *kApPassDefault = "oae12345";    // own access point default password; WPA2: 8..63 printable ASCII
constexpr uint8_t kApChannel         = 1;             // own access point channel, 1..13 (follows the hotspot's while joined)
constexpr uint32_t kStaTimeoutMs     = 20000;         // Own WiFi Auto: the access point starts after this long without the hotspot
constexpr uint8_t kMaxSavedNets      = 5;             // saved phone hotspots; can grow (lowering it empties a longer stored list)
constexpr uint32_t kJoinTimeoutMs    = 10000;         // one saved hotspot's join (association + DHCP) before the next is tried
constexpr uint32_t kScanRetryMs      = 10000;         // gap between hotspot scans while nothing is joined and the access point is down
// Auto-join while the access point is up (On, Auto after its fallback): only while it has no clients and nothing is
// joined; strongest saved network first.
constexpr uint32_t kAutoJoinFirstMs   = 10000;   // first scan this long after the access point comes up or its last client leaves
constexpr uint32_t kAutoJoinScanMs    = 60000;   // gap between the later scans
constexpr int16_t kAutoJoinMinRssi    = -80;     // dBm: a saved network seen weaker than this is not tried
constexpr uint8_t kAutoJoinMaxFails   = 3;       // timed-out joins in a row before a network is backed off
constexpr uint32_t kAutoJoinBackoffMs = 600000;  // a backed-off network is skipped this long after its last failure
constexpr uint32_t kScanChanMs       = 100;           // active scan time per channel: the longest the access point is off its channel
constexpr uint32_t kWifiSettleMs     = 1000;          // longest wait after a drop for the driver's disconnect before the next connect/scan
constexpr uint32_t kWifiRetryMs      = 1000;          // softAP / mDNS retry period after a failure
constexpr uint32_t kWifiApplyDelayMs = 500;           // stored WiFi changes apply this long later, so the HTTP reply goes out first
constexpr const char *kMdnsHost      = "oae";         // http://oae.local; lowercase letters, digits, '-'
constexpr const char *kNvsNamespace  = "oae";         // Preferences namespace; at most 15 chars
constexpr uint16_t kHttpPort         = 80;            // plain HTTP app, API and WebSocket /ws (D1)
constexpr uint16_t kLx200TcpPort     = 4030;          // raw LX200 for Stellarium and other planetarium apps
constexpr uint8_t kMaxWsClients      = 2;             // WebSocket clients; a further one is refused at the upgrade
constexpr uint8_t kMaxTcpClients     = 2;             // TCP :4030 clients; a further one is closed at once
constexpr uint8_t kWsOutbox          = 8;             // replies waiting per WebSocket client for the server task; overflow kicks
constexpr uint32_t kWsPingMs         = 5000;          // a WebSocket PING goes to each client this often
constexpr uint32_t kWsPongTimeoutMs  = 12000;         // no frame (pong or other) this long closes the client and frees its slot
// httpd session pool (page loads + WebSocket clients); LWIP_MAX_SOCKETS is 16: this + 3 httpd-internal + the :4030
// listener, its clients and one being refused + the live view's listener, viewer and one being refused must fit.
// Idle HTTP sessions are purged (LRU) when the pool is full.
constexpr uint16_t kHttpMaxSockets = 6;
// TCP keepalive on httpd and :4030 sockets: a vanished peer (phone gone, no FIN) is closed after about
// idle + interval * count = 11 s, which frees its client slot.
constexpr int kKeepIdleS     = 5;
constexpr int kKeepIntervalS = 2;
constexpr int kKeepCount     = 3;

// ---- Phone updates (POST /api/update) ----
constexpr uint32_t kUpdateQuietMs   = 5000;    // refused (409) and the reboot deferred unless no client command and no motion this long
constexpr uint32_t kUpdateDeadlineMs = 120000;  // whole upload; the HTTP server task (and every WebSocket STOP) waits meanwhile
constexpr uint32_t kUpdateMinRate   = 16384;   // bytes/s on average after the first 10 s, else the upload is dropped

// ---- Arbiter (design section 6) ----
constexpr uint32_t kHoldMs       = 2000;  // target hold from :Sr/:Sd until :MS/:CM (holder's in-flight time not counted)
constexpr uint32_t kReplyCapMs   = 3000;  // known-shape reply given up after this (Robin deaf while decelerating), then drain
constexpr uint32_t kUnknownCapMs = 1000;  // unknown-command reply cap while bytes still trickle
constexpr uint32_t kSilenceMs    = 150;   // silence that ends an unknown reply and a drain
constexpr uint8_t kQueue         = 8;     // real commands queued per client; more are refused in turn
constexpr uint8_t kSlots         = 16;    // per-client ring (refusals and silent commands past kQueue); overflow kicks; <= 255

// ---- :XN status polls to the Robin ----
constexpr uint32_t kXnPollPeriodMs = 1000;   // one M, I, N, G cycle (one command slot every quarter of this)
constexpr uint32_t kXnRefreshMs    = 10000;  // I (IP) and N (SSID) are resent at least this often even when unchanged

// ---- Main loop ----
// Sleep per loop pass so the idle loop yields the CPU. A whole pass must stay under 5 ms: a STOP from a client reaches
// the Robin on the next pass (budget 20 ms, design section 6).
constexpr uint32_t kLoopSleepMs = 1;
}  // namespace bridge::cfg
