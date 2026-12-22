// Wire-byte tests for the Meade Extra dispatcher (`handleMeadeExtra`).
//
// Covers representative `:X...` sub-commands across the five family branches:
//   - FactoryReset    (`:XFR`)             → "1#"
//   - DriftAlignment  (`:XD<duration>`)    → "" (no-op on the dispatcher level)
//   - Get-leaves      (`:XG...`)           → diverse tag shapes
//   - Set-leaves      (`:XS...`)           → "" with side-effects on handler
//   - Level-leaves    (`:XL...`)           → SetSuccess / pair / fallback (upstream's gyro only)
//
// Compile-time hardware guards live in the overrides; the dispatcher itself
// is hardware-agnostic and exercised directly here via a fake handler.

#include <gtest/gtest.h>
#include <string>

#include "core/PointingState.hpp"
#include "core/meade/MeadeParser.hpp"

namespace meade = oat::core::meade;

namespace
{

class FakeExtra : public meade::IMeadeExtraHandlers
{
  public:
    // Captured calls
    bool factoryResetCalled = false;
    bool driftCalled        = false;
    int driftDuration       = 0;
    bool getDecLimitsCalled = false;
    bool levelAvailable     = true;
    bool startupCalled      = false;
    bool shutdownCalled     = false;
    int manualRaCalls       = 0;
    int manualDecCalls      = 0;
    float manualSpeed       = -1.0f;

    // Returned values
    float raSpd  = 100.5f;
    float decSpd = 200.25f;
    float altSpd = 12.5f;
    float azSpd  = 13.5f;
    meade::ExtraDecLimits decLimits {-30.5f, 45.5f};
    float speedCalibration     = 1.00125f;
    float remainingSafeTime    = 3.5f;
    float trackingSpeed        = 0.0041667f;
    int backlash               = 7;
    const char *autoHomeStates = "RA:Idle,DEC:Idle";
    meade::ExtraAzAltPositions azalt {123L, 456L};
    meade::ExtraStepperCoords targetCoords {1000L, 2000L};
    const char *stepperInfo  = "RA:TMC,DEC:TMC";
    const char *hardwareInfo = "MEGA,RAMPS";
    const char *logBuffer    = "abc";
    long raHomeOff           = -10L;
    long decHomeOff          = 20L;
    bool northern            = true;
    meade::ExtraHms hourAngle {3, 4, 5};
    meade::ExtraHms lst {6, 7, 8};
    const char *networkStatus = "WL,OAT,192.168.1.10";
    meade::ExtraPitchRoll refAngles {1.1f, 2.2f};
    meade::ExtraPitchRoll curAngles {3.3f, 4.4f};
    float gyroTemperature = 22.5f;

    // Captured Set arguments
    float setRaSpd             = 0.0f;
    float setDecSpd            = 0.0f;
    bool decLimitLowerPayload  = false;
    float decLimitLowerVal     = 0.0f;
    bool clearLowerCalled      = false;
    bool clearUpperCalled      = false;
    long setTrackingStepperPos = 0;
    bool setManualSlew         = false;
    int setBacklash            = 0;
    long setRaHomingOffset     = 0L;

    void onFactoryReset() override
    {
        factoryResetCalled = true;
    }
    void onDriftAlignment(int duration) override
    {
        driftCalled   = true;
        driftDuration = duration;
    }
    float onGetRaStepsPerDegree() override
    {
        return raSpd;
    }
    float onGetDecStepsPerDegree() override
    {
        return decSpd;
    }
    float onGetAltStepsPerDegree() override
    {
        return altSpd;
    }
    float onGetAzStepsPerDegree() override
    {
        return azSpd;
    }
    meade::ExtraDecLimits onGetDecLimits() override
    {
        getDecLimitsCalled = true;
        return decLimits;
    }
    float onGetTrackingSpeedCalibration() override
    {
        return speedCalibration;
    }
    float onGetRemainingSafeTime() override
    {
        return remainingSafeTime;
    }
    float onGetTrackingSpeed() override
    {
        return trackingSpeed;
    }
    int onGetBacklashSteps() override
    {
        return backlash;
    }
    const char *onGetAutoHomingStates() override
    {
        return autoHomeStates;
    }
    meade::ExtraAzAltPositions onGetAzAltPositions() override
    {
        return azalt;
    }
    meade::ExtraStepperCoords onGetTargetCoordinatePositions(float, float) override
    {
        return targetCoords;
    }
    const char *onGetStepperInfo() override
    {
        return stepperInfo;
    }
    const char *onGetMountHardwareInfo() override
    {
        return hardwareInfo;
    }
    const char *onGetLogBuffer() override
    {
        return logBuffer;
    }
    long onGetRaHomingOffset() override
    {
        return raHomeOff;
    }
    long onGetDecHomingOffset() override
    {
        return decHomeOff;
    }
    bool onGetHemisphere() override
    {
        return northern;
    }
    meade::ExtraHms onGetHourAngle() override
    {
        return hourAngle;
    }
    meade::ExtraHms onGetLocalSiderealTime() override
    {
        return lst;
    }
    const char *onGetNetworkStatus() override
    {
        return networkStatus;
    }

