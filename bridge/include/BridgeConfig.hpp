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

// ---- Focus ULN2003 IN1..IN4 (reserved for slice focus-esp32, not driven yet) ----
constexpr int kFocusIn1Pin = 1;
constexpr int kFocusIn2Pin = 14;
constexpr int kFocusIn3Pin = 21;
constexpr int kFocusIn4Pin = 47;

// ---- Camera (reserved for slice camera-live; Freenove ESP32-S3 WROOM CAM map, -1 = not wired) ----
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

// ---- microSD (SDMMC 1-bit; Freenove layout, unverified on the bench board until a card is fitted) ----
constexpr int kSdCmdPin            = 38;
constexpr int kSdClkPin            = 39;
constexpr int kSdD0Pin             = 40;
constexpr uint32_t kSdProbeMs      = 3000;   // card re-probe period (no card-detect line): insert, removal, swap
constexpr uint32_t kSdAllocUnit    = 32768;  // format cluster size, 512..65536 (power of 2); bigger = smaller FAT, faster format

// ---- Network ----
constexpr const char *kApSsid        = "OAE-Bridge";  // own access point name; 1..32 chars
constexpr const char *kApPassDefault = "oae12345";    // own access point default password; WPA2: 8..63 printable ASCII
constexpr uint8_t kApChannel         = 1;             // own access point channel, 1..13 (follows the hotspot's while joined)
constexpr uint32_t kStaTimeoutMs     = 20000;         // Own WiFi Auto: the access point starts after this long without the hotspot
constexpr uint8_t kMaxSavedNets      = 5;             // saved phone hotspots, joined in list order; can grow (lowering it empties a longer stored list)
constexpr uint32_t kJoinTimeoutMs    = 10000;         // one saved hotspot's join (association + DHCP) before the next is tried
constexpr uint32_t kScanRetryMs      = 10000;         // gap between hotspot scans while nothing is joined and the access point has no clients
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
// listener, its clients and one being refused must fit. Idle HTTP sessions are purged (LRU) when the pool is full.
constexpr uint16_t kHttpMaxSockets = 7;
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
