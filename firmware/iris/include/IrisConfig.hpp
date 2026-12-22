#pragma once

#include "OacReleaseKey.hpp"
#include <cstdint>
#include <cstddef>

// User options first (it reads Configuration_iris_local.hpp first of all), so a pin set there wins over the board file.
#include "Configuration_iris.hpp"  // user options (WiFi defaults, features, focus, release repo): one #define each
#include "IrisBoard.hpp"           // board pins: include/boards/<board>.hpp, picked by OAC_IRIS_BOARD

// One place for Iris's pins and tunables. Pins come from the board file, user options from
// Configuration_iris.hpp (docs/configuration.md); the constants below keep their names for the code. Protocol facts
// (LX200 command length, :XN field limits) stay with the code that implements them; everything here can change without
// touching the logic. Pure C++: the native tests build it.
namespace iris::cfg
{
// ---- Motus UART link (docs/wiring.md "OAC Iris") ----
// Pins: the board file (boards/esp32s3_cam.hpp: GPIO43/44 avoided, they carry the ROM boot log).
constexpr uint8_t kMotusUartNum = OAC_MOTUS_UART_NUM;  // ESP32-S3 UART number for Motus; 1 or 2 (0 carries the boot log)
constexpr int kMotusRxPin       = OAC_MOTUS_RX_PIN;    // ESP32 RX <- Motus USART2 TX
constexpr int kMotusTxPin       = OAC_MOTUS_TX_PIN;    // ESP32 TX -> Motus USART2 RX
constexpr uint32_t kMotusBaud   = OAC_MOTUS_BAUD;      // must match Motus's USART2, 8N1

// ---- Camera temperature sensor (hw/CamTemp), -1 = none ----
constexpr int kCamTempPin = OAC_CAM_TEMP_PIN;

// ---- Focus: stock 28BYJ-48 on the camera module's ULN2003, IN1..IN4 (docs/wiring.md) ----
constexpr bool kFocusOnIris    = OAC_FOCUS_ON_IRIS != 0;  // false: Iris forwards :F... to Motus's focus
constexpr int kFocusIn1Pin     = OAC_FOCUS_IN1_PIN;
constexpr int kFocusIn2Pin     = OAC_FOCUS_IN2_PIN;
constexpr int kFocusIn3Pin     = OAC_FOCUS_IN3_PIN;
constexpr int kFocusIn4Pin     = OAC_FOCUS_IN4_PIN;
constexpr bool kFocusInvert    = OAC_FOCUS_INVERT != 0;  // true: the motor turns the other way
constexpr float kFocusSpeed    = OAC_FOCUS_SPEED;        // half steps/s at rate 4 (:F4#, :FF#)
constexpr float kFocusAccel    = OAC_FOCUS_ACCEL;        // half steps/s^2, start and stop ramps
constexpr int32_t kFocusMaxSteps = OAC_FOCUS_MAX_STEPS;  // position limit: moves stay within 0..this
constexpr int32_t kFocusStartPos = 50000;   // position on a fresh NVS (as OAT's focuser): room both ways until set zero
constexpr uint32_t kFocusHoldMs  = 500;     // coils stay on this long after a move, then all four pins go low
constexpr int32_t kFocusBacklashMax = 2000;  // focus backlash setting range 0..this half steps (0 = off, the default)
// :XNF poll (focus position to Motus, LCD focus moves back): kXnFocusPollMs while the motor moves, an autofocus run
// is live or for kXnFocusBusyMs after a reply that carried an order (S, Z, a move); kXnFocusIdleMs otherwise.
constexpr uint32_t kXnFocusPollMs = 250;
constexpr uint32_t kXnFocusIdleMs = 1000;
constexpr uint32_t kXnFocusBusyMs = 10000;
constexpr uint32_t kXnFocusBackoffMs = 30000;  // this many unanswered :XNF in a row (Motus firmware without it)...
constexpr uint8_t kXnFocusMisses     = 3;      // ...pause the poll kXnFocusBackoffMs

// ---- Camera (hw/Cam; pins from the board file, -1 = not wired) ----
// The driver also takes LEDC timer 0 / channel 0 (XCLK) and I2C port 1 (SCCB).
constexpr int kCamXclkPin = OAC_CAM_XCLK_PIN;
constexpr int kCamSiodPin = OAC_CAM_SIOD_PIN;
constexpr int kCamSiocPin = OAC_CAM_SIOC_PIN;
constexpr int kCamD0Pin = OAC_CAM_D0_PIN;
constexpr int kCamD1Pin = OAC_CAM_D1_PIN;
constexpr int kCamD2Pin = OAC_CAM_D2_PIN;
constexpr int kCamD3Pin = OAC_CAM_D3_PIN;
constexpr int kCamD4Pin = OAC_CAM_D4_PIN;
constexpr int kCamD5Pin = OAC_CAM_D5_PIN;
constexpr int kCamD6Pin = OAC_CAM_D6_PIN;
constexpr int kCamD7Pin = OAC_CAM_D7_PIN;
constexpr int kCamVsyncPin = OAC_CAM_VSYNC_PIN;
constexpr int kCamHrefPin = OAC_CAM_HREF_PIN;
constexpr int kCamPclkPin = OAC_CAM_PCLK_PIN;
constexpr int kCamPwdnPin = OAC_CAM_PWDN_PIN;
constexpr int kCamResetPin = OAC_CAM_RESET_PIN;
constexpr uint32_t kCamXclkHz         = 20000000;  // sensor clock, as in the spike; the driver's sensor timings assume 20 MHz
constexpr const char *kCamStreamSize  = "VGA";     // live view frame size at boot, a core/CamApi kCamFramesize name
constexpr int kCamJpegQuality         = 12;        // JPEG quality at boot, 4..63 (lower = better and bigger)
constexpr uint32_t kCamFrameMs        = 2000;      // a viewer that has not taken a whole frame within this is dropped
constexpr uint32_t kCamIdlePollMs     = 50;        // live view task's poll for a new viewer / request while it streams nothing
constexpr uint32_t kCamLiveClaimMs    = 15000;     // a live view request refused while a RAW run held the camera claims it
                                                   // this long: the finder's automatic guide loop steps aside (cam::liveHeld)

// ---- Autofocus (hw/Autofocus, core/Autofocus) ----
constexpr int kAfCrop             = 256;    // square centre crop (pixels of the live view frame) searched for the star
constexpr int32_t kAfBacklash     = 200;    // half steps: each sample and the final move are approached upward from this far below
constexpr int kAfMinSamples       = 5;      // positions per sweep after the clamp to 0..kFocusMaxSteps; fewer or more = 400
constexpr int kAfMaxSamples       = 41;
constexpr uint32_t kAfSettleMs    = 300;    // after a move, before the frame request (vibration)
constexpr uint8_t kAfDropFrames   = 2;      // frames the camera task drops before the one it hands over (may predate the stop)
constexpr uint32_t kAfFrameTimeoutMs = 10000;  // one frame request, drops included
// Auto sweep (POST without "range" or "step", core/Autofocus afAutoFill): the step two critical focus zones at the
// telescope's focal ratio (4.88 x 0.55 um x N^2 each), kAfAutoSamples positions; without optics the fixed values.
constexpr int kAfAutoSamples     = 15;
constexpr int32_t kAfAutoMinStep = 4;
constexpr int32_t kAfAutoRange   = 2000;  // no telescope or focus scale: the old page defaults
constexpr int32_t kAfAutoStep    = 200;

// ---- Autoguiding (hw/Guide, core/Guide) ----
// Guide rate: the firmware's defaults (Configuration_adv.hpp RA_PULSE_MULTIPLIER 1.5, DEC_PULSE_MULTIPLIER 0.5) run RA
// at 1.5x / 0.5x sidereal and DEC at 0.5x sidereal during a pulse: +-0.5x sidereal on both axes, about 7.5"/s.
// The guide graph and RMS convert px to arcsec with the optics' pixel scale (hw/Optics); the DEC calibration and this
// give a second measure ("calScale" in GET /api/guide); change it with the firmware's multiplier.
constexpr float kGuideDecRate      = 0.5f;    // DEC guide speed, fraction of sidereal
constexpr float kGuideAggrRa       = 0.7f;    // defaults of the phone's settings (stored in NVS with the calibration)
constexpr float kGuideAggrDec      = 0.7f;
constexpr float kGuideMinPx        = 0.5f;    // deadband per axis, full-resolution pixels
constexpr int kGuideMaxMs          = 2000;    // longest correction pulse (the LX200 field takes 9999 at most)
constexpr int kGuideMinPulseMs     = 20;      // shorter corrections are not sent (Motus's loop sets the timing)
constexpr float kGuideHysteresis   = 0.1f;    // RA: share of the previous error blended into each correction
constexpr double kGuideDecCompMaxDeg = 60;    // RA rates follow cos(DEC) up to this |DEC| (as PHD2), held there beyond
constexpr double kGuideRotateDeg   = 10;      // a plate solve that shows the camera turned this far: "recalibrate"
constexpr int kGuideCalMs          = 5000;    // calibration pulse per step (about 27 px at 1.4"/px on the equator)
constexpr int kGuideCalSouthMs     = 9999;    // the first South, longer: it measures DEC backlash up to ~2x kGuideCalMs (:Mg max)
constexpr float kGuideCalMinPx     = 6;       // calibration fails when an axis moved less than this per step
constexpr uint8_t kGuideMaxFails   = 5;       // frames in a row without the star before guiding stops ("lost")
constexpr float kGuideJumpPx       = 8;       // a match of fewer than 3 stars counts only this close to the last offset
// Re-centring after a polar nudge (core/Guide): a match of fewer than 3 stars counts only within this many px plus this
// share of the move the calibration predicts for the pulses sent since the last counted frame; it ends "lost" when the
// star is not back near the reference within kGuideRecentreFrames frames.
constexpr float kGuideRecentreTolPx    = 3;
constexpr float kGuideRecentreTolShare = 0.3f;
constexpr int kGuideRecentreFrames     = 30;
constexpr float kGuideMaxPx        = 200;     // an offset beyond this is a false match
constexpr float kGuideMaxOverlap   = 0.25f;   // a frame counts while guiding when a pulse covered at most this share of it
constexpr uint32_t kGuideSettleMs  = 300;     // added to every pulse's end before frames count (Motus loop, gear)
// Dithering between session frames (v0.22, the session's "dither" option, off by default): after every
// kGuideDitherEvery-th frame the guider's setpoint moves to the next point of a Halton pattern within +-kGuideDitherPx
// sensor px of the run's origin (a binned file pixel is 2: +-6 there, well inside the stack's 56-row dark drift room),
// carried by that frame's own pulse; the session drops the frame exposed meanwhile and waits for the pulse plus
// kGuideDitherSettleMs (kGuideDitherWaitMs at most).
constexpr float kGuideDitherPx          = 12;
constexpr int kGuideDitherEvery         = 3;
constexpr uint32_t kGuideDitherSettleMs = 2000;
constexpr uint32_t kGuideDitherWaitMs   = 30000;
constexpr uint8_t kGuideHistory    = 60;      // graph points kept (GET /api/guide), also the RMS window
constexpr double kGuideLoopExp     = 2.0;     // standalone loop exposure (s) and gain when the POST names none
constexpr int kGuideLoopGain       = 8;
constexpr double kGuideExpMin      = 0.1;     // standalone loop exposure range, s
constexpr double kGuideExpMax      = 10;
// Automatic guiding (core/Guide GuideAuto): after a move it resumes once the mount tracks and this long has passed
// (the settle time, a user setting in seconds). Default 5 s: kPolarSettleMs (2 s) is the vibration allowance after a
// slew, but a GoTo shows in :XU# one poll late (kXuPollMs, main.cpp), which is why kUpdateQuietMs calls the mount quiet
// only after 5 s; 5 s covers both. At least 2 s (one poll late plus a reply), at most 2 min.
constexpr uint8_t kGuideAutoSettleS    = 5;
constexpr uint8_t kGuideAutoSettleMinS = 2;
constexpr uint8_t kGuideAutoSettleMaxS = 120;
constexpr uint32_t kGuideAutoTickMs    = 200;    // the guide task looks at the automatic guiding at least this often
// Polar correction from the guide log's DEC drift (opt-in "polarFix", core/Guide drift*): a fit over each window, a
// nudge of ALT/AZ between frames when the drift says the axis is off by at least kGuideDriftMinArcmin (and the slope
// stands kGuideDriftSigmas standard errors clear of zero), each nudge at most kGuideNudgeMaxArcmin, all nudges of one
// Iris boot (a night) at most kGuideNudgeNightArcmin. Host-tested only, not bench-verified.
constexpr uint32_t kGuideDriftWindowMs   = 300000;  // one fit per 5 min of guiding
constexpr int kGuideDriftMinSamples      = 20;      // counted frames in a window before it is fitted
constexpr double kGuideDriftMinArcmin    = 1.0;
constexpr double kGuideDriftSigmas       = 3.0;
constexpr double kGuideNudgeMaxArcmin    = 2.0;
constexpr double kGuideNudgeNightArcmin  = 20.0;
constexpr uint32_t kGuideNudgeHoldMs     = 150000;  // the camera waits at most this for a nudge (move + settle)
// ---- Optics (hw/Optics, core/Optics): the phone's telescope, eyepiece, Barlow and camera settings ----
// The OV5640 module lens opening (entrance pupil), mm: about 1.5 mm (a ~3.6 mm lens near f/2.4). An exit pupil larger
// than this loses light (the lens stops the telescope down) and vignettes when the lens is off the eye point.
constexpr double kOpticsLensOpeningMm = 1.5;

// ---- Plate solving and polar alignment (hw/Solve, core/Solve) ----
// The first search window comes from the optics (hw/Optics: their pixel scale +-15 %, or the last good solve's +-8 %
// while the optics are the same); this fixed range is the fallback search, stretched to hold that window.
constexpr const char *kSolveCatalogPath = "/sd/OAC/CATALOG/stars.bin";  // firmware/iris/tools/make_catalog.py writes it
constexpr double kSolveScaleMin   = 0.7;    // arcsec/px searched after the optics window
constexpr double kSolveScaleMax   = 3.0;
constexpr double kSolveRadiusDeg  = 5;      // default search radius around the mount's position (POST "radius")
constexpr double kSolveMaskPx     = 1100;   // stars farther than this from the frame centre are ignored (vignetting)
constexpr int kSolveMinMatch      = 6;      // stars matched at the final tolerance before a solve is accepted
constexpr double kSolveDensity    = 100;    // catalog stars loaded per square degree at most (brightest first)
constexpr int kSolveMaxCatStars   = 40000;  // catalog stars in memory at most (16 bytes each, PSRAM)
constexpr uint32_t kPolarMoveMs   = 120000; // polar alignment: the RA turn must end within this
constexpr uint32_t kPolarSettleMs = 2000;   // after the RA turn, before the second exposure (vibration)
constexpr float kRaPhysicalLimitH = OAC_RA_PHYSICAL_LIMIT_H;  // the firmware's RA_PHYSICAL_LIMIT: the RA axis stops this far from home
constexpr float kPolarLimitGuardH = 0.5f;  // the polar RA turn ends at least this far inside it (else the other way)
constexpr double kSolveSyncMoveArcmin = 5;   // Sync refuses ("moved") when the mount moved more since the solve
constexpr double kPolarAltMaxArcmin   = 120; // Correct ALT moves at most this far in one go
constexpr double kPolarAzMaxArcmin    = 120; // Correct AZ turns the AZ axis at most this far in one go
// The automatic polar loop (POST {"polar":true,"auto":true}): Correct ALT + AZ and solve again until both errors are
// under the target, at most this many corrections, and it stops when the total error grew twice in a row (core/Solve
// polarLoopNext). Host-tested only, not bench-verified (nor is the :MAZ sign, core/Solve kMazRightSign).
constexpr double kPolarLoopTargetArcmin = 3;
constexpr int kPolarLoopRounds          = 5;
constexpr uint32_t kSolveSessionAgeMs = 600000;  // "source":"session": a last frame older than this is refused ("noframe")
constexpr uint32_t kSkyMaxMs          = 30000;   // the sky meter's whole measurement (m18, every frame it tries) stops after this
// Auto exposure (a solve POST without "exp" or "gain", core/Solve autoExposureNext): from the last auto frame (first 2 s at
// x8), up to kAutoExpTries frames: the exposure (then the gain) doubles while fewer than kAutoExpStars stars show and
// halves while more than kAutoExpSatPct % of the pixels clip; never above half an exposure that clipped.
constexpr double kAutoExpStart  = 2;
constexpr int kAutoGainStart    = 8;
constexpr double kAutoExpMin    = 0.25;  // s
constexpr double kAutoExpMax    = 10;
constexpr int kAutoExpStars     = 15;
constexpr double kAutoExpSatPct = 1;     // as the session's "over" warning
constexpr int kAutoExpTries     = 4;
// The automatic alignment (POST {"polar":true,"auto":true,"align":true}): after the polar loop, Go home, DEC this far
// off the pole (Motus's :XHS wants 15-30 deg from home and the pole), a solve, :XHS, Go home.
constexpr double kAlignDecTurnDeg = 20;
constexpr uint32_t kAlignHomeMs   = 180000;  // a Go home must end within this
// A run started with "lease":true (solve, autofocus) ends when no GET of its status came for this long: a phone that
// locks or leaves the page stops watching, so its run stops (core/Lease).
constexpr uint32_t kRunLeaseMs = 15000;

// ---- Framing (v0.21: hw/Frame, core/Frame; Centre on target and the nudges run in hw/Solve's task) ----
// The Frame loop: short RAW exposures, each a 639x480 stretched preview JPEG (the 4x4 binned luminance).
constexpr double kFrameExpMin      = 0.05;  // s
constexpr double kFrameExpMax      = 10;
constexpr double kFrameExpDefault  = 2;     // a start POST without "exp" / "gain"
constexpr int kFrameGainDefault    = 8;
// Quality 60: a sparse field's automatic stretch spreads the background noise over the whole grey range, the worst case
// for JPEG (the core test's fixture: ~150 KB at 60, ~193 KB at 80); a star field with a bright background is far smaller.
constexpr int kFrameJpegQuality    = 60;
constexpr size_t kFrameJpegCap     = 192 * 1024;  // per preview buffer (two, PSRAM, only while the loop runs); larger: skipped
// Centre on target: solve, compare with the target, move, at most kCentreRounds moves until within kCentreTolArcmin; a
// correction over kCentreMaxDeg is refused ("far": a wrong target or match, never a blind slew).
constexpr double kCentreTolArcmin  = 1;
constexpr int kCentreRounds        = 3;
constexpr double kCentreMaxDeg     = 3;
// The nudge: :XCM<axis>,+-kNudgeArcsec,0# (Guide rate). 5" is Motus's smallest angle size (core/AngleMove kAngleTable,
// ~39 RA / ~44 DEC fine microsteps); :XCM's floor of 1" is ~8 fine microsteps (~1/32 full step, below what a microstepped
// motor places repeatably) and a guide pulse's (kGuideMinPulseMs at 0.5x sidereal) 0.15" is about one microstep, timed
// by Motus's loop, dropped during a fine move and given no DEC backlash take-up by Motus. kNudgeMinMs between two.
constexpr int kNudgeArcsec         = 5;
constexpr uint32_t kNudgeMinMs     = 250;
constexpr uint32_t kKeepSolveMs    = 300000;  // Keep centred: a solve of the frame's own stars this often (slow drift)
// The page marks the target of its GoTo (Sun, Moon, planet, typed position): the mark counts for a GoTo end whose target
// (:Gr/:Gd) is within kMarkTolArcmin of it, up to kMarkMaxMs after it came.
constexpr double kMarkTolArcmin    = 1;
constexpr uint32_t kMarkMaxMs      = 600000;

// ---- microSD (SDMMC 1-bit; pins from the board file) ----
constexpr int kSdCmdPin            = OAC_SD_CMD_PIN;
constexpr int kSdClkPin            = OAC_SD_CLK_PIN;
constexpr int kSdD0Pin             = OAC_SD_D0_PIN;
constexpr uint32_t kSdProbeMs      = 3000;   // card re-probe period (no card-detect line): insert, removal, swap
constexpr uint32_t kSdAllocUnit    = 32768;  // format cluster size, 512..65536 (power of 2); bigger = smaller FAT, faster format
constexpr int kSdFreqKhz           = 40000;  // SDMMC clock (1-bit): 40 MHz high speed; bench: ~2 MB/s writes vs ~1.5 at 20 MHz
// GET /api/cam/file reads any size in blocks of this many bytes, each one SD job, from net/Files' task: two buffers per
// download (the next block is read while the current one is sent), the second always PSRAM.
constexpr uint32_t kCamFileChunk = 16 * 1024;
// ...and sends each block in slices of this many bytes, at most lwIP's TCP send buffer (CONFIG_LWIP_TCP_SND_BUF_DEFAULT,
// 23360 in sdkconfig.defaults; net/Files.cpp checks it): a larger send stalls. Bench 2026-12-07: with the prebuilt
// core's 5744 4 KB slices ran 250 KB/s; with 23360, 4 KB 300 KB/s and 16 KB 392 KB/s (the 875 KB stack JPEG).
constexpr uint32_t kFileSendSlice = 16 * 1024;
// Imaging sessions drop frames until this long after the RAW setup (the sensor is powered up anew for it): the level
// above black, light and dark alike, falls after the setup, by about 20 % in 10 s and 47 % in 54 s (bench 2026-11-30,
// 0.1 s and 0.5 s frames in a lit room; hot pixels 23800 -> 7200), so early frames would not match later ones or a dark.
constexpr uint32_t kSessionSettleMs = 60000;

// ---- Network ----
constexpr const char *kApSsid        = OAC_AP_SSID;          // own access point name; 1..32 chars
constexpr const char *kApPassDefault = OAC_AP_PASS_DEFAULT;  // own access point default password; WPA2: 8..63 printable ASCII
constexpr const char *kHomeWifiSsid  = OAC_HOME_WIFI_SSID;   // seeded once into the saved list ("" = none)
constexpr const char *kHomeWifiPass  = OAC_HOME_WIFI_PASS;
constexpr uint8_t kApChannel         = OAC_AP_CHANNEL;       // own access point channel, 1..13 (follows the hotspot's while joined)
constexpr uint32_t kOwnWifiWaitMs   = 5000;          // at boot the own access point waits this long for the first :XNG# answer (none: On)
constexpr uint32_t kStaTimeoutMs     = 20000;         // Own WiFi Auto: the access point starts after this long without the hotspot
constexpr uint8_t kMaxSavedNets      = 5;             // saved phone hotspots; can grow (lowering it empties a longer stored list)
constexpr uint32_t kJoinTimeoutMs    = 10000;         // one saved hotspot's join (association + DHCP) before the next is tried
constexpr uint32_t kScanRetryMs      = 10000;         // gap between hotspot scans while nothing is joined and the access point is down
// Auto-join while the access point is up (On, Auto after its fallback): only while nothing is joined (On: and the access
// point has no clients; Auto's fallback access point is searched with clients too); strongest saved network first.
constexpr uint32_t kAutoJoinFirstMs   = 10000;   // first scan this long after the access point comes up or its last client leaves
constexpr uint32_t kAutoJoinScanMs    = 60000;   // gap between the later scans
constexpr int16_t kAutoJoinMinRssi    = -80;     // dBm: a saved network seen weaker than this is not tried
constexpr uint8_t kAutoJoinMaxFails   = 3;       // timed-out joins in a row before a network is backed off
constexpr uint32_t kAutoJoinBackoffMs = 600000;  // a backed-off network is skipped this long after its last failure
constexpr uint32_t kScanChanMs       = 100;           // active scan time per channel: the longest the access point is off its channel
constexpr uint32_t kWifiSettleMs     = 1000;          // longest wait after a drop for the driver's disconnect before the next connect/scan
constexpr uint32_t kWifiRetryMs      = 1000;          // softAP / mDNS retry period after a failure
constexpr uint32_t kJoinAskWaitMs    = 60000;         // a join asked (LCD, console) while the station holds another network
                                                       // waits this long at most for the mount to rest and no work to run
constexpr uint32_t kWifiApplyDelayMs = 500;           // stored WiFi changes apply this long later, so the HTTP reply goes out first
constexpr const char *kMdnsHost      = OAC_MDNS_HOST;  // https://oac.local; lowercase letters, digits, '-'
constexpr const char *kNvsNamespace  = "oac";         // Preferences namespace, at most 15 chars (renamed = settings lost)
constexpr uint16_t kHttpsPort        = 443;           // the app, API, live view and WebSocket /ws (net/FrontDoor, net/Http)
constexpr uint16_t kHttpPort         = 80;            // only a redirect to https://
constexpr uint16_t kLx200TcpPort     = 4030;          // raw LX200 for Stellarium and other planetarium apps
constexpr uint8_t kMaxWsClients      = 2;             // WebSocket clients; a further one is refused at the upgrade
constexpr uint8_t kMaxTcpClients     = 2;             // TCP :4030 clients; a further one is closed at once
constexpr uint8_t kWsOutbox          = 8;             // replies waiting per WebSocket client for the server task; overflow kicks
constexpr uint32_t kWsPingMs         = 5000;          // a WebSocket PING goes to each client this often
constexpr uint32_t kWsPongTimeoutMs  = 12000;         // no frame (pong or other) this long closes the client and frees its slot
// Status pushes (core/Push, net/Ws): each subscribed topic's GET body is checked this often and sent when it changed;
// one frame per server work item, so WebSocket reads (STOP) and LX200 replies go between them. The frame buffer (PSRAM,
// allocated once) holds the largest body, GET /api/guide's 2048, with its topic name and header.
constexpr uint32_t kWsPushMs         = 1000;
constexpr size_t kWsPushBytes        = 2112;
constexpr uint32_t kWsPushSendMs     = 100;  // a push send waits at most this (replies keep the server's 1 s): a slow phone never holds the httpd task
// The httpd sockets send with a 1 s timeout (kHttpStallMs: a send that stalls longer fails and cuts the body). A longer
// one, per send() call (a stall, not the whole transfer), set for the bodies below and restored after (http::SendTimeout):
// - files, folder pages and previews, sent by net/Files' worker and hw/Frame's send task, off the httpd task: a phone
//   on weak WiFi (bench: ~2 KB/s stalls) must not cut a download or a stack preview.
// (The bundled page and its assets go out from net/Files' page tasks with 2 s per stall and 2 KB/s plus 10 s in all: 1 s truncated
// the page on the bench, GET / came back cut, 87 519 and 144 034 bytes in two tries.)
constexpr uint32_t kFileSendTimeoutS = 10;
// httpd session pool: page loads, WebSocket clients, the live view. LWIP_MAX_SOCKETS is 22, all counted: this (8) + 2
// httpd-internal (its own listener is closed, net/FrontDoor) + the front door's 2 listeners, kHandshakes (3) and
// kPlainClients (2) + the :4030 listener, its 2 clients and one being refused + one outbound HTTPS client (net/Outbound:
// an update download or check, one at a time) = 22. SNTP, DNS and mDNS use lwIP pcbs, not sockets; guiding and plate
// solving open none.
// 8: the page uses at most 5 (app/ui.js: WebSocket, live view, 1 normal, 1 urgent, 1 long); a file link, an upload and a
// second, watching phone come on top. A new session in a full pool closes the least recently used one, never one a task
// is still sending on (async) and never a WebSocket (at most 2). Async at most 6: the live view or a Frame preview, 2 of
// net/Files, 2 page assets, and for a camera pass (up to 2 s) a second /stream waiting for its 503. All 6 beside 2
// WebSockets leave no place: the new session is then refused, the WebSockets and their STOP stay.
constexpr uint16_t kHttpMaxSockets = 8;
// The front door: handshakes under way at once, and how long each may take. A client that sends nothing goes after
// kSilentMs; with every place taken the shorter limits hold, so a flood of silent clients delays a new connection by
// about kSilentCrowdedMs per 3 of them, and an open one never. A full handshake is about 0.5 s of this chip's time
// and 3 round trips: 3 at once over a weak link (up to 1 s each, bench m32 t10) take more than 3 s, and a phone cut there
// loses a page load or its STOP over HTTP. So one that gets on gets long, but with every place taken each step (not each
// byte) must come within kHandshakeStepMs: a packet lost twice (1 + 2 s), a round trip and the others' chip time. Measured with
// 8 good clients: 2.3 s at most in 437, but in a minute with radio gaps 3 s cut 12 of about 210.
constexpr uint8_t kHandshakes          = 3;
constexpr uint32_t kHandshakeMs        = 10000;
constexpr uint32_t kHandshakeCrowdedMs = 8000;
constexpr uint32_t kHandshakeStepMs    = 4500;
constexpr uint32_t kSilentMs           = 2000;
constexpr uint32_t kSilentCrowdedMs    = 1000;
constexpr uint8_t kPlainClients        = 2;     // port 80 connections at once
constexpr uint32_t kPlainMs            = 2000;  // a port 80 request head must have come within this
constexpr uint32_t kHttpStallMs        = 1000;  // each stall of an HTTPS session's read or send (http::SendTimeout: longer)
constexpr uint32_t kHttpReadMs         = 5000;  // one read in all, stalls or not: a 16 KB record comes whole or not at all
constexpr uint32_t kHttpSendMs         = 20000;  // one record (4 KB) sent off the httpd task, stalls or not
// core/HttpWait: what the httpd task waits for one request in all, at least when slow clients follow each other, and for
// a small body even then (once per kBodyEveryMs, for all clients together).
constexpr uint32_t kRequestMs        = 3000;
constexpr uint32_t kRequestCrowdedMs = 250;
constexpr uint32_t kBodyMs           = 1000;
constexpr uint32_t kBodyEveryMs      = 10000;
// PSRAM the TLS sessions take their blocks from (net/TlsMem), made at boot: about 23 KB each (16 KB in, 4 KB out), so
// kHttpMaxSockets + kHandshakes + one outbound fit, and a page that stays open never splits the 4.9 MB block a full
// frame needs.
constexpr size_t kTlsArena   = 320 * 1024;
constexpr size_t kPsramSmall = 256 * 1024;  // PSRAM kept for small objects (net/TlsMem begin)
// TCP keepalive on httpd and :4030 sockets: a vanished peer (phone gone, no FIN) is closed after about
// idle + interval * count = 11 s, which frees its client slot.
constexpr int kKeepIdleS     = 5;
constexpr int kKeepIntervalS = 2;
constexpr int kKeepCount     = 3;

// ---- Phone updates (POST /api/update, net/Update) ----
// Release key: every image (upload or GitHub download) must carry an Ed25519 signature by its private half. The array
// lives in the shared core, firmware/common/oac_loader/src/OacReleaseKey.hpp: the controller's loader checks it too.
inline constexpr const uint8_t (&kReleasePubKey)[32] = oac::kReleasePubKey;
constexpr const char *kReleaseRepo = OAC_RELEASE_REPO;  // GitHub owner/repo whose releases Iris installs
constexpr const char *kReleaseAsset = "iris-firmware.bin";    // release asset name; its signature is <name>.sig
constexpr uint32_t kGhTimeoutMs    = 15000;   // one HTTPS request (connect, headers, a read) to GitHub
constexpr uint32_t kGhRetryPauseMs = 2000;    // before a failed connection is tried once more
constexpr uint32_t kGhStackBytes   = 12288;   // the download task (TLS handshake)
// Outbound HTTPS (net/TlsMem): mbedTLS allocates in PSRAM. What a session still takes from internal RAM (the task stack
// is apart): the socket, mallocs of 512 bytes or less, WiFi frames, the SHA DMA bounce chunks: about 2 KB of its own, the
// rest WiFi buffers.
constexpr uint32_t kTlsMinMargin    = 12288;  // internal heap left during a session (the self-test's tls.github rule)
constexpr uint32_t kUpdateQuietMs   = 5000;    // refused (409) and the reboot deferred unless no client command and no motion this long
constexpr uint32_t kUpdateDeadlineMs = 120000;  // whole upload; the HTTP server task (and every WebSocket STOP) waits meanwhile
constexpr uint32_t kUpdateMinRate   = 16384;   // bytes/s on average after the first 10 s, else the upload is dropped
constexpr uint32_t kMotusMinRate    = 4096;    // the same for a Motus image (at most 256 KB)

// Release check on internet (net/Update): on each new hotspot connection, then this often while joined; never installs.
constexpr uint32_t kUpdateCheckMs = 6UL * 3600 * 1000;  // after a good check
constexpr uint32_t kUpdateRetryMs = 600000;             // after a failed one (no route, rate limit)
constexpr uint32_t kUpdateBusyMs  = 30000;              // the outbound slot or the updater was busy

// ---- Star catalog (hw/Catalog: OAC/CATALOG/stars.bin and stars.ids, uploaded by the phone page or a PC) ----
// Tycho-2 (CC BY-NC 3.0 IGO, credit: Hog et al. 2000, CDS) is never shipped by the project: the user's phone (app/catwork.js)
// or PC (tools/make_catalog.py) downloads it and builds the files.
constexpr uint64_t kCatMaxBytes        = 64ULL << 20;        // bigger uploads are refused ("size")
constexpr size_t kCatPieceBytes        = 65536;   // one upload request: the httpd task (WebSocket STOPs) waits for it,
constexpr uint32_t kCatPieceMs         = 20000;   // at most this long (3.3 KB/s)
constexpr size_t kCatChunk             = 8192;    // card write size (internal RAM, per request)
constexpr uint32_t kCatUploadIdleMs    = 30000;   // an upload with no piece this long no longer counts as busy (the phone left)
// The object catalog (hw/Catalog, core/Objects): OAC/CATALOG/objects.bin, built the same way from OpenNGC (Mattia Verga,
// CC BY-SA 4.0), never shipped.
constexpr const char *kObjectsPath  = "/sd/OAC/CATALOG/objects.bin";
constexpr size_t kObjBodyBytes      = 24576;  // GET /api/objects body (PSRAM, per request): 50 results of real rows fit

// ---- Arbiter (design section 6) ----
constexpr uint32_t kHoldMs       = 2000;  // target hold from :Sr/:Sd until :MS/:CM (holder's in-flight time not counted)
constexpr uint32_t kReplyCapMs   = 3000;  // known-shape reply given up after this (Motus deaf while decelerating), then drain
constexpr uint32_t kUnknownCapMs = 1000;  // unknown-command reply cap while bytes still trickle
constexpr uint32_t kSilenceMs    = 150;   // silence that ends an unknown reply and a drain
constexpr uint8_t kQueue         = 8;     // real commands queued per client; more are refused in turn
constexpr uint8_t kSlots         = 16;    // per-client ring (refusals and silent commands past kQueue); overflow kicks; <= 255

// ---- :XN status polls to Motus ----
constexpr uint32_t kXnPollPeriodMs = 1000;   // one M, I, N, G cycle (one command slot every quarter of this)
constexpr uint32_t kXnRefreshMs    = 10000;  // I (IP) and N (SSID) are resent at least this often even when unchanged
// :XU# poll: Motus's motion state (GoTo, jog, manual slew, home) gates updates and WiFi scans.
constexpr uint32_t kXuPollMs    = 1000;
constexpr uint8_t kXuMisses     = 3;      // unanswered polls in a row (no Motus) before...
constexpr uint32_t kXuBackoffMs = 10000;  // ...the poll pauses this long
constexpr uint32_t kXuStaleMs   = 15000;  // a moving state with no reply since this long is forgotten (Motus gone)

// ---- Motus clock from SNTP (core/ClockSync) ----
constexpr const char *kNtpServer1 = "pool.ntp.org";     // SNTP once the station has an address (a hotspot with internet)
constexpr const char *kNtpServer2 = "time.google.com";
constexpr uint32_t kClockRetryMs  = 30000;              // an unanswered or refused clock command is sent again after this
// ---- The card's nights (core/Nights nightOf) ----
// A night folder starts this many hours before local solar noon (10:00 solar time, from the site longitude Iris reads
// with :Gg#, again kClockRetryMs after a lost reply), so morning and afternoon tests stay with the evening they lead into.
constexpr int kNightSwitchBeforeNoonH = 2;
// The longitude is read again this often while Iris is idle (an LCD edit shows nowhere in :XU#).
constexpr uint32_t kSiteRecheckMs = 300000;

// ---- Main loop ----
// Sleep per loop pass so the idle loop yields the CPU. A whole pass must stay under 5 ms: a STOP from a client reaches
// Motus on the next pass (budget 20 ms, design section 6).
constexpr uint32_t kLoopSleepMs = 1;
}  // namespace iris::cfg