    void onSetRaStepsPerDegree(float v) override
    {
        setRaSpd = v;
    }
    void onSetDecStepsPerDegree(float v) override
    {
        setDecSpd = v;
    }
    void onSetAzStepsPerDegree(float) override
    {
    }
    void onSetAltStepsPerDegree(float) override
    {
    }
    void onSetDecLimitLower(bool havePayload, float value) override
    {
        decLimitLowerPayload = havePayload;
        decLimitLowerVal     = value;
    }
    void onSetDecLimitUpper(bool, float) override
    {
    }
    void onClearDecLimitLower() override
    {
        clearLowerCalled = true;
    }
    void onClearDecLimitUpper() override
    {
        clearUpperCalled = true;
    }
    void onSetTrackingSpeedCalibration(float) override
    {
    }
    void onSetTrackingStepperPosition(long v) override
    {
        setTrackingStepperPos = v;
    }
    void onSetManualSlewMode(bool enable) override
    {
        setManualSlew = enable;
    }
    void onSetRaManualSpeed(float v) override
    {
        ++manualRaCalls;
        manualSpeed = v;
    }
    void onSetDecManualSpeed(float v) override
    {
        ++manualDecCalls;
        manualSpeed = v;
    }
    void onSetBacklashCorrection(int v) override
    {
        setBacklash = v;
    }
    void onSetRaHomingOffset(long v) override
    {
        setRaHomingOffset = v;
    }
    void onSetDecHomingOffset(long) override
    {
    }

    bool onLevelIsAvailable() override
    {
        return levelAvailable;
    }
    meade::ExtraPitchRoll onLevelGetReferenceAngles() override
    {
        return refAngles;
    }
    meade::ExtraPitchRoll onLevelGetCurrentAngles() override
    {
        return curAngles;
    }
    float onLevelGetTemperature() override
    {
        return gyroTemperature;
    }
    void onLevelSetReferencePitch(float) override
    {
    }
    void onLevelSetReferenceRoll(float) override
    {
    }
    void onLevelStartup() override
    {
        startupCalled = true;
    }
    void onLevelShutdown() override
    {
        shutdownCalled = true;
    }

    // Network leaves (:XN): captured values, -1 = not called
    int netMode    = -1;
    int netClients = -1;
    int netRssi    = 1;
    int netIp[4]   = {-1, -1, -1, -1};
    std::string netName;
    bool netNameCalled = false;
    uint8_t ownWifi    = 2;

    void onNetStatus(uint8_t mode, uint8_t clients, int8_t rssi) override
    {
        netMode    = mode;
        netClients = clients;
        netRssi    = rssi;
    }
    void onNetIp(const uint8_t ip[4]) override
    {
        for (int i = 0; i < 4; ++i)
            netIp[i] = ip[i];
    }
    void onNetName(const char *ssid) override
    {
        netName       = ssid;
        netNameCalled = true;
    }
    uint8_t onNetOwnWifi() override
    {
        return ownWifi;
    }
    std::string firmware = "0.16.0,3001,O,1";
    bool loaderOk        = false;
    int loaderAsked      = 0;
    const char *onNetFirmware() override
    {
        return firmware.c_str();
    }
    bool onNetLoader() override
    {
        ++loaderAsked;
        return loaderOk;
    }
    int holdStops = 0, holdStopAxis = -1;
    void onHoldStop(uint8_t axis) override
    {
        ++holdStops;
        holdStopAxis = axis;
    }
    int saved = 0;
    unsigned savedTag = 0, savedCount = 0, savedIndex = 0;
    bool savedJoined = false;
    std::string savedName;
    void onNetSaved(unsigned tag, unsigned count, unsigned index, bool joined, const char *ssid) override
    {
        ++saved;
        savedTag = tag, savedCount = count, savedIndex = index, savedJoined = joined, savedName = ssid;
    }
    int channel = -1;
    std::string netOrders = "1J2042";
    void onNetChannel(uint8_t c, char *out, size_t cap) override
    {
        channel = c;
        snprintf(out, cap, "%s", netOrders.c_str());
    }

    // Load check (:XK, m20)
    int loadMask = 0, loadLeg = -1, loadSaves = 0;
    bool loadOk = true;
    bool onLoadStart(uint8_t mask) override
    {
        loadMask = mask;
        return loadOk;
    }
    const char *onLoadResult() override
    {
        return "0,0,,,,,,0,0,0,0,,,,";
    }
    const char *onLoadProfile(uint8_t leg) override
    {
        loadLeg = leg;
        return "0,0,FF";
    }
    bool onLoadSave() override
    {
        ++loadSaves;
        return loadOk;
    }

