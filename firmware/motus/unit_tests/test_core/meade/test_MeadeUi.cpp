// Wire-byte tests for the `:XU` / `:XC` leaves (`handleMeadeExtraUi`), docs/lx200-extensions.md.

#include <gtest/gtest.h>
#include <string>

#include "core/meade/MeadeParser.hpp"

namespace meade = oat::core::meade;

namespace
{

class FakeUi : public meade::IMeadeUiHandlers
{
  public:
    const char *state = "1,1,1,0,0,0,0,00000,11111,0,0,0";
    int values[5]     = {0, 5, 1, 0, 1};
    int setCalls      = 0;
    int lastSetId     = -1;
    int lastSetValue  = 0;
    bool acceptSet    = true;

    const char *onUiState() override
    {
        return state;
    }
    uint8_t onSettingCount() override
    {
        return 5;
    }
    const char *onSettingRow(uint8_t id) override
    {
        return id == 1 ? "1,I,-10,30,0,5,S,minalt,deg|Min alt|Min yukseklik||" : "";
    }
    bool onSettingGet(uint8_t id, int &value) override
    {
        if (id >= 5)
            return false;
        value = values[id];
        return true;
    }
    bool onSettingSet(uint8_t id, int value) override
    {
        ++setCalls;
        lastSetId    = id;
        lastSetValue = value;
        return acceptSet && id < 5;
    }
    const char *onAdjustSteps(uint8_t axis) override
    {
        return axis == 0 ? "r,1,1422.2,2|10,100,1000,10000,50000" : "";
    }
    int driverCalls = 0;
    const char *onDriverResult(uint8_t axis) override
    {
        ++driverCalls;
        return axis < 5 ? "4,0,0,200,0" : "";
    }
    const char *onAngleList(uint8_t axis) override
    {
        return axis == 0 ? "1,2|5,30,120,600,3600,36000" : "";
    }
    int moveCalls = 0, moveAxis = -1, moveRate = -1;
    long moveSize = 0;
    bool moveResult = true;
    bool onMoveAngle(uint8_t axis, long size, uint8_t rate) override
    {
        ++moveCalls;
        moveAxis = axis, moveSize = size, moveRate = rate;
        return moveResult;
    }
    int runCalls = 0, runAxis = -1, runDir = 0, runRate = -1;
    bool runResult = true;
    bool onHoldRun(uint8_t axis, int dir, uint8_t rate) override
    {
        ++runCalls;
        runAxis = axis, runDir = dir, runRate = rate;
        return runResult;
    }
    int homeCalls = 0;
    bool homeApply = false;
    long homeRa = -1, homeDec = 0;
    int setHomeCalls = 0, setHomeAxis = 99;
    bool setHomeResult = true;
    bool onSetHome(int axis) override
    {
        ++setHomeCalls;
        setHomeAxis = axis;
        return setHomeResult;
    }
    const char *onHomeFromSolve(bool apply, long raSeconds, long decArcSec) override
    {
        ++homeCalls;
        homeApply = apply, homeRa = raSeconds, homeDec = decArcSec;
        return "1,120,-91";
    }
};

std::string run(const char *suffix, FakeUi &h)
{
    meade::MeadeResponse r;
    meade::handleMeadeExtraUi(r, suffix, h);
    return r.c_str();
}

}  // namespace

TEST(MeadeUi, state_is_framed)
{
    FakeUi h;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11111,0,0,0#", run("U", h));
    h.state = "";  // no LCD UI: still ends with '#'
    EXPECT_EQ("#", run("U", h));
}

TEST(MeadeUi, count_list_get)
{
    FakeUi h;
    EXPECT_EQ("5#", run("CN", h));
    EXPECT_EQ("1,I,-10,30,0,5,S,minalt,deg|Min alt|Min yukseklik||#", run("CL1", h));
    EXPECT_EQ("#", run("CL7", h));  // past the end
    EXPECT_EQ("5#", run("CG1", h));
    EXPECT_EQ("#", run("CG9", h));
    h.values[1] = -10;
    EXPECT_EQ("-10#", run("CG1", h));
}

