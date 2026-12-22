#pragma once

#if USE_LCD_UI == 1

    #include "core/ui/UiController.hpp"
    #include "core/ui/UiProtocol.hpp"
    #if FOCUS_ON_IRIS == 1
        #include "core/FocusLink.hpp"
    #endif

void lcdUiSetup();
void lcdUiReloadSettings();   // after the store was cleared (:XFR): back to defaults, nothing written back
void lcdUiUpdate();           // from the main loop after mount.loop(): knob, tick, actions, throttled frame
core::NetStatus &lcdUiNet();  // what Iris reports over :XN, shown on Settings > Network
uint8_t lcdUiOwnWifi();       // the Own WiFi setting for :XNG: 0 Auto, 1 On, 2 Off
    #if FOCUS_ON_IRIS == 1
core::FocusLink &lcdUiFocus();  // Iris's focus motor (:XNF): its report in, the LCD's focus orders out
    #endif

// LX200 side (MeadeCommandProcessor), formats in docs/lx200-extensions.md. Bodies are without '#', valid until the next call.
const char *lcdUiState();                         // :XU, from a fresh snapshot
const char *lcdUiSettingRow(uint8_t id);          // :XCL, "" for an unknown id
bool lcdUiSettingGet(uint8_t id, int &value);     // :XCG
bool lcdUiSettingSet(uint8_t id, int value);      // :XCS, with the LCD's side effects and refusals
const char *lcdUiAdjustSteps(uint8_t axis);       // :XCA, "" for an unknown axis
const char *lcdUiAngleList(uint8_t axis);         // :XCI, "" for an unknown axis
bool lcdUiMoveAngle(uint8_t axis, long size, uint8_t rate);  // :XCM, the LCD's own path (UiMountAdapter::moveAngle)
// :XK, the load check (core/LoadCheck); without a TMC2209 UART build: false and "".
bool lcdUiLoadStart(uint8_t mask);        // :XKS
const char *lcdUiLoadResult();            // :XKR, judged against the saved baseline
const char *lcdUiLoadProfile(uint8_t leg);  // :XKP, leg 0 RA +, 1 RA -, 2 DEC +, 3 DEC -
bool lcdUiLoadSave();                     // :XKB
// m15: the LCD-move gate (MeadeCommandProcessor::processCommand, every port): while a move started on the LCD runs, the
// canned refusal of an LX200 move (core::lcdGate), else nullptr (dispatch it). Every STOP passes; :Q# also ends the flag.
const char *lcdUiRefusal(const char *cmd);
core::GotoVerdict lcdUiGotoCheck(int32_t raSeconds, int32_t decArcSec);  // :MS, the LCD's Point checks on a fresh snapshot
void lcdUiGotoStarted(int32_t raSeconds, int32_t decArcSec);              // an accepted :MS: the last target
void lcdUiSyncedTo(int32_t raSeconds, int32_t decArcSec);                 // :CM, :SY: synced, and the last target
void lcdUiGoingHome();    // :hF, :hP: Homing (state 5) until the axes stop, as the LCD's Go home
void lcdUiSyncCleared();  // :SC :SL :SG :Sg :SS :SH :SHP :XFR drop the Sync, as the LCD's Setup and Set home do
// :XHC / :XHS set home from a plate solve (Mount::homeFromSolve): the reply body "<result>,<raShift>,<decShift>".
// Refused (0) unless the mount is idle or tracking, setup ready (core::setupLock) and no fault; a taken one counts as a
// Sync.
const char *lcdUiHomeFromSolve(bool apply, int32_t raSeconds, int32_t decArcSec);
// The setup locks (v0.20) on a fresh snapshot, the LCD's own rule: :MT1, :CM, :SY need setupLock() None; :hF, :hP, :MAA
// need homeReady(). Refused commands keep their reply shapes; the reason is in :XU's lock and home fields.
// ponytail: the locks live with the LCD UI (as :MS's checks always did): a build with USE_LCD_UI 0 has none. Every
// official image has the UI. Upgrade: fill the snapshot without the UI if such a build ever ships.
core::SetupLock lcdUiSetupLock();
bool lcdUiHomeReady();
bool lcdUiSetHome(int axis);  // :XHP: as the LCD's Set <axis> home (-1: Set home all); false when not idle or not fitted

#endif