    // Pointing model (:XP, m25): the real state behind the handlers, as MeadeCommandProcessor wires it
    core::PointingState pm;
    int pmCalls = 0;  // handler calls that reached the state
    bool onPointingRaw(meade::ExtraPointingRaw &out) override
    {
        out.raArcsec  = 1295999;
        out.decArcsec = -324000;
        out.flipped   = true;
        out.epoch     = pm.epoch();
        out.lstSec    = 86399;
        return true;
    }
    bool onPointingStage(uint8_t term, long arcsec) override
    {
        ++pmCalls;
        return pm.stage(term, arcsec);
    }
    bool onPointingActivate(unsigned epoch, uint8_t sides) override
    {
        ++pmCalls;
        return pm.activate(static_cast<uint16_t>(epoch), sides);
    }
    bool onPointingClear() override
    {
        ++pmCalls;
        pm.clear();
        return true;
    }
    bool onPointingState(meade::ExtraPointingState &out) override
    {
        out.on    = pm.on();
        out.epoch = pm.epoch();
        for (int k = 0; k < 6; ++k)
            out.terms[k] = static_cast<long>(pm.terms().v[k]);
        out.sides = pm.sides();
        return true;
    }
    long focusScale = 0;
    void onNetFocusScale(long perMmX10) override
    {
        focusScale = perMmX10;
    }
    int focusZeros      = 0;
    void onNetFocusZero() override
    {
        ++focusZeros;
    }
    int focusUnzeros = 0;
    void onNetFocusUnzero() override
    {
        ++focusUnzeros;
    }
    long focusPos       = -1;
    int focusMoving     = -1;  // -1 = not called
    std::string orders  = "S-12";
    void onNetFocus(long pos, bool moving, char *out, size_t cap) override
    {
        focusPos    = pos;
        focusMoving = moving ? 1 : 0;
        snprintf(out, cap, "%s", orders.c_str());
    }
};

const char *dispatch(const char *suffix, FakeExtra &h)
{
    static meade::MeadeResponse last;
    last.clear();
    meade::handleMeadeExtra(last, suffix, h);
    return last.c_str();
}

}  // namespace

// ---- Family-level -----------------------------------------------------------

TEST(MeadeExtra, factory_reset_emits_one_terminator_and_calls_handler)
{
    FakeExtra h;
    EXPECT_STREQ("1#", dispatch("FR", h));
    EXPECT_TRUE(h.factoryResetCalled);
}

TEST(MeadeExtra, drift_alignment_emits_empty_and_passes_duration_minus_three)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("D5", h));
    EXPECT_TRUE(h.driftCalled);
    EXPECT_EQ(2, h.driftDuration);
}

// m15: :XSX / :XSY run the manual RA / DEC speed and answer nothing (the LCD-move gate refuses them silently).
TEST(MeadeExtra, manual_speeds_run_their_axis_and_emit_empty)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SX1.5", h));
    EXPECT_STREQ("", dispatch("SY-0.5", h));
    EXPECT_EQ(1, h.manualRaCalls);
    EXPECT_EQ(1, h.manualDecCalls);
    for (const char *stop : {"SX0", "SX0.0", "SX+0", "SX-0", "SX", "SY0", "SY-0.00", "SY+0"})  // speed 0: the run's STOP
    {
        h.manualSpeed = -1.0f;
        EXPECT_STREQ("", dispatch(stop, h));
        EXPECT_EQ(0.0f, h.manualSpeed) << stop;
    }
}

TEST(MeadeExtra, unknown_family_emits_empty)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("Z", h));
}

TEST(MeadeExtra, empty_suffix_emits_empty)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("", h));
}

// ---- Get leaves -------------------------------------------------------------

TEST(MeadeExtra, get_ra_steps_per_degree_numeric_float_one_decimal)
{
    FakeExtra h;
    EXPECT_STREQ("100.5#", dispatch("GR", h));
}

TEST(MeadeExtra, get_dec_limit_both_pipe_pair)
{
    FakeExtra h;
    EXPECT_STREQ("-30.5|45.5#", dispatch("GDL", h));
    EXPECT_TRUE(h.getDecLimitsCalled);
}

TEST(MeadeExtra, get_dec_limit_lower_only_uses_lo_value)
{
    FakeExtra h;
    EXPECT_STREQ("-30.5#", dispatch("GDLL", h));
}

TEST(MeadeExtra, get_dec_limit_upper_only_uses_hi_value)
{
    FakeExtra h;
    EXPECT_STREQ("45.5#", dispatch("GDLU", h));
}

TEST(MeadeExtra, get_dec_limit_invalid_variant_fixed_false)
{
    FakeExtra h;
    EXPECT_STREQ("0#", dispatch("GDLQ", h));
}