TEST(MeadeUi, set_replies_one_or_zero)
{
    FakeUi h;
    EXPECT_EQ("1#", run("CS1,-5", h));
    EXPECT_EQ(1, h.lastSetId);
    EXPECT_EQ(-5, h.lastSetValue);
    EXPECT_EQ("1#", run("CS3,2", h));
    EXPECT_EQ(2, h.lastSetValue);
    h.acceptSet = false;
    EXPECT_EQ("0#", run("CS3,2", h));
}

TEST(MeadeUi, malformed_never_reaches_the_handler)
{
    FakeUi h;
    for (const char *s : {"CS", "CS1", "CS1,", "CS,1", "CS1,x", "CS1,2x", "CS1,-", "CS1,12345", "CS1234,1", "CS256,1", "CS1,+2",
                          "CSa,1", "CS1,2,3"})
    {
        EXPECT_EQ("0#", run(s, h)) << s;
    }
    EXPECT_EQ(0, h.setCalls);
    for (const char *s : {"CL", "CLx", "CL1x", "CL-1", "CL1234", "CG", "CG256", "CA", "CA00000", "CAx"})
    {
        EXPECT_EQ("#", run(s, h)) << s;
    }
}

TEST(MeadeUi, adjust_steps)
{
    FakeUi h;
    EXPECT_EQ("r,1,1422.2,2|10,100,1000,10000,50000#", run("CA0", h));
    EXPECT_EQ("#", run("CA5", h));
}

// :XCD<id> reads a driver check result; the other :XC leaves and the malformed ids are not touched by it.
TEST(MeadeUi, driver_result)
{
    FakeUi h;
    EXPECT_EQ("4,0,0,200,0#", run("CD0", h));
    EXPECT_EQ("4,0,0,200,0#", run("CD4", h));
    EXPECT_EQ("#", run("CD5", h));  // the handler answers nothing for an unknown id
    EXPECT_EQ(3, h.driverCalls);
    for (const char *s : {"CD", "CDx", "CD0x", "CD-1", "CD1234", "CD256", "CD0,1"})
    {
        EXPECT_EQ("#", run(s, h)) << s;
    }
    EXPECT_EQ(3, h.driverCalls);  // malformed never reaches the handler
    EXPECT_EQ("5#", run("CN", h));  // neighbours unchanged
    EXPECT_EQ("r,1,1422.2,2|10,100,1000,10000,50000#", run("CA0", h));
    EXPECT_EQ("5#", run("CG1", h));
    EXPECT_EQ("1#", run("CS1,-5", h));
}

TEST(MeadeUi, unknown_leaf_still_ends_with_hash)
{
    FakeUi h;
    for (const char *s : {"UZZ", "C", "CX", "CN1", "U1"})
    {
        EXPECT_EQ("#", run(s, h)) << s;
    }
}

// Set home from a plate solve: check (:XHC) and set (:XHS), RA in seconds of time, DEC in arc-seconds, strictly.
TEST(MeadeUi, home_from_solve)
{
    FakeUi h;
    EXPECT_EQ("1,120,-91#", run("HC20117,-19408", h));
    EXPECT_FALSE(h.homeApply);
    EXPECT_EQ(20117, h.homeRa);
    EXPECT_EQ(-19408, h.homeDec);
    EXPECT_EQ("1,120,-91#", run("HS0,324000", h));
    EXPECT_TRUE(h.homeApply);
    EXPECT_EQ(324000, h.homeDec);
    EXPECT_EQ(2, h.homeCalls);
    for (const char *bad : {"HC", "HS86400,0", "HS1,324001", "HS1,-324001", "HS1", "HS1,", "HS,1", "HS1,2,3", "HS1,2x",
                            "HS-1,2", "HS123456,0", "HX1,2"})
        EXPECT_EQ(bad[1] == 'X' ? "#" : "0,0,0#", run(bad, h)) << bad;  // never reaches the handler
    EXPECT_EQ(2, h.homeCalls);
}

