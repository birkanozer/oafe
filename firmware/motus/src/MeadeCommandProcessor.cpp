#include "inc/Globals.hpp"
#include "../Configuration.hpp"
#include "Utility.hpp"
#include "LcdMenu.hpp"
#include "Mount.hpp"
#include "MeadeCommandProcessor.hpp"
#include "WifiControl.hpp"
#include "Gyro.hpp"
#include "core/meade/MeadeParser.hpp"
#if OAC_STM32
    #include "adapters/LoaderLink.hpp"
#endif
#if USE_LCD_UI == 1
    #include "adapters/LcdUi.hpp"
#endif

#include <stdarg.h>
#include <string.h>

#if USE_GPS == 1
bool gpsAqcuisitionComplete(int &indicator);  // defined in c72_menuHA_GPS.hpp
#endif

namespace meade = oat::core::meade;

MeadeCommandProcessor *MeadeCommandProcessor::_instance = nullptr;

const char *MeadeCommandProcessor::store(oat::core::meade::MeadeResponse &response)
{
    _response = response;
    return _response.c_str();
}

/////////////////////////////
// Create the processor
/////////////////////////////
MeadeCommandProcessor *MeadeCommandProcessor::createProcessor(Mount *mount, LcdMenu *lcdMenu)
{
    _instance = new MeadeCommandProcessor(mount, lcdMenu);
    return _instance;
}

/////////////////////////////
// Get the singleton
/////////////////////////////
MeadeCommandProcessor *MeadeCommandProcessor::instance()
{
    return _instance;
}

/////////////////////////////
// Constructor
/////////////////////////////
MeadeCommandProcessor::MeadeCommandProcessor(Mount *mount, LcdMenu *lcdMenu)
{
    _mount = mount;

    // In case of DISPLAY_TYPE_NONE mode, the lcdMenu is just an empty shell class to save having to null check everywhere
    _lcdMenu = lcdMenu;
}

/////////////////////////////
// INIT
/////////////////////////////
void MeadeCommandProcessor::onEnterSerialControl()
{
    inSerialControl = true;
    _lcdMenu->setCursor(0, 0);
    _lcdMenu->printMenu("Remote control");
    _lcdMenu->setCursor(0, 1);
    _lcdMenu->printMenu(">SELECT to quit");
}

/////////////////////////////
// GET INFO
/////////////////////////////
// ---- IMeadeGetHandlers callbacks ---------------------------------------

const char *MeadeCommandProcessor::onFirmwareVersion()
{
    return VERSION;
}

const char *MeadeCommandProcessor::onProductName()
{
#ifdef OAM
    return "OpenAstroMount";
#elif defined(OAE)
    return "OpenAstroExplorer";
#else
    return "OpenAstroTracker";
#endif
}

namespace
{
meade::RaCoordinate raFrom(const DayTime &t)
{
    return meade::RaCoordinate {
        static_cast<uint8_t>(t.getHours()),
        static_cast<uint8_t>(t.getMinutes()),
        static_cast<uint8_t>(t.getSeconds()),
    };
}

meade::DecCoordinate decFrom(const Declination &d)
{
    // The mount stores DEC as an axis coordinate (0 = pole above the mount);
    // Meade clients expect celestial declination. Apply the hemisphere
    // correction before splitting into components.
    int deg, min, sec;
    d.getCelestialDegrees(deg, min, sec);
    // getCelestialDegrees folds the sign into `deg`, where anything between 0
    // and -1 degrees comes back as +0. Read the sign off the undivided total.
    const long celestialSeconds = Declination::axisToCelestialSeconds(d.getTotalSeconds(), inNorthernHemisphere);
    return meade::DecCoordinate {
        static_cast<uint16_t>(deg < 0 ? -deg : deg),
        static_cast<uint8_t>(min),
        static_cast<uint8_t>(sec),
        celestialSeconds < 0,
    };
}

Declination decFromWire(meade::DecCoordinate const &d)
{
    // The parser keeps sign and magnitude apart, and they stay apart all the way
    // into the join. Flattening `negative` back into a signed degrees component
    // here would lose it again for "-00*30:00", which is the whole point of the
    // separate flag. celestialSecondsFrom is the declination counterpart of
    // siteSecondsFrom below.
    return Declination::fromCelestialSeconds(core::Declination::celestialSecondsFrom(d.degrees, d.minutes, d.seconds, d.negative));
}

// Signed arc-seconds for a magnitude/sign pair. The Latitude and Longitude
// constructors take signed degrees, which cannot express a site between 0 and
// -1 degree, so callers add this total to a zeroed coordinate instead.
long siteSecondsFrom(uint16_t degrees, uint8_t minutes, bool negative)
{
    const long seconds = ((static_cast<long>(degrees) * 60L) + minutes) * 60L;
    return negative ? -seconds : seconds;
}
}  // namespace

meade::RaCoordinate MeadeCommandProcessor::onCurrentRa()
{
#if OAC_STM32
    DayTime ra;
    Declination dec;
    _mount->skyPosition(ra, dec);  // m25: through the pointing model while it is on
    return raFrom(ra);
#else
    return raFrom(_mount->currentRA());
#endif
}

meade::RaCoordinate MeadeCommandProcessor::onTargetRa()
{
    return raFrom(_mount->targetRA());
}

meade::DecCoordinate MeadeCommandProcessor::onCurrentDec()
{
#if OAC_STM32
    DayTime ra;
    Declination dec;
    _mount->skyPosition(ra, dec);
    return decFrom(dec);
#else
    return decFrom(_mount->currentDEC());
#endif
}

meade::DecCoordinate MeadeCommandProcessor::onTargetDec()
{
    return decFrom(_mount->targetDEC());
}

const char *MeadeCommandProcessor::onMountStatus()
{
    _mountStatusScratch = _mount->getStatusString();
    return _mountStatusScratch.c_str();
}

bool MeadeCommandProcessor::onIsSlewing()
{
    return _mount->isSlewingRAorDEC();
}

bool MeadeCommandProcessor::onIsTracking()
{
    return _mount->isSlewingTRK();
}

bool MeadeCommandProcessor::onIsGuiding()
{
    return _mount->isGuiding();
}

meade::MeadeLatitude MeadeCommandProcessor::onSiteLatitude()
{
    const Latitude lat = _mount->latitude();
    // getHours() folds the sign into the degrees component, so a site between
    // 0 and -1 degrees reports as +0. Read the sign off the total instead.
    const int degrees = lat.getHours();
    return meade::MeadeLatitude {
        static_cast<uint16_t>(degrees < 0 ? -degrees : degrees),
        static_cast<uint8_t>(lat.getMinutes()),
        lat.getTotalSeconds() < 0,
    };
}