TEST(MeadeExtra, get_dec_parking_fixed_false)
{
    FakeExtra h;
    EXPECT_STREQ("0#", dispatch("GDP", h));
}

TEST(MeadeExtra, get_backlash_steps_int)
{
    FakeExtra h;
    EXPECT_STREQ("7#", dispatch("GB", h));
}

TEST(MeadeExtra, get_az_alt_positions_long_pair_pipe)
{
    FakeExtra h;
    EXPECT_STREQ("123|456#", dispatch("GAA", h));
}

TEST(MeadeExtra, get_target_coordinate_positions_parses_payload)
{
    FakeExtra h;
    EXPECT_STREQ("1000|2000#", dispatch("GC10.5*-20.0", h));
}

TEST(MeadeExtra, get_target_coordinate_positions_malformed_emits_empty)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("GC", h));
}

TEST(MeadeExtra, get_auto_homing_states_text)
{
    FakeExtra h;
    EXPECT_STREQ("RA:Idle,DEC:Idle#", dispatch("GAH", h));
}

TEST(MeadeExtra, get_log_buffer_literal_no_terminator)
{
    FakeExtra h;
    EXPECT_STREQ("abc", dispatch("GO", h));
}

TEST(MeadeExtra, get_ra_homing_offset_long)
{
    FakeExtra h;
    EXPECT_STREQ("-10#", dispatch("GHR", h));
}

TEST(MeadeExtra, get_hemisphere_returns_hemisphere_format)
{
    FakeExtra h;
    h.northern = true;
    EXPECT_STREQ("N#", dispatch("GHS", h));
}

TEST(MeadeExtra, get_hour_angle_compact_hms)
{
    FakeExtra h;
    EXPECT_STREQ("030405#", dispatch("GH", h));
}

TEST(MeadeExtra, get_local_sidereal_time_compact_hms)
{
    FakeExtra h;
    EXPECT_STREQ("060708#", dispatch("GL", h));
}

TEST(MeadeExtra, get_network_status_text)
{
    FakeExtra h;
    EXPECT_STREQ("WL,OAT,192.168.1.10#", dispatch("GN", h));
}

// ---- :XGM# (mount hardware info) — response capacity regression -------------
//
// MeadeResponse capacity was raised 64 -> 128 (#297): the realistic :XGM#
// payload is longer than 64 bytes and used to overflow/truncate. These tests
// pin that a long-but-realistic payload round-trips intact, and that an
// over-capacity payload truncates safely without overrunning the buffer.

TEST(MeadeExtra, get_mount_hardware_info_long_payload_not_truncated)
{
    // Full-featured realistic :XGM# payload — longer than the old 64-byte
    // capacity, still within the current 128-byte capacity.
    static const char info[] = "Mega,NEMA|16|4096,NEMA|16|4096,AUTO_AZ_ALT,NO_GYRO,LCD_JOY_I2C_SSD1306,"
                               "INFO_I2C_SSD1306_128x64,FOC,HSAH,HSAV,ENDSW_RA_DEC";
    ASSERT_GT(sizeof(info) - 1, meade::MeadeResponse::Capacity / 2);

    FakeExtra h;
    h.hardwareInfo = info;

    meade::MeadeResponse r;
    meade::handleMeadeExtra(r, "GM", h);

    const std::string expected = std::string(info) + "#";
    EXPECT_STREQ(expected.c_str(), r.c_str());
    EXPECT_EQ(expected.size(), r.length());
    EXPECT_EQ('\0', r.buffer()[r.length()]);
}

TEST(MeadeExtra, get_mount_hardware_info_oversized_payload_truncates_safely)
{
    // Far beyond capacity — must stay NUL-terminated and capped, never overrun.
    const std::string huge(meade::MeadeResponse::Capacity * 2, 'X');
    FakeExtra h;
    h.hardwareInfo = huge.c_str();

    meade::MeadeResponse r;
    meade::handleMeadeExtra(r, "GM", h);

    EXPECT_LT(r.length(), meade::MeadeResponse::Capacity);
    EXPECT_EQ('\0', r.buffer()[r.length()]);
    EXPECT_EQ('\0', r.buffer()[meade::MeadeResponse::Capacity - 1]);
    for (size_t i = 0; i < r.length(); ++i)
    {
        EXPECT_EQ('X', r.buffer()[i]);
    }
}

// ---- Set leaves -------------------------------------------------------------

TEST(MeadeExtra, set_ra_steps_per_degree_emits_empty_and_captures_value)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SR123.5", h));
    EXPECT_FLOAT_EQ(123.5f, h.setRaSpd);
}

