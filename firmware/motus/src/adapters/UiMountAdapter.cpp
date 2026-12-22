#ifdef ARDUINO
    #include "../../Configuration.hpp"
#endif

#if USE_LCD_UI == 1

    #include "UiMountAdapter.hpp"
    #include "inc/Globals.hpp"
    #include "EPROMStore.hpp"

void UiMountAdapter::begin()
{
    // Unplanned reset: watchdog, software or low-power reset. Power-on and the reset pin are a normal start.
    // (The F1 has no brown-out flag: a brown-out reads as power-on.) Cleared so the next boot sees only its own cause.
    _rebooted = (RCC->CSR & (RCC_CSR_IWDGRSTF | RCC_CSR_WWDGRSTF | RCC_CSR_SFTRSTF | RCC_CSR_LPWRRSTF)) != 0;
    RCC->CSR |= RCC_CSR_RMVF;
    reloadSite();
    #if SUPPLY_SENSE == 1
    analogReadResolution(12);  // the core defaults to 10 bits
    #endif
}

    #if SUPPLY_SENSE == 1
// 16 reads of the divider, main loop only: analogRead re-initialises the ADC each time.
void UiMountAdapter::sampleSupply(uint32_t nowMs)
{
    static constexpr core::SupplyDivider kDivider{SUPPLY_SENSE_RTOP, SUPPLY_SENSE_RBOT, SUPPLY_SENSE_RPULL, SUPPLY_SENSE_CAL};
    uint32_t raw = 0;
    for (uint8_t i = 0; i < 16; ++i)
        raw += analogRead(SUPPLY_SENSE_PIN);
    _supply.sample(nowMs, core::supplyMillivolts(raw, 16u * 4095u, kDivider), _mount.supplyVoltage());
}
    #endif

core::MountState UiMountAdapter::state()
{
    using core::MountState;
    if (_mount.isFindingHome())
        return MountState::Homing;
    if (_mount.isParkPending() || _mount.isParking())
        return MountState::Parking;
    // A UI "Go home" is a slew to the home position: report it as Homing until the axes stop (then the latch drops).
    if (_goingHome && !_mount.isSlewingRAorDEC())
        _goingHome = false;
    if (_goingHome)
        return MountState::Homing;
    // A driver or load check reports a move for its whole run, also between its legs: a click anywhere is STOP (which ends it), and
    // nothing else (moves, Supply Auto) can start meanwhile.
    #if MOUNT_DRIVER_CHECK
    if (_mount.driverCheck().running() || _mount.loadCheck().running())
        return MountState::Jogging;
    #endif
    // The mount sets STATUS_SLEWING_MANUAL for a manual (LX200) jog: report it as Jogging so Slewing->Tracking never beeps ARRIVED.
    if (_mount.mountStatus() & STATUS_SLEWING_MANUAL)
        return MountState::Jogging;
    // AZ, ALT and Focus step moves (Adjust page) run on their own steppers: count them as moving so a click is STOP.
    // Iris's focus motor is not mount motion: it goes into the snapshot as focusMoving (fill()).
    if (_mount.isAxisRunning(AZIMUTH_STEPS) || _mount.isAxisRunning(ALTITUDE_STEPS) || _mount.isAxisRunning(FOCUS_STEPS))
        return MountState::Jogging;
    if (_mount.isSlewingRAorDEC())
        return MountState::Slewing;
    if (_mount.isTracking())
        return MountState::Tracking;
    return _parked ? MountState::Parked : MountState::Idle;
}

