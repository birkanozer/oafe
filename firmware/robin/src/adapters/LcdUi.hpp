#pragma once

#if USE_LCD_UI == 1

    #include "core/ui/UiController.hpp"
    #include "core/ui/UiProtocol.hpp"
    #if FOCUS_ON_BRIDGE == 1
        #include "core/FocusLink.hpp"
    #endif

void lcdUiSetup();
void lcdUiReloadSettings();   // after the store was cleared (:XFR): back to defaults, nothing written back
void lcdUiUpdate();           // from the main loop after mount.loop(): knob, tick, actions, throttled frame
core::NetStatus &lcdUiNet();  // what the bridge reports over :XN, shown on Settings > Network
uint8_t lcdUiOwnWifi();       // the Own WiFi setting for :XNG: 0 Auto, 1 On, 2 Off
bool lcdUiTrackOnBoot();      // Settings > System > Start track (TRACK_ON_BOOT is its first-boot default)
    #if FOCUS_ON_BRIDGE == 1
core::FocusLink &lcdUiFocus();  // the bridge's focus motor (:XNF): its report in, the LCD's focus orders out
    #endif

// LX200 side (MeadeCommandProcessor), formats in docs/lx200-extensions.md. Bodies are without '#', valid until the next call.
const char *lcdUiState();                         // :XU, from a fresh snapshot
const char *lcdUiSettingRow(uint8_t id);          // :XCL, "" for an unknown id
bool lcdUiSettingGet(uint8_t id, int &value);     // :XCG
bool lcdUiSettingSet(uint8_t id, int value);      // :XCS, with the LCD's side effects and refusals
const char *lcdUiAdjustSteps(uint8_t axis);       // :XCA, "" for an unknown axis
core::GotoVerdict lcdUiGotoCheck(int32_t raSeconds, int32_t decArcSec);  // :MS, the LCD's Point checks on a fresh snapshot
void lcdUiGotoStarted(int32_t raSeconds, int32_t decArcSec);              // an accepted :MS: the last target
void lcdUiSyncedTo(int32_t raSeconds, int32_t decArcSec);                 // :CM, :SY: synced, and the last target
void lcdUiGoingHome();    // :hF, :hP: Homing (state 5) until the axes stop, as the LCD's Go home
void lcdUiSyncCleared();  // :SC :SL :SG :Sg :SS :SH :SHP :XFR drop the Sync, as the LCD's Setup and Set home do
    #if USE_GYRO_LEVEL == 1
// MPU-6050 level (Settings > Level, adapters/LevelAdapter): :XLGS body, :XLH/:XLA/:XLR/:XLD (mode 1 Home RA, 2 Level ALT,
// 3 the sequence, 4 Home DEC), :XLC<known alt>, :XLCD (the DEC sensor), and STOP from LX200 (:Q#).
const char *lcdUiLevelStatus();
bool lcdUiLevelStart(uint8_t mode);  // true when the run started; a refusal shows in :XLGS <result>
bool lcdUiLevelCalibrate(float knownAltDeg);
bool lcdUiLevelCalibrateDec();
bool lcdUiLevelAbort();    // true when a run was going (its axis may still be on its last move)
bool lcdUiLevelRunning();  // Mount::setSpeed refuses manual speeds meanwhile
    #endif

#endif