TEST(MeadeExtra, set_dec_steps_per_degree_zero_value_skipped)
{
    FakeExtra h;
    h.setDecSpd = -1.0f;
    EXPECT_STREQ("", dispatch("SD0", h));
    // Legacy: only positive values are committed; sentinel stays unchanged.
    EXPECT_FLOAT_EQ(-1.0f, h.setDecSpd);
}

TEST(MeadeExtra, set_dec_limit_lower_with_payload)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SDLL-25.5", h));
    EXPECT_TRUE(h.decLimitLowerPayload);
    EXPECT_FLOAT_EQ(-25.5f, h.decLimitLowerVal);
}

TEST(MeadeExtra, set_dec_limit_lower_without_payload_uses_current_position)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SDLL", h));
    EXPECT_FALSE(h.decLimitLowerPayload);
}

TEST(MeadeExtra, set_dec_limit_lower_clear_invokes_clear)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SDLl", h));
    EXPECT_TRUE(h.clearLowerCalled);
}

TEST(MeadeExtra, set_manual_slew_mode_one_enables)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SM1", h));
    EXPECT_TRUE(h.setManualSlew);
}

TEST(MeadeExtra, set_manual_slew_mode_zero_disables)
{
    FakeExtra h;
    h.setManualSlew = true;
    EXPECT_STREQ("", dispatch("SM0", h));
    EXPECT_FALSE(h.setManualSlew);
}

TEST(MeadeExtra, set_backlash_correction_captures_int)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SB42", h));
    EXPECT_EQ(42, h.setBacklash);
}

TEST(MeadeExtra, set_dec_parking_is_no_op_but_emits_empty)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SDP", h));
}

// ---- Level leaves -----------------------------------------------------------

TEST(MeadeExtra, level_unavailable_returns_zero_terminator)
{
    FakeExtra h;
    h.levelAvailable = false;
    EXPECT_STREQ("0#", dispatch("LGC", h));
    EXPECT_FALSE(h.startupCalled);
}

TEST(MeadeExtra, level_startup_returns_one_terminator_when_available)
{
    FakeExtra h;
    h.levelAvailable = true;
    EXPECT_STREQ("1#", dispatch("L1", h));
    EXPECT_TRUE(h.startupCalled);
}

TEST(MeadeExtra, level_shutdown_returns_one_terminator_when_available)
{
    FakeExtra h;
    h.levelAvailable = true;
    EXPECT_STREQ("1#", dispatch("L0", h));
    EXPECT_TRUE(h.shutdownCalled);
}

TEST(MeadeExtra, level_get_temperature_numeric_float_when_available)
{
    FakeExtra h;
    h.levelAvailable  = true;
    h.gyroTemperature = 23.5f;
    EXPECT_STREQ("23.5#", dispatch("LGT", h));
}

// The MPU-6050 level leaves (:XLGS, :XLH, :XLA, :XLR, :XLD, :XLC<alt>, :XLCD) are gone: the boards build without the
// gyro (one '0#'), and with upstream's gyro they reach its unknown-command reply, never a run.
TEST(MeadeExtra, oac_level_leaves_are_gone)
{
    FakeExtra h;
    h.levelAvailable = false;
    for (const char *c : {"LGS", "LH", "LA", "LR", "LD", "LC41.25", "LCD"})
        EXPECT_STREQ("0#", dispatch(c, h)) << c;
    h.levelAvailable = true;
    EXPECT_STREQ("Unknown Level command: XLH#", dispatch("LH", h));
    EXPECT_STREQ("Unknown Level command: XLC41.25#", dispatch("LC41.25", h));
}

// ---- Network leaves (:XN, from Iris: untrusted) -----------------

TEST(MeadeExtra, net_status_valid)
{
    FakeExtra h;
    EXPECT_STREQ("1", dispatch("NM1,3,-58", h));
    EXPECT_EQ(1, h.netMode);
    EXPECT_EQ(3, h.netClients);
    EXPECT_EQ(-58, h.netRssi);
    EXPECT_STREQ("1", dispatch("NM3,9,-127", h));
    EXPECT_EQ(-127, h.netRssi);
    EXPECT_STREQ("1", dispatch("NM0,0,0", h));
    EXPECT_EQ(0, h.netMode);
    EXPECT_EQ(0, h.netRssi);
}

TEST(MeadeExtra, net_status_malformed_replies_zero_and_keeps_state)
{
    const char *bad[] = {"NM",          "NM4,0,0",    "NM1,10,0",  "NM1,3",      "NM1,3,",     "NM1,3,-",   "NM1,3,-128",
                         "NM1,3,5",     "NM1,3,-58x", "NM1,3,-58,", "NM-1,3,-58", "NM1;3;-58",  "NMa,3,-58", "NM1,,-58",
                         "NM1,3,-0058", "NM 1,3,-58", "NM1,3,-58 ", "NM11,3,-58", "NM1,3,99999999999999999999"};
    for (const char *c : bad)
    {
        FakeExtra h;
        EXPECT_STREQ("0", dispatch(c, h)) << c;
        EXPECT_EQ(-1, h.netMode) << c;
    }
}

