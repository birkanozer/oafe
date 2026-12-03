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
// :XHC / :XHS set home from a plate solve (Mount::homeFromSolve): the reply body "<result>,<raShift>,<decShift>".
// Refused (0) unless the mount is idle or tracking, the clock set and no fault; a taken one counts as a Sync.
const char *lcdUiHomeFromSolve(bool apply, int32_t raSeconds, int32_t decArcSec);

#endif