meade::MeadeLongitude MeadeCommandProcessor::onSiteLongitude()
{
    const Longitude lon = _mount->longitude();
    const int degrees   = lon.getHours();
    return meade::MeadeLongitude {
        static_cast<uint16_t>(degrees < 0 ? -degrees : degrees),
        static_cast<uint8_t>(lon.getMinutes()),
        lon.getTotalSeconds() < 0,
    };
}

int MeadeCommandProcessor::onUtcOffset()
{
    return -_mount->getLocalUtcOffset();
}

meade::MeadeLocalTime MeadeCommandProcessor::onLocalTime()
{
    DayTime time = _mount->getLocalTime();
    return meade::MeadeLocalTime {
        static_cast<uint8_t>(time.getHours()),
        static_cast<uint8_t>(time.getMinutes()),
        static_cast<uint8_t>(time.getSeconds()),
    };
}

meade::MeadeLocalDate MeadeCommandProcessor::onLocalDate()
{
    ::LocalDate d = _mount->getLocalDate();
    return meade::MeadeLocalDate {
        static_cast<uint8_t>(d.month),
        static_cast<uint8_t>(d.day),
        static_cast<uint16_t>(d.year),
    };
}

meade::MeadeClockFormat MeadeCommandProcessor::onClockFormat()
{
    return meade::MeadeClockFormat::Hours24;
}

meade::MeadeTrackingRate MeadeCommandProcessor::onTrackingRate()
{
    return meade::MeadeTrackingRate::Sidereal;
}

const char *MeadeCommandProcessor::onSiteName(uint8_t index)
{
    snprintf(_siteNameScratch, sizeof(_siteNameScratch), "OAT%u", static_cast<unsigned>(index));
    return _siteNameScratch;
}

/////////////////////////////
// GPS CONTROL
/////////////////////////////
bool MeadeCommandProcessor::onStartGpsAcquisition(const char *timeoutPayload)
{
#if USE_GPS == 1
    const unsigned long defaultTimeout = 2UL * 60UL * 1000UL;
    unsigned long timeoutLen           = defaultTimeout;
    if (timeoutPayload != nullptr && timeoutPayload[0] != '\0')
    {
        // Negative or unparsable keeps the default; anything longer is clamped to it.
        char *end         = nullptr;
        const long parsed = strtol(timeoutPayload, &end, 10);
        if (end != timeoutPayload && parsed >= 0)
        {
            timeoutLen = static_cast<unsigned long>(parsed) < defaultTimeout ? static_cast<unsigned long>(parsed) : defaultTimeout;
        }
    }
    unsigned long timeoutTime = millis() + timeoutLen;
    int indicator             = 0;
    while (millis() < timeoutTime)
    {
        if (gpsAqcuisitionComplete(indicator))
        {
            LOG(DEBUG_MEADE, "[MEADE]: GPS startup, GPS acquired");
            return true;
        }
    }
#else
    (void) timeoutPayload;
#endif
    LOG(DEBUG_MEADE, "[MEADE]: GPS startup, no GPS signal");
    return false;
}

/////////////////////////////
// SYNC CONTROL
/////////////////////////////
bool MeadeCommandProcessor::onSyncToTarget()
{
#if USE_LCD_UI == 1
    if (lcdUiSetupLock() != ::core::SetupLock::None)
        return false;  // the setup locks: FAIL#, the reason in :XU
#endif
    _mount->syncPosition(_mount->targetRA(), _mount->targetDEC());
#if USE_LCD_UI == 1
    lcdUiSyncedTo(_mount->targetRA().getTotalSeconds(),
                  ::core::Declination::axisToCelestialSeconds(_mount->targetDEC().getTotalSeconds(), inNorthernHemisphere));
#endif
    return true;
}

/////////////////////////////
// SET INFO
/////////////////////////////
bool MeadeCommandProcessor::onSetTargetDec(meade::DecCoordinate dec)
{
    _mount->targetDEC() = decFromWire(dec);
    LOG(DEBUG_MEADE, "[MEADE]: SetInfo: Received Target DEC: %s", _mount->targetDEC().ToString());
    return true;
}

bool MeadeCommandProcessor::onSetTargetRa(meade::RaCoordinate ra)
{
    _mount->targetRA().set(static_cast<int>(ra.hours), static_cast<int>(ra.minutes), static_cast<int>(ra.seconds));
    LOG(DEBUG_MEADE, "[MEADE]: SetInfo: Received Target RA: %s", _mount->targetRA().ToString());
    return true;
}

bool MeadeCommandProcessor::onSetLocalSiderealTime(meade::MeadeLocalTime lst)
{
    LOG(DEBUG_MEADE, "[MEADE]: SetInfo: Received LST: %u:%u:%u", lst.hours, lst.minutes, lst.seconds);
    _mount->setLST(DayTime(static_cast<int>(lst.hours), static_cast<int>(lst.minutes), static_cast<int>(lst.seconds)));
#if USE_LCD_UI == 1
    lcdUiSyncCleared();
#endif
    return true;
}

bool MeadeCommandProcessor::onSetHomePoint()
{
#if OAC_STM32
    _mount->setHomeHere();
    #if USE_LCD_UI == 1
    lcdUiSyncCleared();
    #endif
#else
    _mount->setHome(false);
#endif
    return true;
}

bool MeadeCommandProcessor::onSetHourAngle(uint8_t hours, uint8_t minutes)
{
    LOG(DEBUG_MEADE, "[MEADE]: SetInfo: Received HA: %u:%u:0", hours, minutes);
    _mount->setHA(DayTime(static_cast<int>(hours), static_cast<int>(minutes), 0));
#if USE_LCD_UI == 1
    lcdUiSyncCleared();
#endif
    return true;
}

bool MeadeCommandProcessor::onSyncCoordinates(meade::DecCoordinate dec, meade::RaCoordinate ra)
{
#if USE_LCD_UI == 1
    if (lcdUiSetupLock() != ::core::SetupLock::None)
        return false;  // the setup locks, as :CM: "0"
#endif
    Declination decValue = decFromWire(dec);
    DayTime raValue(static_cast<int>(ra.hours), static_cast<int>(ra.minutes), static_cast<int>(ra.seconds));
    _mount->syncPosition(raValue, decValue);
#if USE_LCD_UI == 1
    lcdUiSyncedTo(raValue.getTotalSeconds(), ::core::Declination::axisToCelestialSeconds(decValue.getTotalSeconds(), inNorthernHemisphere));
#endif
    return true;
}