void UiMountAdapter::fill(core::MountSnapshot &s)
{
    using core::MountState;
    // Mount has no parked state (parked and idle are both status 0): parked = a park that ended without new motion
    MountState st = state();
    if (st == MountState::Parking)
        _wasParking = true;
    else if (st == MountState::Idle && _wasParking)
        _parked = true;
    if (st != MountState::Parking)
        _wasParking = false;
    if (st != MountState::Idle && st != MountState::Parked)
        _parked = false;
    if (st == MountState::Idle && _parked)
        st = MountState::Parked;
    if (st != MountState::Slewing)
        _hasTarget = false;
    s.lcdMove = _lcd.update(st, millis());  // in the same reply that first shows the move ended
    s.lcdStarts = _lcd.starts;

    DayTime ra;
    Declination dec;
    _mount.skyPosition(ra, dec);  // m25: through the pointing model while it is on
    s.state           = st;
    s.raSeconds       = ra.getTotalSeconds();
    s.decArcSec       = core::Declination::axisToCelestialSeconds(dec.getTotalSeconds(), inNorthernHemisphere);
    s.pmEpoch         = _mount.pointing().epoch();
    s.targetRaSeconds = _mount.targetRA().getTotalSeconds();
    s.targetDecArcSec = core::Declination::axisToCelestialSeconds(_mount.targetDEC().getTotalSeconds(), inNorthernHemisphere);
    s.hasTarget       = _hasTarget;
    s.lstSeconds      = _mount.calculateLst().getTotalSeconds();
    s.localSeconds    = _mount.getLocalTime().getTotalSeconds();
    const LocalDate d = _mount.getLocalDate();
    s.year            = d.year;
    s.month           = d.month;
    s.day             = d.day;
    s.utcOffsetHours  = _mount.getLocalUtcOffset();  // east-positive on both sides (the minus is LX200 wire convention only)
    s.latArcSec       = _mount.latitude().getTotalSeconds();
    s.lonArcSec       = _mount.longitude().getTotalSeconds();
    s.dateSet         = _mount.isDateSet();
    s.timeSet         = _mount.isTimeSet();
    s.rebooted        = _rebooted;
    s.synced          = _synced;
    s.unsaved         = EEPROMStore::unsaved();
    s.limitRefused    = _mount.azAltRefused();
    s.stops           = _mount.stopCount();
    s.siteDefault     = _siteDefault;
    s.homeSet         = _mount.homeSetMask();
    s.siteSet         = _mount.isSiteSet();
    s.faultCode       = _mount.driverFault();
    s.supplyVoltage   = _mount.supplyVoltage();
    #if SUPPLY_SENSE == 1
    const uint32_t now = millis();
    if (now - _supplyMs >= 500)
    {
        _supplyMs = now;
        sampleSupply(now);
    }
    s.supplySense = true;
    s.supplyMv    = static_cast<uint16_t>(_supply.millivolts());
    s.supplyAuto  = _supply.stableVolts();
    #endif
    s.hasAz           = AZ_STEPPER_TYPE != STEPPER_TYPE_NONE;
    s.hasFocus        = FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE;
    s.hasAlt          = ALT_STEPPER_TYPE != STEPPER_TYPE_NONE;
    s.azFault         = _mount.azDriverFailed();
    s.focusFault      = _mount.focusDriverFailed();
    s.altFault        = _mount.altDriverFailed();
    s.axisPos[0]      = core::raCounterSign(inNorthernHemisphere) * _mount.getCurrentStepperPosition(RA_STEPS);  // + east, as RA +
    s.axisPos[1]      = _mount.getCurrentStepperPosition(DEC_STEPS);
    s.axisPos[2]      = _mount.getCurrentStepperPosition(AZIMUTH_STEPS);
    s.axisPos[3]      = _mount.getCurrentStepperPosition(FOCUS_STEPS);
    s.axisPos[4]      = _mount.getCurrentStepperPosition(ALTITUDE_STEPS);
    s.stepsPerDeg[0]  = _mount.getStepsPerDegree(RA_STEPS);
    s.stepsPerDeg[1]  = _mount.getStepsPerDegree(DEC_STEPS);
    s.stepsPerDeg[2]  = s.hasAz ? _mount.getStepsPerDegree(AZIMUTH_STEPS) : 0.0f;
    s.stepsPerDeg[3]  = 0.0f;  // Focus: steps only
    #if FOCUS_ON_IRIS == 1
    s.hasFocus    = _irisFocus.fresh(millis());  // the Focus axis shows while Iris reports its motor
    s.focusFault  = false;
    s.focusMoving = _irisFocus.moving(millis());  // as Iris last reported it (or a move just handed out)
    s.axisPos[3]  = _irisFocus.position();
    #endif
    s.stepsPerDeg[4]  = s.hasAlt ? _mount.getStepsPerDegree(ALTITUDE_STEPS) : 0.0f;
    _mount.getDecLimitPositions(s.decLimitDeg[1], s.decLimitDeg[0]);  // lower (down), upper (up), degrees
    #if MOUNT_DRIVER_CHECK
    const core::DriverCheck &dc = _mount.driverCheck();  // results only: the check reads the drivers in Mount::loop()
    for (uint8_t i = 0; i < core::DriverCheck::kAxes; ++i)
    {
        s.drvHealth[i] = static_cast<uint8_t>(dc.result(i));
        s.drvN[i]      = dc.validSamples(i);
        s.drvOlaN[i]   = dc.flaggedA(i);
        s.drvOlbN[i]   = dc.flaggedB(i);
        s.drvGstat[i]  = dc.rawGstat(i);
    }
    s.load = _mount.loadCheck().run();
    #endif
}