TEST(MeadeExtra, net_ip_valid)
{
    FakeExtra h;
    EXPECT_STREQ("1", dispatch("NI172.20.10.2", h));
    EXPECT_EQ(172, h.netIp[0]);
    EXPECT_EQ(20, h.netIp[1]);
    EXPECT_EQ(10, h.netIp[2]);
    EXPECT_EQ(2, h.netIp[3]);
    EXPECT_STREQ("1", dispatch("NI255.255.255.255", h));
    EXPECT_EQ(255, h.netIp[3]);
    EXPECT_STREQ("1", dispatch("NI0.0.0.0", h));
    EXPECT_EQ(0, h.netIp[0]);
}

TEST(MeadeExtra, net_ip_malformed_replies_zero)
{
    const char *bad[] = {"NI",          "NI1.2.3",      "NI1.2.3.4.5", "NI256.1.1.1", "NI1.2.3.4x", "NI1..3.4",
                         "NI.1.2.3",    "NI1.2.3.",     "NI1000.1.1.1", "NI-1.2.3.4", "NI1,2,3,4",  "NI 1.2.3.4",
                         "NI0001.2.3.4", "NI1.2.3.99999999999999999999"};
    for (const char *c : bad)
    {
        FakeExtra h;
        EXPECT_STREQ("0", dispatch(c, h)) << c;
        EXPECT_EQ(-1, h.netIp[0]) << c;
    }
}

TEST(MeadeExtra, net_name_sanitised_and_bounded)
{
    FakeExtra h;
    EXPECT_STREQ("1", dispatch("NNMy iPhone", h));
    EXPECT_EQ("My iPhone", h.netName);
    EXPECT_STREQ("1", dispatch("NN", h));  // no network
    EXPECT_TRUE(h.netNameCalled);
    EXPECT_EQ("", h.netName);
    EXPECT_STREQ("1", dispatch("NNa\x01" "b\x7F" "\xC3\xA7", h));  // control, DEL and UTF-8 bytes -> '?'
    EXPECT_EQ("a?b???", h.netName);
    EXPECT_STREQ("1", dispatch("NN12345678901234567890EXTRA-BYTES-ARE-DROPPED-0123456789012345678901234567890123456789", h));
    EXPECT_EQ("12345678901234567890", h.netName);
}

TEST(MeadeExtra, net_own_wifi_get)
{
    FakeExtra h;
    for (uint8_t v : {uint8_t(0), uint8_t(1), uint8_t(2)})
    {
        h.ownWifi = v;
        EXPECT_EQ(std::to_string(v) + "#", dispatch("NG", h));
    }
    EXPECT_STREQ("", dispatch("NGx", h));
}

TEST(MeadeExtra, net_firmware_info)
{
    FakeExtra h;
    EXPECT_STREQ("0.16.0,3001,O,1#", dispatch("NV", h));
    EXPECT_STREQ("", dispatch("NVx", h));
}

TEST(MeadeExtra, net_enter_loader)
{
    FakeExtra h;
    EXPECT_STREQ("0#", dispatch("NB", h));
    h.loaderOk = true;
    EXPECT_STREQ("1#", dispatch("NB", h));
    EXPECT_EQ(2, h.loaderAsked);
    EXPECT_STREQ("", dispatch("NB1", h));  // nothing after the B
    EXPECT_EQ(2, h.loaderAsked);
}

TEST(MeadeExtra, net_focus_reports_and_returns_orders)
{
    FakeExtra h;
    EXPECT_STREQ("S-12#", dispatch("NF50000,1", h));
    EXPECT_EQ(50000, h.focusPos);
    EXPECT_EQ(1, h.focusMoving);
    h.orders = "0";
    EXPECT_STREQ("0#", dispatch("NF-99999999,0", h));
    EXPECT_EQ(-99999999, h.focusPos);
    EXPECT_EQ(0, h.focusMoving);
    EXPECT_STREQ("0#", dispatch("NF0,0", h));
    EXPECT_EQ(0, h.focusPos);
}

TEST(MeadeExtra, net_focus_malformed_replies_hash_only)
{
    const char *bad[] = {"NF",         "NF1",        "NF1,",      "NF1,2",       "NF,1",        "NF-,1",
                         "NF1,1x",     "NF1,1,",     "NF+1,1",    "NF123456789,0", "NF1;0",      "NF 1,0",
                         "NF1, 0",     "NF--1,0",    "NFa,0",     "NF1,01",      "NF99999999999999999999,0"};
    for (const char *c : bad)
    {
        FakeExtra h;
        EXPECT_STREQ("#", dispatch(c, h)) << c;
        EXPECT_EQ(-1, h.focusMoving) << c;
    }
}

