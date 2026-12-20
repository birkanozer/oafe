#pragma once

#if USE_LCD_UI == 1

    #include "inc/Globals.hpp"
    #include "Mount.hpp"
    #include "core/ui/UiController.hpp"
    #if SUPPLY_SENSE == 1
        #include "core/SupplySense.hpp"
    #endif
    #if FOCUS_ON_BRIDGE == 1
        #include "core/FocusLink.hpp"
    #endif

// Translates between Mount and the pure UI: fills the snapshot, applies the UI's actions with the
// same Mount calls the LX200 handlers use. No decisions here.
class UiMountAdapter
{
  public:
    explicit UiMountAdapter(Mount &mount) : _mount(mount)
    {
    }
    void begin();  // reads and clears the reset-cause flags
    void fill(core::MountSnapshot &s);
    bool apply(const core::UiAction &a);  // mount actions only; beeps are the Knob's. False: a GoTo refused (RA ring end)
    // Move axis id 0..4 by size (arc-seconds, Focus micrometres) at rate 0..3: the LCD's Adjust turns and :XCM. Focus on
    // the bridge becomes a :XNF order in half steps (its :XNP steps per mm); the rest is Mount::moveByAngle. False: refused.
    bool moveAngle(int axis, long size, uint8_t rate);
    // The mount's axis of a UI axis id (0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT), id 0..4.
    static constexpr uint8_t kLcdRate = 3;  // the LCD's moves at Max (it has no speed choice): as its step moves were
    static StepperAxis axisOf(int id)
    {
        static const StepperAxis axes[5] = {RA_STEPS, DEC_STEPS, AZIMUTH_STEPS, FOCUS_STEPS, ALTITUDE_STEPS};
        return axes[id];
    }
    // LX200 did it (MeadeCommandProcessor): the Synced flag and the S7 target line follow LX200 as well as the LCD.
    void setSynced(bool synced)
    {
        _synced = synced;
    }
    void gotoStarted()
    {
        _goingHome = false;
        _hasTarget = true;
    }
    void goingHome()  // :hF, :hP: reported as Homing until the axes stop, as the LCD's Go home
    {
        _goingHome = true;
    }
    #if FOCUS_ON_BRIDGE == 1
    core::FocusLink &bridgeFocus()  // the LCD's Focus axis is the bridge's motor (:XNF)
    {
        return _bridgeFocus;
    }
    #endif

  private:
    core::MountState state();

    Mount &_mount;
    bool _rebooted        = false;
    bool _hasTarget       = false;
    bool _synced          = false;
    bool _wasParking      = false;
    bool _parked          = false;
    bool _goingHome       = false;  // UI "Go home" running: reported as Homing until the axes stop
    #if FOCUS_ON_BRIDGE == 1
    core::FocusLink _bridgeFocus;
    #endif
    #if SUPPLY_SENSE == 1
    core::SupplyFilter _supply;
    uint32_t _supplyMs = 0;  // last sample (millis)
    void sampleSupply(uint32_t nowMs);
    #endif
};

#endif
