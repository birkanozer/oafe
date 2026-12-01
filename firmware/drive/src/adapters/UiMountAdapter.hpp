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
    void apply(const core::UiAction &a);  // mount actions only; beeps are the Knob's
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