// v0.20 per-axis set home: :XHP<id># (axis id 0..4) and :XHPA# (all), "1#" done / "0#" refused; :XHC/:XHS unaffected.
TEST(MeadeUi, set_home_per_axis)
{
    FakeUi h;
    for (int a = 0; a <= 4; ++a)
    {
        const std::string s = "HP" + std::to_string(a);
        EXPECT_EQ("1#", run(s.c_str(), h)) << s;
        EXPECT_EQ(a, h.setHomeAxis);
    }
    EXPECT_EQ("1#", run("HPA", h));
    EXPECT_EQ(-1, h.setHomeAxis);
    EXPECT_EQ(6, h.setHomeCalls);
    h.setHomeResult = false;
    EXPECT_EQ("0#", run("HP2", h));
    EXPECT_EQ(7, h.setHomeCalls);
    for (const char *bad : {"HP", "HP5", "HP9", "HP01", "HP-1", "HPA1", "HPa", "HP 1", "HPAA"})
        EXPECT_EQ("0#", run(bad, h)) << bad;  // never reaches the handler
    EXPECT_EQ(7, h.setHomeCalls);
    EXPECT_EQ("1,120,-91#", run("HC20117,-19408", h));  // the solve leaves still parse
    EXPECT_EQ("1,120,-91#", run("HS0,324000", h));
    EXPECT_EQ(7, h.setHomeCalls);
}

// v0.20 move by angle: :XCI<id># the sizes, :XCM<id>,<size>,<rate># the move ("1#" taken, "0#" refused or malformed).
TEST(MeadeUi, angle_list_and_move)
{
    FakeUi h;
    EXPECT_EQ("1,2|5,30,120,600,3600,36000#", run("CI0", h));
    EXPECT_EQ("#", run("CI5", h));
    for (const char *s : {"CI", "CIx", "CI0x", "CI-1", "CI256"})
        EXPECT_EQ("#", run(s, h)) << s;
    EXPECT_EQ("1#", run("CM0,5,0", h));
    EXPECT_EQ(0, h.moveAxis);
    EXPECT_EQ(5, h.moveSize);
    EXPECT_EQ(0, h.moveRate);
    EXPECT_EQ("1#", run("CM4,-7200,3", h));
    EXPECT_EQ(4, h.moveAxis);
    EXPECT_EQ(-7200, h.moveSize);
    EXPECT_EQ(3, h.moveRate);
    EXPECT_EQ("1#", run("CM3,999999,2", h));
    EXPECT_EQ(999999, h.moveSize);
    h.moveResult = false;
    EXPECT_EQ("0#", run("CM2,60,1", h));
    EXPECT_EQ(4, h.moveCalls);
    for (const char *bad : {"CM", "CM0", "CM0,", "CM0,5", "CM0,5,", "CM5,5,0", "CM0,0,0", "CM0,-0,0", "CM0,5,4", "CM0,1234567,0",
                            "CM0,5,0,", "CM0,5,00", "CM00,5,0", "CM0,+5,0", "CM0,5x,0", "CMx,5,0", "CM0,5,1x", "CM-1,5,0"})
        EXPECT_EQ("0#", run(bad, h)) << bad;  // never reaches the handler
    EXPECT_EQ(4, h.moveCalls);
    EXPECT_EQ("r,1,1422.2,2|10,100,1000,10000,50000#", run("CA0", h));  // :XCA unchanged
}

// v0.20 AZ/ALT hold run start: :XCR<id><+|-><rate># ("1#" started, "0#" refused or malformed). The stop is the silent
// :XSQ<id># (MeadeParserExtra, test_MeadeExtra).
TEST(MeadeUi, hold_run_start)
{
    FakeUi h;
    EXPECT_EQ("1#", run("CR2+1", h));
    EXPECT_EQ(2, h.runAxis);
    EXPECT_EQ(1, h.runDir);
    EXPECT_EQ(1, h.runRate);
    EXPECT_EQ("1#", run("CR4-3", h));
    EXPECT_EQ(4, h.runAxis);
    EXPECT_EQ(-1, h.runDir);
    EXPECT_EQ(3, h.runRate);
    h.runResult = false;
    EXPECT_EQ("0#", run("CR0+0", h));  // the handler refuses RA (not AZ/ALT)
    EXPECT_EQ(3, h.runCalls);
    for (const char *bad : {"CR", "CR2", "CR2+", "CR2*1", "CR5+1", "CR2+4", "CR2+11", "CR22+1", "CR2+1#", "CRx+1", "CR2 +1"})
        EXPECT_EQ("0#", run(bad, h)) << bad;
    EXPECT_EQ(3, h.runCalls);
}