bool MeadeCommandProcessor::onSetSiteLatitude(meade::MeadeLatitude lat)
{
    Latitude value;
    value.addSeconds(siteSecondsFrom(lat.degrees, lat.minutes, lat.negative));
    _mount->setLatitude(value);
    return true;
}

bool MeadeCommandProcessor::onSetSiteLongitude(meade::MeadeLongitude lon)
{
    Longitude value;
    value.addSeconds(siteSecondsFrom(lon.degrees, lon.minutes, lon.negative));
    _mount->setLongitude(value);
#if OAC_STM32
    _mount->applyPendingHomeReference();
    #if USE_LCD_UI == 1
    lcdUiSyncCleared();  // as the LCD's Setup: date, time, UTC offset and longitude drop a Sync (latitude does not)
    #endif
#endif
    return true;
}

bool MeadeCommandProcessor::onSetUtcOffset(int hours)
{
    // Wire value is the local-time offset from UTC; the mount stores the
    // inverse so that "local + offset = UTC".
    _mount->setLocalUtcOffset(-hours);
#if OAC_STM32
    _mount->applyPendingHomeReference();
    #if USE_LCD_UI == 1
    lcdUiSyncCleared();  // as the LCD's Setup: date, time, UTC offset and longitude drop a Sync (latitude does not)
    #endif
#endif
    return true;
}

bool MeadeCommandProcessor::onSetLocalTime(meade::MeadeLocalTime t)
{
    _mount->setLocalStartTime(DayTime(static_cast<int>(t.hours), static_cast<int>(t.minutes), static_cast<int>(t.seconds)));
#if OAC_STM32
    _mount->applyPendingHomeReference();
    #if USE_LCD_UI == 1
    lcdUiSyncCleared();  // as the LCD's Setup: date, time, UTC offset and longitude drop a Sync (latitude does not)
    #endif
#endif
    return true;
}

bool MeadeCommandProcessor::onSetLocalDate(meade::MeadeLocalDate d)
{
    _mount->setLocalStartDate(static_cast<int>(d.year), static_cast<int>(d.month), static_cast<int>(d.day));
#if OAC_STM32
    _mount->applyPendingHomeReference();
    #if USE_LCD_UI == 1
    lcdUiSyncCleared();  // as the LCD's Setup: date, time, UTC offset and longitude drop a Sync (latitude does not)
    #endif
#endif
    /*
    From https://www.astro.louisville.edu/software/xmtel/archive/xmtel-indi-6.0/xmtel-6.0l/support/lx200/CommandSet.html :
    SC: Calendar: If the date is valid 2 <string>s are returned, each string is 31 bytes long.
    The first is: "Updating planetary data#" followed by a second string of 30 spaces terminated by '#'
    */
    return true;
}

/////////////////////////////
// MOVEMENT
/////////////////////////////
/////////////////////////////
// HOME
/////////////////////////////
void MeadeCommandProcessor::onPark()
{
#if OAC_STM32
    #if USE_LCD_UI == 1
    if (!lcdUiHomeReady())
        return;  // Go home waits for home on every counted axis (silent, as always; the reason is in :XU)
    #endif
    // No park on the OAE: go home (the markers) and leave tracking off, like the LCD's Go home.
    _mount->stopSlewing(TRACKING);  // also when RA is already at home and no slew follows
    _mount->startSlewingToHome();
    _mount->suppressTrackingOnArrival();
    #if USE_LCD_UI == 1
    lcdUiGoingHome();
    #endif
#else
    _mount->park();
#endif
}

void MeadeCommandProcessor::onSlewToHome()
{
#if USE_LCD_UI == 1
    if (!lcdUiHomeReady())
        return;  // as :hP
#endif
    _mount->startSlewingToHome();
#if USE_LCD_UI == 1
    if (lcdUiSetupLock() != ::core::SetupLock::None)
        _mount->suppressTrackingOnArrival();  // :hF tracks on arrival, but tracking waits for the setup locks
    lcdUiGoingHome();
#endif
}

void MeadeCommandProcessor::onUnpark()
{
#if !OAC_STM32  // nothing is parked on the OAE; the parser still replies "1"
    _mount->startSlewing(TRACKING);
#endif
}

void MeadeCommandProcessor::onSetAzAltHome()
{
    _mount->setAZALTHome();
}

void MeadeCommandProcessor::onSetSlewRate(uint8_t rate)
{
    _mount->setSlewRate(static_cast<int>(rate));
}

bool MeadeCommandProcessor::onIsSlewingRaOrDec()
{
    return _mount->isSlewingRAorDEC();
}

/////////////////////////////
// EXTRA COMMANDS
/////////////////////////////
// ---- IMeadeExtraHandlers overrides ----------------------------------------

void MeadeCommandProcessor::onFactoryReset()
{
    _mount->clearConfiguration();
#if USE_LCD_UI == 1
    lcdUiReloadSettings();  // the LCD keeps its own copy of the Settings: it must not write it back
    lcdUiSyncCleared();
#endif
}

void MeadeCommandProcessor::onDriftAlignment(int duration)
{
#if SUPPORT_DRIFT_ALIGNMENT == 1
    _lcdMenu->setCursor(0, 0);
    _lcdMenu->printMenu(">Drift Alignment");
    _lcdMenu->setCursor(0, 1);
    _lcdMenu->printMenu("Pause 1.5s....");
    _mount->stopSlewing(ALL_DIRECTIONS | TRACKING);
    _mount->waitUntilStopped(ALL_DIRECTIONS);
    _mount->delay(1500);
    _lcdMenu->setCursor(0, 1);
    _lcdMenu->printMenu("Eastward pass...");
    _mount->runDriftAlignmentPhase(EAST, duration);
    _lcdMenu->setCursor(0, 1);
    _lcdMenu->printMenu("Pause 1.5s....");
    _mount->delay(1500);
    _lcdMenu->printMenu("Westward pass...");
    _mount->runDriftAlignmentPhase(WEST, duration);
    _lcdMenu->setCursor(0, 1);
    _lcdMenu->printMenu("Pause 1.5s....");
    _mount->delay(1500);
    _lcdMenu->printMenu("Reset _mount->..");
    _mount->runDriftAlignmentPhase(0, duration);
    _lcdMenu->setCursor(0, 1);
    _mount->startSlewing(TRACKING);
#else
    (void) duration;
#endif
}