TEST(MeadeExtra, net_unknown_leaf_emits_empty)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("N", h));
    EXPECT_STREQ("", dispatch("NX1", h));
    EXPECT_EQ(-1, h.netMode);
}

// v0.20 :XNZ#: Iris zeroed its focus for a client (phone Set home, :FP0#): Motus's Focus home flag. :XNZ0#:
// Iris restarted, the flag goes. "1#"; any other spelling is ignored (no reply, as every unknown :XN leaf).
TEST(MeadeExtra, net_focus_zero)
{
    FakeExtra h;
    EXPECT_STREQ("1#", dispatch("NZ", h));
    EXPECT_EQ(1, h.focusZeros);
    EXPECT_STREQ("1#", dispatch("NZ0", h));  // :XNZ0#: Iris restarted, the Focus home is unset
    EXPECT_EQ(1, h.focusZeros);
    EXPECT_EQ(1, h.focusUnzeros);
    EXPECT_STREQ("", dispatch("NZ1", h));
    EXPECT_STREQ("", dispatch("NZ00", h));
    EXPECT_EQ(1, h.focusUnzeros);
}

// v0.20 :XNP<n>#: Iris's focus half steps per mm, times 10 (1..9999999), for the LCD's Focus sizes. "1#" taken, "0#"
// malformed (never reaches the handler).
TEST(MeadeExtra, net_focus_scale)
{
    FakeExtra h;
    EXPECT_STREQ("1#", dispatch("NP8192", h));
    EXPECT_EQ(8192, h.focusScale);
    EXPECT_STREQ("1#", dispatch("NP9999999", h));
    EXPECT_EQ(9999999, h.focusScale);
    EXPECT_STREQ("1#", dispatch("NP1", h));
    EXPECT_EQ(1, h.focusScale);
    for (const char *bad : {"NP", "NP0", "NP-5", "NP12345678", "NP81x", "NP8192,1", "NP 1"})
        EXPECT_STREQ("0#", dispatch(bad, h)) << bad;
    EXPECT_EQ(1, h.focusScale);
}

// v0.20 :XSQ<id>#: stop an AZ/ALT hold run, silent (Iris writes it when the client that started the run goes, beside
// a reply in flight); a malformed one is ignored. A v0.19 Motus ignores it too (unknown :XS leaf).
TEST(MeadeExtra, hold_run_stop_is_silent)
{
    FakeExtra h;
    EXPECT_STREQ("", dispatch("SQ2", h));
    EXPECT_EQ(2, h.holdStopAxis);
    EXPECT_STREQ("", dispatch("SQ4", h));
    EXPECT_EQ(4, h.holdStopAxis);
    EXPECT_EQ(2, h.holdStops);
    for (const char *bad : {"SQ", "SQ5", "SQ22", "SQx", "SQ2,1"})
        EXPECT_STREQ("", dispatch(bad, h)) << bad;
    EXPECT_EQ(2, h.holdStops);
}

// :XNS<tag><count>[<index><joined><ssid>]#: one of Iris's saved networks. "1#" taken, "0#" malformed (never reaches
// the handler). The name is cut and cleaned as :XNN's.
TEST(MeadeExtra, net_saved_network)
{
    FakeExtra h;
    EXPECT_STREQ("1#", dispatch("NS042310Home Net", h));
    EXPECT_EQ(1, h.saved);
    EXPECT_EQ(42u, h.savedTag);
    EXPECT_EQ(3u, h.savedCount);
    EXPECT_EQ(1u, h.savedIndex);
    EXPECT_FALSE(h.savedJoined);
    EXPECT_EQ("Home Net", h.savedName);
    EXPECT_STREQ("1#", dispatch("NS999101a\x01" "b\x7F", h));
    EXPECT_TRUE(h.savedJoined);
    EXPECT_EQ("a?b?", h.savedName);
    EXPECT_STREQ("1#", dispatch("NS00594012345678901234567890EXTRA", h));
    EXPECT_EQ("12345678901234567890", h.savedName);
    EXPECT_STREQ("1#", dispatch("NS0070", h));  // an empty list
    EXPECT_EQ(0u, h.savedCount);
    EXPECT_EQ("", h.savedName);
    EXPECT_EQ(4, h.saved);
    for (const char *bad : {"NS", "NS042", "NS0423", "NS04231", "NS0423Net", "NS04233xNet", "NS04220Net", "NS042312Net",
                            "NSa4231Net", "NS0070x", "NS04x1", "NS042310"})
        EXPECT_STREQ("0#", dispatch(bad, h)) << bad;
    EXPECT_EQ(4, h.saved);
}

