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
    int homeCalls = 0;
    bool homeApply = false;
    long homeRa = -1, homeDec = 0;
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