bool UiMountAdapter::apply(const core::UiAction &a)
{
    using Kind = core::UiAction::Kind;
    switch (a.kind)
    {
        case Kind::Stop:
            _goingHome = false;
            _lcd.stop();
            _mount.stopAll();  // stays stopped: the arrival block does not restart tracking; also ends a driver check
            _mount.stopSlewing(AZIMUTH_STEPS);  // stopAll() only covers RA, DEC and tracking
            _mount.stopSlewing(ALTITUDE_STEPS);
            _mount.stopSlewing(FOCUS_STEPS);
    #if FOCUS_ON_IRIS == 1
            _irisFocus.pushStop(millis());
    #endif
            break;
        case Kind::StopFocus:  // only the focus moves: tracking and the rest go on
            _mount.stopSlewing(FOCUS_STEPS);
    #if FOCUS_ON_IRIS == 1
            _irisFocus.pushStop(millis());
    #endif
            break;
        case Kind::TrackOn:
            _goingHome = false;
            _mount.startSlewing(TRACKING);
            break;
        case Kind::TrackOff:
            _mount.stopTracking();
            break;
        case Kind::Goto:
            _mount.targetRA().set(a.a / 3600, a.a / 60 % 60, a.a % 60);
            _mount.targetDEC() = Declination::fromCelestialSeconds(a.b);
            if (!_mount.startSlewingToTarget())
                return false;
            _goingHome = false;
            _hasTarget = true;
            _lcd.start(millis());
            break;
        case Kind::Sync:
            _mount.syncPosition(DayTime(a.a / 3600, a.a / 60 % 60, a.a % 60), Declination::fromCelestialSeconds(a.b));
            _synced = true;
            break;
        case Kind::SetDate:
            _mount.setLocalStartDate(a.a / 10000, a.a / 100 % 100, a.a % 100);
            _mount.applyPendingHomeReference();
            _synced = false;  // the UI has already asked "Clears Sync. Sure?"
            break;
        case Kind::SetTime:
            _mount.setLocalStartTime(DayTime(a.a / 3600, a.a / 60 % 60, a.a % 60));
            _mount.applyPendingHomeReference();
            _synced = false;
            break;
        case Kind::SetUtcOffset:
            _mount.setLocalUtcOffset(a.a);
            _mount.applyPendingHomeReference();
            _synced = false;
            break;
        case Kind::SetLatitude:
        {
            Latitude v;
            v.addSeconds(a.a);
            _mount.setLatitude(v);
            break;
        }
        case Kind::SetLongitude:
        {
            Longitude v;
            v.addSeconds(a.a);
            _mount.setLongitude(v);
            _mount.applyPendingHomeReference();
            _synced = false;
            break;
        }
        case Kind::GoHome:
            _mount.stopSlewing(TRACKING);  // also when RA is already at home and no slew follows
            _mount.startSlewingToHome();
            _mount.suppressTrackingOnArrival();  // after a UI home the mount is idle, not tracking (startSlewingToHome clears the flag)
            _goingHome = true;
            _lcd.start(millis());
            break;
        case Kind::SetHome:  // b = axis; the UI offers it only when idle: the Mount waits for the axis
    #if FOCUS_ON_IRIS == 1
            if (a.b == 3)
                _irisFocus.pushZero(millis());
    #endif
            _mount.setHomeAxis(a.b);
            if (a.b < 2)  // RA or DEC: the sky reference changed
                _synced = false;
            break;
        case Kind::SetHomeAll:  // as SetHome, plus the AZ, ALT and Focus counters
            _mount.setHomeAll();  // Iris's focus keeps its zero (its 0 is the inner limit): only Set Focus home sets it
            _synced = false;
            break;
        case Kind::MoveAngle:  // LcdUi calls lcdMoveAngle itself (it answers a refusal); here for completeness
            lcdMoveAngle(a.b, a.a);
            break;
        case Kind::Park:
            _goingHome = false;
            _mount.startPark();
            break;
        case Kind::Unpark:
            _goingHome = false;
            _mount.startSlewing(TRACKING);
            break;
        case Kind::DriverCheck:  // the UI offers it only when idle (a boot driver fault is allowed: it reads No UART)
    #if MOUNT_DRIVER_CHECK
            _mount.startDriverCheck();
            _lcd.start(millis());
    #endif
            break;
        case Kind::LoadCheck:
            if (!startLoadCheck(static_cast<uint8_t>(a.a)))
                return false;
            _lcd.start(millis());
            break;
        case Kind::SetSupplyVoltage:
            _mount.applySupplyVoltage(static_cast<uint8_t>(a.a));
            break;
        case Kind::SetStepsPerDeg:  // stored by the mount (EEPROM, as :XSR/:XSD); the UI mirrors it back
            if (a.b == 1)
                _mount.setStepsPerDegree(DEC_STEPS, static_cast<float>(a.a));
            else
                _mount.setStepsPerDegree(RA_STEPS, a.a / 10.0f);
            break;
        case Kind::SetDecLimit:  // stored by the mount (EEPROM, as :XSDLU/:XSDLL with an angle); the UI mirrors it back
            if (a.a > 0)
                _mount.setDecLimitPosition(a.b == 0, static_cast<float>(a.a));
            break;
        default:  // Beep, BeepError, BeepLong
            break;
    }
    return true;
}

bool UiMountAdapter::startLoadCheck(uint8_t mask)
{
    #if MOUNT_DRIVER_CHECK
    using core::MountState;
    const MountState st = state();
    return (st == MountState::Idle || st == MountState::Tracking) && _mount.startLoadCheck(mask);  // not parked, as Iris
    #else
    (void) mask;
    return false;
    #endif
}

bool UiMountAdapter::moveAngle(int axis, long size, uint8_t rate)
{
    if (axis < 0 || axis > 4)
        return false;
    #if FOCUS_ON_IRIS == 1
    if (axis == 3)
    {
        if (!_irisFocus.fresh(millis()))
            return false;  // no Iris focus reported: the order would be dropped
        // Iris picks it up with its next :XNF poll
        _irisFocus.pushMove(core::focusToSteps(size, _irisFocus.perMmX10()), millis());
        return true;
    }
    #endif
    if (!_mount.moveByAngle(axisOf(axis), size, rate))
        return false;
    _goingHome = false;
    return true;
}

#endif
