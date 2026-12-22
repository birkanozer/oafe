#pragma once

// Every Meade handler (IMeadeHandlers), each call recorded by name in order; refusing defaults (false, 0, "", {}).
// For tests that go through the real dispatchMeadeCommand.

#include <string>
#include <vector>

#include "core/meade/MeadeParser.hpp"

namespace oat
{
namespace core
{
namespace meade
{
class RecordingMeadeHandlers : public IMeadeHandlers
{
  public:
    std::vector<std::string> calls;

    const char *onFirmwareVersion() override
    {
        rec("onFirmwareVersion");
        return "";
    }
    const char *onProductName() override
    {
        rec("onProductName");
        return "";
    }
    RaCoordinate onCurrentRa() override
    {
        rec("onCurrentRa");
        return {};
    }
    RaCoordinate onTargetRa() override
    {
        rec("onTargetRa");
        return {};
    }
    DecCoordinate onCurrentDec() override
    {
        rec("onCurrentDec");
        return {};
    }
    DecCoordinate onTargetDec() override
    {
        rec("onTargetDec");
        return {};
    }
    const char *onMountStatus() override
    {
        rec("onMountStatus");
        return "";
    }
    bool onIsSlewing() override
    {
        rec("onIsSlewing");
        return {};
    }
    bool onIsTracking() override
    {
        rec("onIsTracking");
        return {};
    }
    bool onIsGuiding() override
    {
        rec("onIsGuiding");
        return {};
    }
    MeadeLatitude onSiteLatitude() override
    {
        rec("onSiteLatitude");
        return {};
    }
    MeadeLongitude onSiteLongitude() override
    {
        rec("onSiteLongitude");
        return {};
    }
    int onUtcOffset() override
    {
        rec("onUtcOffset");
        return {};
    }
    MeadeLocalTime onLocalTime() override
    {
        rec("onLocalTime");
        return {};
    }
    MeadeLocalDate onLocalDate() override
    {
        rec("onLocalDate");
        return {};
    }
    MeadeClockFormat onClockFormat() override
    {
        rec("onClockFormat");
        return {};
    }
    MeadeTrackingRate onTrackingRate() override
    {
        rec("onTrackingRate");
        return {};
    }
    const char *onSiteName(uint8_t) override
    {
        rec("onSiteName");
        return "";
    }
    bool onSetTargetDec(DecCoordinate) override
    {
        rec("onSetTargetDec");
        return {};
    }
    bool onSetTargetRa(RaCoordinate) override
    {
        rec("onSetTargetRa");
        return {};
    }
    bool onSetLocalSiderealTime(MeadeLocalTime) override
    {
        rec("onSetLocalSiderealTime");
        return {};
    }
    bool onSetHomePoint() override
    {
        rec("onSetHomePoint");
        return {};
    }
    bool onSetHourAngle(uint8_t, uint8_t) override
    {
        rec("onSetHourAngle");
        return {};
    }
    bool onSyncCoordinates(DecCoordinate, RaCoordinate) override
    {
        rec("onSyncCoordinates");
        return {};
    }
    bool onSetSiteLatitude(MeadeLatitude) override
    {
        rec("onSetSiteLatitude");
        return {};
    }
    bool onSetSiteLongitude(MeadeLongitude) override
    {
        rec("onSetSiteLongitude");
        return {};
    }
    bool onSetUtcOffset(int) override
    {
        rec("onSetUtcOffset");
        return {};
    }
    bool onSetLocalTime(MeadeLocalTime) override
    {
        rec("onSetLocalTime");
        return {};
    }
    bool onSetLocalDate(MeadeLocalDate) override
    {
        rec("onSetLocalDate");
        return {};
    }
    void onStopAll() override
    {
        rec("onStopAll");
    }
    void onStopDirectionalAll() override
    {
        rec("onStopDirectionalAll");
    }
    void onStopEast() override
    {
        rec("onStopEast");
    }
    void onStopWest() override
    {
        rec("onStopWest");
    }
    void onStopNorth() override
    {
        rec("onStopNorth");
    }
    void onStopSouth() override
    {
        rec("onStopSouth");
    }
    void onQuitControlMode() override
    {
        rec("onQuitControlMode");
    }
    bool onIsSlewingRaOrDec() override
    {
        rec("onIsSlewingRaOrDec");
        return {};
    }
    void onEnterSerialControl() override
    {
        rec("onEnterSerialControl");
    }
    bool onSyncToTarget() override
    {
        rec("onSyncToTarget");
        return {};
    }
    void onPark() override
    {
        rec("onPark");
    }
    void onSlewToHome() override
    {
        rec("onSlewToHome");
    }
    void onUnpark() override
    {
        rec("onUnpark");
    }
    void onSetAzAltHome() override
    {
        rec("onSetAzAltHome");
    }
    void onSetSlewRate(uint8_t) override
    {
        rec("onSetSlewRate");
    }
    bool onStartGpsAcquisition(const char *) override
    {
        rec("onStartGpsAcquisition");
        return {};
    }
    void onFocusContinuousIn() override
    {
        rec("onFocusContinuousIn");
    }
    void onFocusContinuousOut() override
    {
        rec("onFocusContinuousOut");
    }
    void onFocusMoveBy(long) override
    {
        rec("onFocusMoveBy");
    }
    void onFocusSetSpeedByRate(int) override
    {
        rec("onFocusSetSpeedByRate");
    }
    void onFocusStop() override
    {
        rec("onFocusStop");
    }
    long onFocusGetPosition() override
    {
        rec("onFocusGetPosition");
        return {};
    }
    bool onFocusIsAvailable() override
    {
        rec("onFocusIsAvailable");
        return {};
    }
    void onFocusSetPosition(long) override
    {
        rec("onFocusSetPosition");
    }
    bool onFocusGetState() override
    {
        rec("onFocusGetState");
        return {};
    }
    MeadeGotoResult onStartSlewToTarget() override
    {
        rec("onStartSlewToTarget");
        return MeadeGotoResult::Invalid;  // refused: "1<reason>#", the form the gate's "1LCD in use#" keeps
    }
    bool onTrackingOn() override
    {
        rec("onTrackingOn");
        return {};
    }
    void onTrackingOff() override
    {
        rec("onTrackingOff");
    }
    void onGuidePulse(MoveDirection, int) override
    {
        rec("onGuidePulse");
    }
    void onMoveAzAltHome() override
    {
        rec("onMoveAzAltHome");
    }
    void onMoveAzimuth(float) override
    {
        rec("onMoveAzimuth");
    }
    void onMoveAltitude(float) override
    {
        rec("onMoveAltitude");
    }
    void onSlewEast() override
    {
        rec("onSlewEast");
    }
    void onSlewWest() override
    {
        rec("onSlewWest");
    }
    void onSlewNorth() override
    {
        rec("onSlewNorth");
    }
    void onSlewSouth() override
    {
        rec("onSlewSouth");
    }
    bool onMoveStepper(MovementAxis, long) override
    {
        rec("onMoveStepper");
        return {};
    }
    bool onHomeRa(int, const char *) override
    {
        rec("onHomeRa");
        return {};
    }
    bool onHomeDec(int, const char *) override
    {
        rec("onHomeDec");
        return {};
    }
    void onFactoryReset() override
    {
        rec("onFactoryReset");
    }
    void onDriftAlignment(int) override
    {
        rec("onDriftAlignment");
    }
    float onGetRaStepsPerDegree() override
    {
        rec("onGetRaStepsPerDegree");
        return {};
    }
    float onGetDecStepsPerDegree() override
    {
        rec("onGetDecStepsPerDegree");
        return {};
    }
    float onGetAltStepsPerDegree() override
    {
        rec("onGetAltStepsPerDegree");
        return {};
    }
    float onGetAzStepsPerDegree() override
    {
        rec("onGetAzStepsPerDegree");
        return {};
    }
    ExtraDecLimits onGetDecLimits() override
    {
        rec("onGetDecLimits");
        return {};
    }
    float onGetTrackingSpeedCalibration() override
    {
        rec("onGetTrackingSpeedCalibration");
        return {};
    }
    float onGetRemainingSafeTime() override
    {
        rec("onGetRemainingSafeTime");
        return {};
    }
    float onGetTrackingSpeed() override
    {
        rec("onGetTrackingSpeed");
        return {};
    }
    int onGetBacklashSteps() override
    {
        rec("onGetBacklashSteps");
        return {};
    }
    const char *onGetAutoHomingStates() override
    {
        rec("onGetAutoHomingStates");
        return "";
    }
    ExtraAzAltPositions onGetAzAltPositions() override
    {
        rec("onGetAzAltPositions");
        return {};
    }
    ExtraStepperCoords onGetTargetCoordinatePositions(float, float) override
    {
        rec("onGetTargetCoordinatePositions");
        return {};
    }
    const char *onGetStepperInfo() override
    {
        rec("onGetStepperInfo");
        return "";
    }
    const char *onGetMountHardwareInfo() override
    {
        rec("onGetMountHardwareInfo");
        return "";
    }
    const char *onGetLogBuffer() override
    {
        rec("onGetLogBuffer");
        return "";
    }
    long onGetRaHomingOffset() override
    {
        rec("onGetRaHomingOffset");
        return {};
    }
    long onGetDecHomingOffset() override
    {
        rec("onGetDecHomingOffset");
        return {};
    }
    bool onGetHemisphere() override
    {
        rec("onGetHemisphere");
        return {};
    }
    ExtraHms onGetHourAngle() override
    {
        rec("onGetHourAngle");
        return {};
    }
    ExtraHms onGetLocalSiderealTime() override
    {
        rec("onGetLocalSiderealTime");
        return {};
    }
    const char *onGetNetworkStatus() override
    {
        rec("onGetNetworkStatus");
        return "";
    }
    void onSetRaStepsPerDegree(float) override
    {
        rec("onSetRaStepsPerDegree");
    }
    void onSetDecStepsPerDegree(float) override
    {
        rec("onSetDecStepsPerDegree");
    }
    void onSetAzStepsPerDegree(float) override
    {
        rec("onSetAzStepsPerDegree");
    }
    void onSetAltStepsPerDegree(float) override
    {
        rec("onSetAltStepsPerDegree");
    }
    void onSetDecLimitLower(bool, float) override
    {
        rec("onSetDecLimitLower");
    }
    void onSetDecLimitUpper(bool, float) override
    {
        rec("onSetDecLimitUpper");
    }
    void onClearDecLimitLower() override
    {
        rec("onClearDecLimitLower");
    }
    void onClearDecLimitUpper() override
    {
        rec("onClearDecLimitUpper");
    }
    void onSetTrackingSpeedCalibration(float) override
    {
        rec("onSetTrackingSpeedCalibration");
    }
    void onSetTrackingStepperPosition(long) override
    {
        rec("onSetTrackingStepperPosition");
    }
    void onSetManualSlewMode(bool) override
    {
        rec("onSetManualSlewMode");
    }
    void onSetRaManualSpeed(float) override
    {
        rec("onSetRaManualSpeed");
    }
    void onSetDecManualSpeed(float) override
    {
        rec("onSetDecManualSpeed");
    }
    void onSetBacklashCorrection(int) override
    {
        rec("onSetBacklashCorrection");
    }
    void onSetRaHomingOffset(long) override
    {
        rec("onSetRaHomingOffset");
    }
    void onSetDecHomingOffset(long) override
    {
        rec("onSetDecHomingOffset");
    }
    bool onLevelIsAvailable() override
    {
        rec("onLevelIsAvailable");
        return {};
    }
    ExtraPitchRoll onLevelGetReferenceAngles() override
    {
        rec("onLevelGetReferenceAngles");
        return {};
    }
    ExtraPitchRoll onLevelGetCurrentAngles() override
    {
        rec("onLevelGetCurrentAngles");
        return {};
    }
    float onLevelGetTemperature() override
    {
        rec("onLevelGetTemperature");
        return {};
    }
    void onLevelSetReferencePitch(float) override
    {
        rec("onLevelSetReferencePitch");
    }
    void onLevelSetReferenceRoll(float) override
    {
        rec("onLevelSetReferenceRoll");
    }
    void onLevelStartup() override
    {
        rec("onLevelStartup");
    }
    void onLevelShutdown() override
    {
        rec("onLevelShutdown");
    }
    void onNetStatus(uint8_t, uint8_t, int8_t) override
    {
        rec("onNetStatus");
    }
    void onNetIp(const uint8_t[4]) override
    {
        rec("onNetIp");
    }
    void onNetName(const char *) override
    {
        rec("onNetName");
    }
    uint8_t onNetOwnWifi() override
    {
        rec("onNetOwnWifi");
        return {};
    }
    void onNetFocus(long, bool, char *orders, size_t cap) override
    {
        rec("onNetFocus");
        if (cap)
            orders[0] = '\0';
    }
    const char *onNetFirmware() override
    {
        rec("onNetFirmware");
        return "";
    }
    void onNetFocusZero() override
    {
        rec("onNetFocusZero");
    }
    void onNetFocusUnzero() override
    {
        rec("onNetFocusUnzero");
    }
    void onNetFocusScale(long) override
    {
        rec("onNetFocusScale");
    }
    void onNetSaved(unsigned, unsigned, unsigned, bool, const char *) override
    {
        rec("onNetSaved");
    }
    void onNetChannel(uint8_t channel, char *orders, size_t cap) override
    {
        rec("onNetChannel");
        if (cap >= 2)
        {
            orders[0] = static_cast<char>('0' + channel);
            orders[1] = '\0';
        }
    }
    void onHoldStop(uint8_t) override
    {
        rec("onHoldStop");
    }
    bool onNetLoader() override
    {
        rec("onNetLoader");
        return {};
    }
    const char *onUiState() override
    {
        rec("onUiState");
        return "";
    }
    uint8_t onSettingCount() override
    {
        rec("onSettingCount");
        return {};
    }
    const char *onSettingRow(uint8_t) override
    {
        rec("onSettingRow");
        return "";
    }
    bool onSettingGet(uint8_t, int &) override
    {
        rec("onSettingGet");
        return {};
    }
    bool onSettingSet(uint8_t, int) override
    {
        rec("onSettingSet");
        return {};
    }
    const char *onAdjustSteps(uint8_t) override
    {
        rec("onAdjustSteps");
        return "";
    }
    bool onLoadStart(uint8_t) override
    {
        rec("onLoadStart");
        return false;
    }
    const char *onLoadResult() override
    {
        rec("onLoadResult");
        return "";
    }
    const char *onLoadProfile(uint8_t) override
    {
        rec("onLoadProfile");
        return "";
    }
    bool onLoadSave() override
    {
        rec("onLoadSave");
        return true;
    }
    const char *onDriverResult(uint8_t) override
    {
        rec("onDriverResult");
        return "";
    }
    const char *onAngleList(uint8_t) override
    {
        rec("onAngleList");
        return "";
    }
    bool onMoveAngle(uint8_t, long, uint8_t) override
    {
        rec("onMoveAngle");
        return {};
    }
    bool onHoldRun(uint8_t, int, uint8_t) override
    {
        rec("onHoldRun");
        return {};
    }
    const char *onHomeFromSolve(bool, long, long) override
    {
        rec("onHomeFromSolve");
        return "";
    }
    bool onSetHome(int) override
    {
        rec("onSetHome");
        return {};
    }

  private:
    void rec(const char *name)
    {
        calls.push_back(name);
    }
};

}  // namespace meade
}  // namespace core
}  // namespace oat