float MeadeCommandProcessor::onGetRaStepsPerDegree()
{
    return _mount->getStepsPerDegree(RA_STEPS);
}
float MeadeCommandProcessor::onGetDecStepsPerDegree()
{
    return _mount->getStepsPerDegree(DEC_STEPS);
}
float MeadeCommandProcessor::onGetAltStepsPerDegree()
{
    return _mount->getStepsPerDegree(ALTITUDE_STEPS);
}
float MeadeCommandProcessor::onGetAzStepsPerDegree()
{
    return _mount->getStepsPerDegree(AZIMUTH_STEPS);
}

oat::core::meade::ExtraDecLimits MeadeCommandProcessor::onGetDecLimits()
{
    oat::core::meade::ExtraDecLimits lim;
    _mount->getDecLimitPositions(lim.lo, lim.hi);
    return lim;
}

float MeadeCommandProcessor::onGetTrackingSpeedCalibration()
{
    return _mount->getSpeedCalibration();
}
float MeadeCommandProcessor::onGetRemainingSafeTime()
{
    return _mount->checkRALimit();
}
float MeadeCommandProcessor::onGetTrackingSpeed()
{
    return _mount->getSpeed(TRACKING);
}
int MeadeCommandProcessor::onGetBacklashSteps()
{
#if OAC_STM32 && USE_LCD_UI == 1
    int v = 0;  // the RA backlash row (rabl): Motus's own backlash model, not upstream's RA overshoot
    lcdUiSettingGet(static_cast<uint8_t>(core::SettingId::RaBacklash), v);
    return v;
#else
    return _mount->getBacklashCorrection();
#endif
}
const char *MeadeCommandProcessor::onGetAutoHomingStates()
{
    _mountStatusScratch = _mount->getAutoHomingStates();
    return _mountStatusScratch.c_str();
}

oat::core::meade::ExtraAzAltPositions MeadeCommandProcessor::onGetAzAltPositions()
{
    oat::core::meade::ExtraAzAltPositions p;
    _mount->getAZALTPositions(p.az, p.alt);
    return p;
}

oat::core::meade::ExtraStepperCoords MeadeCommandProcessor::onGetTargetCoordinatePositions(float raCoord, float decCoord)
{
    oat::core::meade::ExtraStepperCoords pos;
    _mount->calculateStepperPositions(raCoord, decCoord, pos.raPos, pos.decPos);
    return pos;
}

const char *MeadeCommandProcessor::onGetStepperInfo()
{
    _mountStatusScratch = _mount->getStepperInfo();
    return _mountStatusScratch.c_str();
}
const char *MeadeCommandProcessor::onGetMountHardwareInfo()
{
    _mountStatusScratch = _mount->getMountHardwareInfo();
    return _mountStatusScratch.c_str();
}
const char *MeadeCommandProcessor::onGetLogBuffer()
{
    _mountStatusScratch = getLogBuffer();
    return _mountStatusScratch.c_str();
}
long MeadeCommandProcessor::onGetRaHomingOffset()
{
    return _mount->getHomingOffset(StepperAxis::RA_STEPS);
}
long MeadeCommandProcessor::onGetDecHomingOffset()
{
    return _mount->getHomingOffset(StepperAxis::DEC_STEPS);
}
bool MeadeCommandProcessor::onGetHemisphere()
{
    return inNorthernHemisphere;
}

oat::core::meade::ExtraHms MeadeCommandProcessor::onGetHourAngle()
{
    DayTime ha = _mount->calculateHa();
    oat::core::meade::ExtraHms t;
    t.hours   = ha.getHours();
    t.minutes = ha.getMinutes();
    t.seconds = ha.getSeconds();
    return t;
}

oat::core::meade::ExtraHms MeadeCommandProcessor::onGetLocalSiderealTime()
{
    DayTime lst = _mount->calculateLst();
    oat::core::meade::ExtraHms t;
    t.hours   = lst.getHours();
    t.minutes = lst.getMinutes();
    t.seconds = lst.getSeconds();
    return t;
}

const char *MeadeCommandProcessor::onGetNetworkStatus()
{
#if (WIFI_ENABLED == 1)
    _mountStatusScratch = wifiControl.getStatus();
    return _mountStatusScratch.c_str();
#else
    return "0,";
#endif
}

void MeadeCommandProcessor::onSetRaStepsPerDegree(float v)
{
    _mount->setStepsPerDegree(RA_STEPS, v);
}
void MeadeCommandProcessor::onSetDecStepsPerDegree(float v)
{
    _mount->setStepsPerDegree(DEC_STEPS, v);
}
void MeadeCommandProcessor::onSetAzStepsPerDegree(float v)
{
    _mount->setStepsPerDegree(AZIMUTH_STEPS, v);
}
void MeadeCommandProcessor::onSetAltStepsPerDegree(float v)
{
    _mount->setStepsPerDegree(ALTITUDE_STEPS, v);
}

void MeadeCommandProcessor::onSetDecLimitLower(bool havePayload, float value)
{
    if (havePayload)
    {
        _mount->setDecLimitPosition(false, value);
    }
    else
    {
        _mount->setDecLimitPosition(false);
    }
}
void MeadeCommandProcessor::onSetDecLimitUpper(bool havePayload, float value)
{
    if (havePayload)
    {
        _mount->setDecLimitPosition(true, value);
    }
    else
    {
        _mount->setDecLimitPosition(true);
    }
}
void MeadeCommandProcessor::onClearDecLimitLower()
{
    _mount->clearDecLimitPosition(false);
}
void MeadeCommandProcessor::onClearDecLimitUpper()
{
    _mount->clearDecLimitPosition(true);
}
void MeadeCommandProcessor::onSetTrackingSpeedCalibration(float v)
{
    _mount->setSpeedCalibration(v, true);
}
void MeadeCommandProcessor::onSetTrackingStepperPosition(long v)
{
    _mount->setTrackingStepperPos(v);
}
void MeadeCommandProcessor::onSetManualSlewMode(bool enable)
{
    _mount->setManualSlewMode(enable);
}
void MeadeCommandProcessor::onSetRaManualSpeed(float v)
{
    _mount->setSpeed(RA_STEPS, v);
}
void MeadeCommandProcessor::onSetDecManualSpeed(float v)
{
    _mount->setSpeed(DEC_STEPS, v);
}
void MeadeCommandProcessor::onSetBacklashCorrection(int v)
{
#if OAC_STM32 && USE_LCD_UI == 1
    lcdUiSettingSet(static_cast<uint8_t>(core::SettingId::RaBacklash), v);  // as :XCS of rabl (no reply either way)
#else
    _mount->setBacklashCorrection(v);
#endif
}
void MeadeCommandProcessor::onSetRaHomingOffset(long v)
{
    _mount->setHomingOffset(StepperAxis::RA_STEPS, static_cast<int>(v));
}
void MeadeCommandProcessor::onSetDecHomingOffset(long v)
{
    _mount->setHomingOffset(StepperAxis::DEC_STEPS, static_cast<int>(v));
}