// :XNC<channel>#: Iris's update channel; the reply is the handler's orders, "#" alone when malformed.
TEST(MeadeExtra, net_channel_returns_orders)
{
    FakeExtra h;
    EXPECT_STREQ("1J2042#", dispatch("NC0", h));
    EXPECT_EQ(0, h.channel);
    h.netOrders = "1";
    EXPECT_STREQ("1#", dispatch("NC1", h));
    EXPECT_EQ(1, h.channel);
    h.channel = -1;
    for (const char *bad : {"NC", "NC2", "NC01", "NCx", "NC-1"})
        EXPECT_STREQ("#", dispatch(bad, h)) << bad;
    EXPECT_EQ(-1, h.channel);
}

// ---- Pointing model (:XP, OAC m25: any client, validated) ------------------

TEST(MeadeExtra, pointing_stage_activate_state)
{
    FakeExtra h;
    EXPECT_STREQ("0,0,0,0,0,0,0,0,0#", dispatch("PG", h));
    EXPECT_STREQ("1#", dispatch("PT0,120", h));
    EXPECT_STREQ("1#", dispatch("PT1,-7200", h));
    EXPECT_STREQ("1#", dispatch("PT5,7200", h));
    EXPECT_STREQ("1#", dispatch("PT2,-0", h));
    EXPECT_STREQ("0,0,0,0,0,0,0,0,0#", dispatch("PG", h));  // staged, not applied
    EXPECT_STREQ("1#", dispatch("PA0,3", h));
    EXPECT_STREQ("1,0,120,-7200,0,0,0,7200,3#", dispatch("PG", h));
    EXPECT_STREQ("1#", dispatch("PC", h));
    EXPECT_STREQ("0,0,0,0,0,0,0,0,0#", dispatch("PG", h));
    EXPECT_STREQ("1295999,-324000,1,0,86399#", dispatch("PR", h));
}

TEST(MeadeExtra, pointing_stale_epoch_refused)
{
    FakeExtra h;
    h.pm.geometryChanged();
    EXPECT_STREQ("1#", dispatch("PT0,60", h));
    EXPECT_STREQ("0#", dispatch("PA0,1", h));
    EXPECT_STREQ("0,1,0,0,0,0,0,0,0#", dispatch("PG", h));
    EXPECT_STREQ("1#", dispatch("PA1,2", h));
    EXPECT_STREQ("1,1,0,0,0,0,0,0,2#", dispatch("PG", h));  // the refusal dropped the staging
}

TEST(MeadeExtra, pointing_malformed_replies_zero_and_changes_nothing)
{
    const char *bad[] = {"PT6,1",     "PT0,7201", "PT0,-7201", "PT0",     "PT0,",
                         "PT,5",      "PT05,1",   "PT0;5",     "PT0,5x",  "PT0,+5",
                         "PT0,--5",   "PTa,5",    "PT0,12345", "PT0,1,2", "PT0,99999999999999999999",
                         "PA",        "PA0",      "PA0,0",     "PA0,4",   "PA0,3x",
                         "PA65536,3", "PA-1,3",   "PAx,3",     "PA0,33",  "PCx",
                         "PRx",       "PGx",      "P",         "PX",      "PT0,1234567890123456789012345"};
    for (const char *c : bad)
    {
        FakeExtra h;
        EXPECT_STREQ("0#", dispatch(c, h)) << c;
        EXPECT_EQ(0, h.pmCalls) << c;
        EXPECT_FALSE(h.pm.on()) << c;
    }
}

TEST(MeadeExtra, load_check)
{
    FakeExtra h;
    for (int mask : {1, 2, 3})
    {
        EXPECT_STREQ("1#", dispatch(("KS" + std::to_string(mask)).c_str(), h));
        EXPECT_EQ(mask, h.loadMask);
    }
    EXPECT_STREQ("0,0,,,,,,0,0,0,0,,,,#", dispatch("KR", h));
    const char *legs[] = {"KPR+", "KPR-", "KPD+", "KPD-"};
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_STREQ("0,0,FF#", dispatch(legs[i], h));
        EXPECT_EQ(i, h.loadLeg);
    }
    EXPECT_STREQ("1#", dispatch("KB", h));
    EXPECT_EQ(1, h.loadSaves);
    h.loadOk = false;
    EXPECT_STREQ("0#", dispatch("KS1", h));
    EXPECT_STREQ("0#", dispatch("KB", h));
}

TEST(MeadeExtra, load_check_malformed_does_nothing)
{
    for (const char *c : {"KS", "KS0", "KS4", "KS33", "KS-1", "KSx", "K", "KX", "KB1", "KP", "KPR", "KPX+", "KPR+1", "KPR=", "KR1"})
    {
        FakeExtra h;
        EXPECT_STREQ(c[1] == 'P' ? "#" : "0#", dispatch(c, h)) << c;
        EXPECT_EQ(0, h.loadMask) << c;
        EXPECT_EQ(-1, h.loadLeg) << c;
        EXPECT_EQ(0, h.loadSaves) << c;
    }
}