bool MeadeCommandProcessor::onLevelIsAvailable()
{
#if USE_GYRO_LEVEL == 1
    return true;
#else
    return false;
#endif
}

oat::core::meade::ExtraPitchRoll MeadeCommandProcessor::onLevelGetReferenceAngles()
{
    oat::core::meade::ExtraPitchRoll pr;
#if USE_GYRO_LEVEL == 1
    pr.pitch = _mount->getPitchCalibrationAngle();
    pr.roll  = _mount->getRollCalibrationAngle();
#endif
    return pr;
}

oat::core::meade::ExtraPitchRoll MeadeCommandProcessor::onLevelGetCurrentAngles()
{
    oat::core::meade::ExtraPitchRoll pr;
#if USE_GYRO_LEVEL == 1
    auto angles = Gyro::getCurrentAngles();
    pr.pitch    = angles.pitchAngle;
    pr.roll     = angles.rollAngle;
#endif
    return pr;
}

float MeadeCommandProcessor::onLevelGetTemperature()
{
#if USE_GYRO_LEVEL == 1
    return Gyro::getCurrentTemperature();
#else
    return 0.0f;
#endif
}

void MeadeCommandProcessor::onLevelSetReferencePitch(float v)
{
#if USE_GYRO_LEVEL == 1
    _mount->setPitchCalibrationAngle(v);
#else
    (void) v;
#endif
}
void MeadeCommandProcessor::onLevelSetReferenceRoll(float v)
{
#if USE_GYRO_LEVEL == 1
    _mount->setRollCalibrationAngle(v);
#else
    (void) v;
#endif
}
void MeadeCommandProcessor::onLevelStartup()
{
#if USE_GYRO_LEVEL == 1
    Gyro::startup();
#endif
}
void MeadeCommandProcessor::onLevelShutdown()
{
#if USE_GYRO_LEVEL == 1
    Gyro::shutdown();
#endif
}

// :XN: Iris reports its WiFi (values already validated by the parser); shown on the LCD's Network page.
void MeadeCommandProcessor::onNetStatus(uint8_t mode, uint8_t clients, int8_t rssi)
{
#if USE_LCD_UI == 1
    ::core::NetStatus &n = lcdUiNet();
    n.mode               = mode;
    n.clients            = clients;
    n.rssi               = rssi;
    n.atMs               = millis();
    n.seen               = true;
#else
    (void) mode;
    (void) clients;
    (void) rssi;
#endif
}

void MeadeCommandProcessor::onNetIp(const uint8_t ip[4])
{
#if USE_LCD_UI == 1
    memcpy(lcdUiNet().ip, ip, sizeof lcdUiNet().ip);
#else
    (void) ip;
#endif
}

void MeadeCommandProcessor::onNetName(const char *ssid)
{
#if USE_LCD_UI == 1
    ::core::NetStatus &n = lcdUiNet();
    strncpy(n.ssid, ssid, sizeof n.ssid - 1);
    n.ssid[sizeof n.ssid - 1] = '\0';
#else
    (void) ssid;
#endif
}

uint8_t MeadeCommandProcessor::onNetOwnWifi()
{
#if USE_LCD_UI == 1
    return lcdUiOwnWifi();
#else
    return 0;  // Auto
#endif
}

// :XNS / :XNC: Iris's saved networks and update channel, and the LCD's orders for them (core/ui/UiProtocol.hpp).
void MeadeCommandProcessor::onNetSaved(unsigned tag, unsigned count, unsigned index, bool joined, const char *ssid)
{
#if USE_LCD_UI == 1
    ::core::netListEntry(lcdUiNet(), tag, count, index, joined, ssid, millis());
#else
    (void) tag, (void) count, (void) index, (void) joined, (void) ssid;
#endif
}

void MeadeCommandProcessor::onNetChannel(uint8_t channel, char *orders, size_t cap)
{
#if USE_LCD_UI == 1
    ::core::netReply(lcdUiNet(), channel, millis(), orders, cap);
#else
    IMeadeExtraHandlers::onNetChannel(channel, orders, cap);
#endif
}

// :XNV / :XNB: the firmware and the OAC loader (adapters/LoaderLink.cpp, docs/loader-protocol.md).
const char *MeadeCommandProcessor::onNetFirmware()
{
#if OAC_STM32
    return oacFirmwareInfo();
#else
    return "";
#endif
}

bool MeadeCommandProcessor::onNetLoader()
{
#if OAC_STM32
    bool idle = !_mount->isSlewingRAorDEC() && !_mount->isSlewingTRK() && !_mount->isGuiding() && !_mount->isFindingHome() &&
                !_mount->isParking();
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    idle = idle && !_mount->isRunningAZ();
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    idle = idle && !_mount->isRunningALT();
    #endif
    #if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    idle = idle && !_mount->isRunningFocus();
    #endif
    return idle && oacRequestLoader();
#else
    return false;
#endif
}

// :XU / :XC: the LCD's state and settings table (adapters/LcdUi.cpp; formats in docs/lx200-extensions.md).
const char *MeadeCommandProcessor::onUiState()
{
#if USE_LCD_UI == 1
    return lcdUiState();
#else
    return "";
#endif
}

uint8_t MeadeCommandProcessor::onSettingCount()
{
#if USE_LCD_UI == 1
    return static_cast<uint8_t>(::core::SettingId::Count);
#else
    return 0;
#endif
}

const char *MeadeCommandProcessor::onSettingRow(uint8_t id)
{
#if USE_LCD_UI == 1
    return lcdUiSettingRow(id);
#else
    (void) id;
    return "";
#endif
}

bool MeadeCommandProcessor::onSettingGet(uint8_t id, int &value)
{
#if USE_LCD_UI == 1
    return lcdUiSettingGet(id, value);
#else
    (void) id;
    (void) value;
    return false;
#endif
}

bool MeadeCommandProcessor::onSettingSet(uint8_t id, int value)
{
#if USE_LCD_UI == 1
    return lcdUiSettingSet(id, value);
#else
    (void) id;
    (void) value;
    return false;
#endif
}

const char *MeadeCommandProcessor::onAdjustSteps(uint8_t axis)
{
#if USE_LCD_UI == 1
    return lcdUiAdjustSteps(axis);
#else
    (void) axis;
    return "";
#endif
}

const char *MeadeCommandProcessor::onDriverResult(uint8_t axis)
{
#if MOUNT_DRIVER_CHECK
    static char body[24];  // "14,100,100,65535,255" is 20 characters
    if (::core::formatDriverResult(body, sizeof body, _mount->driverCheck(), axis) != 0)
        return body;
#else
    (void) axis;
#endif
    return "";
}

// :XK, the load check (core/LoadCheck.hpp): its baseline lives in the LCD's settings table.
bool MeadeCommandProcessor::onLoadStart(uint8_t mask)
{
#if USE_LCD_UI == 1
    return lcdUiLoadStart(mask);
#else
    return IMeadeExtraHandlers::onLoadStart(mask);
#endif
}

const char *MeadeCommandProcessor::onLoadResult()
{
#if USE_LCD_UI == 1
    return lcdUiLoadResult();
#else
    return "";
#endif
}

const char *MeadeCommandProcessor::onLoadProfile(uint8_t leg)
{
#if USE_LCD_UI == 1
    return lcdUiLoadProfile(leg);
#else
    return IMeadeExtraHandlers::onLoadProfile(leg);
#endif
}

bool MeadeCommandProcessor::onLoadSave()
{
#if USE_LCD_UI == 1
    return lcdUiLoadSave();
#else
    return false;
#endif
}

const char *MeadeCommandProcessor::onAngleList(uint8_t axis)
{
#if USE_LCD_UI == 1
    return lcdUiAngleList(axis);
#else
    (void) axis;
    return "";
#endif
}

bool MeadeCommandProcessor::onMoveAngle(uint8_t axis, long size, uint8_t rate)
{
#if USE_LCD_UI == 1
    return lcdUiMoveAngle(axis, size, rate);  // the LCD's own path: Focus on Iris becomes a :XNF order
#elif OAC_STM32
    static const StepperAxis axes[5] = {RA_STEPS, DEC_STEPS, AZIMUTH_STEPS, FOCUS_STEPS, ALTITUDE_STEPS};
    return axis < 5 && _mount->moveByAngle(axes[axis], size, rate);
#else
    (void) axis;
    (void) size;
    (void) rate;
    return false;
#endif
}

bool MeadeCommandProcessor::onHoldRun(uint8_t axis, int dir, uint8_t rate)
{
#if OAC_STM32
    return (axis == 2 || axis == 4) && _mount->holdRun(axis == 2 ? AZIMUTH_STEPS : ALTITUDE_STEPS, dir, rate);
#else
    (void) axis;
    (void) dir;
    (void) rate;
    return false;
#endif
}

// ---- Pointing model (:XP, m25; values already validated by the parser) ----

bool MeadeCommandProcessor::onPointingRaw(meade::ExtraPointingRaw &out)
{
#if OAC_STM32
    float raHours, decDeg;
    _mount->rawPosition(raHours, decDeg, out.flipped);
    out.raArcsec  = lroundf(raHours * 54000.0f) % 1296000L;  // hours to arcseconds, 24 h reads 0
    out.decArcsec = lroundf(decDeg * 3600.0f);
    out.epoch     = _mount->pointing().epoch();
    out.lstSec    = _mount->calculateLst().getTotalSeconds();
    return true;
#else
    (void) out;
    return false;
#endif
}

bool MeadeCommandProcessor::onPointingStage(uint8_t term, long arcsec)
{
#if OAC_STM32
    return _mount->pointing().stage(term, arcsec);
#else
    (void) term;
    (void) arcsec;
    return false;
#endif
}

bool MeadeCommandProcessor::onPointingActivate(unsigned epoch, uint8_t sides)
{
#if OAC_STM32
    return _mount->pointing().activate(static_cast<uint16_t>(epoch), sides);
#else
    (void) epoch;
    (void) sides;
    return false;
#endif
}

bool MeadeCommandProcessor::onPointingClear()
{
#if OAC_STM32
    _mount->pointing().clear();
    return true;
#else
    return false;
#endif
}

bool MeadeCommandProcessor::onPointingState(meade::ExtraPointingState &out)
{
#if OAC_STM32
    const core::PointingState &p = _mount->pointing();
    out.on                       = p.on();
    out.epoch                    = p.epoch();
    for (int k = 0; k < 6; ++k)
    {
        out.terms[k] = lroundf(p.terms().v[k]);
    }
    out.sides = p.sides();
    return true;
#else
    (void) out;
    return false;
#endif
}

void MeadeCommandProcessor::onHoldStop(uint8_t axis)
{
#if OAC_STM32
    if (axis == 2 || axis == 4)
        _mount->holdStop(axis == 2 ? AZIMUTH_STEPS : ALTITUDE_STEPS);
#else
    (void) axis;
#endif
}

const char *MeadeCommandProcessor::onHomeFromSolve(bool apply, long raSeconds, long decArcSec)
{
#if USE_LCD_UI == 1
    return lcdUiHomeFromSolve(apply, static_cast<int32_t>(raSeconds), static_cast<int32_t>(decArcSec));
#else
    (void) apply;
    (void) raSeconds;
    (void) decArcSec;
    return "0,0,0";
#endif
}

bool MeadeCommandProcessor::onSetHome(int axis)
{
#if USE_LCD_UI == 1
    return lcdUiSetHome(axis);
#else
    (void) axis;
    return false;
#endif
}

void MeadeCommandProcessor::onNetFocusZero()
{
#if OAC_STM32
    _mount->markHomeSet(1u << 3);  // Iris zeroed its focus for a client: Focus home set since boot
#endif
}

void MeadeCommandProcessor::onNetFocusUnzero()
{
#if OAC_STM32
    _mount->clearHomeSet(1u << 3);  // Iris restarted: its focus counter starts anywhere, Focus home not set
#endif
}

void MeadeCommandProcessor::onNetFocusScale(long perMmX10)
{
#if USE_LCD_UI == 1 && FOCUS_ON_IRIS == 1
    lcdUiFocus().setPerMm(static_cast<int32_t>(perMmX10));  // the LCD's Focus sizes in mm
#else
    (void) perMmX10;
#endif
}

void MeadeCommandProcessor::onNetFocus(long pos, bool moving, char *orders, size_t cap)
{
#if USE_LCD_UI == 1 && FOCUS_ON_IRIS == 1
    ::core::FocusLink &f = lcdUiFocus();
    f.report(static_cast<int32_t>(pos), moving, millis());
    f.take(orders, cap, millis());
#else
    (void) pos;
    (void) moving;
    strncpy(orders, "0", cap);  // the LCD drives no Iris focus: never any orders
#endif
}

/////////////////////////////
// QUIT
/////////////////////////////
void MeadeCommandProcessor::onStopAll()
{
    // :Q# stops all motors but remains in Control mode.
#if OAC_STM32
    const bool tracked = _mount->isTracking();  // before the stop (also under a guide pulse, which isSlewingTRK hides)
#endif
    _mount->stopSlewing(ALL_DIRECTIONS | TRACKING);
    _mount->stopSlewing(AZIMUTH_STEPS);
    _mount->stopSlewing(ALTITUDE_STEPS);
    _mount->stopSlewing(FOCUS_STEPS);
#if OAC_STM32
    _mount->lxStop(tracked);  // before the wait: it runs the arrival
#endif
    _mount->waitUntilAllStopped(2000);  // bounded: a motor that never reports stopped must not hang the command loop
}

void MeadeCommandProcessor::onStopDirectionalAll()
{
    _mount->stopSlewing(ALL_DIRECTIONS);
}

void MeadeCommandProcessor::onStopEast()
{
    _mount->stopSlewing(EAST);
}

void MeadeCommandProcessor::onStopWest()
{
    _mount->stopSlewing(WEST);
}

void MeadeCommandProcessor::onStopNorth()
{
    _mount->stopSlewing(NORTH);
}

void MeadeCommandProcessor::onStopSouth()
{
    _mount->stopSlewing(SOUTH);
}

void MeadeCommandProcessor::onQuitControlMode()
{
    // :Qq# does not stop motors, just leaves Control mode.
    inSerialControl = false;
    _lcdMenu->setCursor(0, 0);
    _lcdMenu->updateDisplay();
}

/////////////////////////////
// Set Slew Rates
/////////////////////////////
/////////////////////////////
// FOCUS COMMANDS
/////////////////////////////
void MeadeCommandProcessor::onFocusContinuousIn()
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus focusContinuousMove IN");
    _mount->focusContinuousMove(FOCUS_BACKWARD);
#endif
}

void MeadeCommandProcessor::onFocusContinuousOut()
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus focusContinuousMove OUT");
    _mount->focusContinuousMove(FOCUS_FORWARD);
#endif
}

void MeadeCommandProcessor::onFocusMoveBy(long steps)
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus move by %l steps", steps);
    _mount->focusMoveBy(steps);
#else
    (void) steps;
#endif
}

void MeadeCommandProcessor::onFocusSetSpeedByRate(int rate)
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus setSpeed %d", rate);
    _mount->focusSetSpeedByRate(rate);
#else
    (void) rate;
#endif
}

void MeadeCommandProcessor::onFocusStop()
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus stop");
    _mount->focusStop();
#endif
}

long MeadeCommandProcessor::onFocusGetPosition()
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus get stepperPosition");
    return _mount->focusGetStepperPosition();
#else
    return 0L;
#endif
}

bool MeadeCommandProcessor::onFocusIsAvailable()
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    return true;
#else
    return false;
#endif
}

void MeadeCommandProcessor::onFocusSetPosition(long steps)
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus set stepperPosition %d", steps);
    _mount->focusSetStepperPosition(steps);
#else
    (void) steps;
#endif
}

bool MeadeCommandProcessor::onFocusGetState()
{
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Focus isRunningFocus");
    return _mount->isRunningFocus();
#else
    return false;
#endif
}

// ---------------------------------------------------------------------------
// IMeadeMovementHandlers overrides — bridge the parser-side callbacks to
// `_mount`. Hardware-feature guards (AZ/ALT stepper presence, Hall-sensor
// auto-home) live here so the dispatcher stays hardware-agnostic.
// ---------------------------------------------------------------------------

namespace
{
byte toMountDirection(oat::core::meade::MoveDirection dir)
{
    switch (dir)
    {
        case oat::core::meade::MoveDirection::North:
            return NORTH;
        case oat::core::meade::MoveDirection::South:
            return SOUTH;
        case oat::core::meade::MoveDirection::West:
            return WEST;
        case oat::core::meade::MoveDirection::East:
        default:
            return EAST;
    }
}
}  // namespace

#if USE_LCD_UI == 1
static_assert(static_cast<int>(::core::GotoVerdict::Ok) == static_cast<int>(meade::MeadeGotoResult::Ok)
                  && static_cast<int>(::core::GotoVerdict::BelowMinAlt) == static_cast<int>(meade::MeadeGotoResult::BelowMinAlt)
                  && static_cast<int>(::core::GotoVerdict::NearSun) == static_cast<int>(meade::MeadeGotoResult::NearSun)
                  && static_cast<int>(::core::GotoVerdict::Invalid) == static_cast<int>(meade::MeadeGotoResult::Invalid)
                  && static_cast<int>(::core::GotoVerdict::NoClock) == static_cast<int>(meade::MeadeGotoResult::NoClock)
                  && static_cast<int>(::core::GotoVerdict::Fault) == static_cast<int>(meade::MeadeGotoResult::Fault)
                  && static_cast<int>(::core::GotoVerdict::NoSite) == static_cast<int>(meade::MeadeGotoResult::NoSite)
                  && static_cast<int>(::core::GotoVerdict::NoHome) == static_cast<int>(meade::MeadeGotoResult::NoHome),
              "GotoVerdict and MeadeGotoResult must match");
#endif

// :MS runs the LCD's GoTo checks (min altitude, Sun, date and time, fault) first: a refused GoTo moves nothing.
meade::MeadeGotoResult MeadeCommandProcessor::onStartSlewToTarget()
{
#if USE_LCD_UI == 1
    const int32_t ra  = _mount->targetRA().getTotalSeconds();
    const int32_t dec = ::core::Declination::axisToCelestialSeconds(_mount->targetDEC().getTotalSeconds(), inNorthernHemisphere);
    const ::core::GotoVerdict v = lcdUiGotoCheck(ra, dec);
    if (v != ::core::GotoVerdict::Ok)
    {
        LOG(DEBUG_MEADE, "[MEADE]: GoTo refused (%d)", static_cast<int>(v));
        return static_cast<meade::MeadeGotoResult>(v);
    }
    if (!_mount->startSlewingToTarget())
    {
        return meade::MeadeGotoResult::Invalid;  // the RA target past a ring end: "1Invalid target#"
    }
    lcdUiGotoStarted(ra, dec);
#elif OAC_STM32
    if (!_mount->startSlewingToTarget())
    {
        return meade::MeadeGotoResult::Invalid;  // the RA target past a ring end: "1Invalid target#"
    }
#else
    _mount->startSlewingToTarget();
#endif
    return meade::MeadeGotoResult::Ok;
}

bool MeadeCommandProcessor::onTrackingOn()
{
#if USE_LCD_UI == 1
    if (lcdUiSetupLock() != ::core::SetupLock::None)
        return false;  // the setup locks (date and time, site, home): "0", the reason in :XU
#endif
    _mount->startSlewing(TRACKING);
    return true;
}

void MeadeCommandProcessor::onTrackingOff()
{
    _mount->stopTracking();
}

void MeadeCommandProcessor::onGuidePulse(oat::core::meade::MoveDirection dir, int durationMs)
{
    _mount->guidePulse(toMountDirection(dir), durationMs);
}

void MeadeCommandProcessor::onMoveAzAltHome()
{
#if USE_LCD_UI == 1
    if (!lcdUiHomeReady())
        return;  // Go home waits for home (the reply stays "1": :MAA has no refusal form)
#endif
    LOG(DEBUG_MEADE, "[MEADE]: Move AZ and ALT to home");
    _mount->moveAZALTToHome();
}

void MeadeCommandProcessor::onMoveAzimuth(float arcMinutes)
{
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Move AZ by %f arcmins", arcMinutes);
    _mount->moveBy(AZIMUTH_STEPS, arcMinutes);
#else
    (void) arcMinutes;
#endif
}

void MeadeCommandProcessor::onMoveAltitude(float arcMinutes)
{
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    LOG(DEBUG_MEADE, "[MEADE]: Move ALT by %f arcmins", arcMinutes);
    _mount->moveBy(ALTITUDE_STEPS, arcMinutes);
#else
    (void) arcMinutes;
#endif
}

void MeadeCommandProcessor::onSlewEast()
{
    _mount->startSlewing(EAST);
}

void MeadeCommandProcessor::onSlewWest()
{
    _mount->startSlewing(WEST);
}

void MeadeCommandProcessor::onSlewNorth()
{
    _mount->startSlewing(NORTH);
}

void MeadeCommandProcessor::onSlewSouth()
{
    _mount->startSlewing(SOUTH);
}

bool MeadeCommandProcessor::onMoveStepper(oat::core::meade::MovementAxis axis, long steps)
{
    LOG(DEBUG_MEADE, "[MEADE]: MoveStepper: %l steps on axis %d", steps, static_cast<int>(axis));
    switch (axis)
    {
        case oat::core::meade::MovementAxis::Ra:
#if OAC_STM32
            if (!_mount->raStepMoveAllowed(steps))
            {
                LOG(DEBUG_MEADE, "[MEADE]: MoveStepper: RA past its limit, refused");
                return false;
            }
#endif
            _mount->moveStepperBy(RA_STEPS, steps);
            break;
        case oat::core::meade::MovementAxis::Dec:
            _mount->moveStepperBy(DEC_STEPS, steps);
            break;
        case oat::core::meade::MovementAxis::Azimuth:
#if OAC_STM32
            if (!_mount->azAltStepAllowed(AZIMUTH_STEPS, steps))
            {
                LOG(DEBUG_MEADE, "[MEADE]: MoveStepper: AZ past its limit, refused");
                return false;
            }
#endif
            _mount->moveStepperBy(AZIMUTH_STEPS, steps);
            break;
        case oat::core::meade::MovementAxis::Altitude:
#if OAC_STM32
            if (!_mount->azAltStepAllowed(ALTITUDE_STEPS, steps))
            {
                LOG(DEBUG_MEADE, "[MEADE]: MoveStepper: ALT past its limit, refused");
                return false;
            }
#endif
            _mount->moveStepperBy(ALTITUDE_STEPS, steps);
            break;
        case oat::core::meade::MovementAxis::Focus:
            _mount->moveStepperBy(FOCUS_STEPS, steps);
            break;
    }
    return true;
}

bool MeadeCommandProcessor::onHomeRa(int direction, const char *distancePayload)
{
#if USE_HALL_SENSOR_RA_AUTOHOME == 1
    int distance = RA_HOMING_SENSOR_SEARCH_DEGREES;
    if (distancePayload != nullptr && distancePayload[0] != '\0')
    {
        distance = clamp(static_cast<int>(strtol(distancePayload, nullptr, 10)), 5, 75);
        LOG(DEBUG_MEADE, "[MEADE]: RA AutoHome by %dh", distance);
    }
    return _mount->findHomeByHallSensor(StepperAxis::RA_STEPS, direction, distance);
#else
    (void) direction;
    (void) distancePayload;
    return false;
#endif
}

bool MeadeCommandProcessor::onHomeDec(int direction, const char *distancePayload)
{
#if USE_HALL_SENSOR_DEC_AUTOHOME == 1
    int distance = DEC_HOMING_SENSOR_SEARCH_DEGREES;
    if (distancePayload != nullptr && distancePayload[0] != '\0')
    {
        distance = clamp(static_cast<int>(strtol(distancePayload, nullptr, 10)), 5, 75);
        LOG(DEBUG_MEADE, "[MEADE]: DEC AutoHome by %dh", distance);
    }
    return _mount->findHomeByHallSensor(StepperAxis::DEC_STEPS, direction, distance);
#else
    (void) direction;
    (void) distancePayload;
    return false;
#endif
}

const char *MeadeCommandProcessor::processCommand(String inCmd)
{
    LOG(DEBUG_MEADE, "[MEADE]: Received command   '%s'", inCmd.c_str());
    _mount->commandReceived();
#if OAC_STM32 && USE_LCD_UI == 1
    if (const char *refused = lcdUiRefusal(inCmd.c_str()))
        return refused;  // a move started on the LCD runs: LX200 moves wait (every STOP passes)
#endif
    meade::dispatchMeadeCommand(_response, inCmd.c_str(), *this);
    return _response.c_str();
}
