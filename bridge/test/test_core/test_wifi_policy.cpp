#include <gtest/gtest.h>

#include <string>

#include "core/WifiPolicy.hpp"

using namespace bridge;

namespace
{
WifiInputs in(bool creds, bool sta, OwnWifi own, uint32_t now)
{
    return WifiInputs{creds, sta, own, now};
}
}  // namespace

TEST(WifiPolicyTest, AutoStartsApAfter20s)
{
    WifiPolicy p;
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 1000)), WifiAction::StartSta);
    EXPECT_EQ(p.mode(), Mode::Connecting);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 1000 + kStaTimeoutMs - 1)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 1000 + kStaTimeoutMs)), WifiAction::StartAp);
    EXPECT_EQ(p.mode(), Mode::OwnWifi);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 60000)), WifiAction::None);
}

TEST(WifiPolicyTest, DefaultsToOnBeforeXng)
{
    // The firmware default (On) is what the bridge assumes until the first :XNG# answer: the access point starts at once.
    WifiPolicy p;
    EXPECT_EQ(p.step(in(false, false, OwnWifi::On, 0)), WifiAction::StartAp);
    EXPECT_EQ(p.mode(), Mode::OwnWifi);
}

TEST(WifiPolicyTest, AutoNoCredsStartsApAtOnce)
{
    WifiPolicy p;
    EXPECT_EQ(p.step(in(false, false, OwnWifi::Auto, 0)), WifiAction::StartAp);
    EXPECT_EQ(p.mode(), Mode::OwnWifi);
    EXPECT_EQ(p.step(in(false, false, OwnWifi::Auto, 100)), WifiAction::None);
}

TEST(WifiPolicyTest, OnAlwaysAp)
{
    WifiPolicy p;
    EXPECT_EQ(p.step(in(false, false, OwnWifi::On, 0)), WifiAction::StartAp);

    WifiPolicy q;  // with credentials the station starts too, and the AP is up whether or not it connects
    EXPECT_EQ(q.step(in(true, false, OwnWifi::On, 0)), WifiAction::StartSta);
    EXPECT_EQ(q.step(in(true, true, OwnWifi::On, 10)), WifiAction::StartAp);
    EXPECT_EQ(q.mode(), Mode::OwnWifi);
    EXPECT_EQ(q.step(in(true, true, OwnWifi::On, 100000)), WifiAction::None);
}

TEST(WifiPolicyTest, OffNeverAp)
{
    WifiPolicy p;
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Off, 0)), WifiAction::StartSta);
    for (uint32_t t = 1000; t < 200000; t += 5000) EXPECT_EQ(p.step(in(true, false, OwnWifi::Off, t)), WifiAction::None);
    EXPECT_EQ(p.mode(), Mode::Connecting);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Off, 200000)), WifiAction::None);
    EXPECT_EQ(p.mode(), Mode::Hotspot);

    WifiPolicy q;  // no credentials and no AP: nothing to run
    EXPECT_EQ(q.step(in(false, false, OwnWifi::Off, 0)), WifiAction::None);
    EXPECT_EQ(q.mode(), Mode::Off);
}

TEST(WifiPolicyTest, ApDoesNotFlapWhenStaReturns)
{
    WifiPolicy p;
    p.step(in(true, false, OwnWifi::Auto, 0));
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, kStaTimeoutMs)), WifiAction::StartAp);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, kStaTimeoutMs + 1000)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, kStaTimeoutMs + 60000)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, kStaTimeoutMs + 61000)), WifiAction::None);
    EXPECT_EQ(p.mode(), Mode::OwnWifi);
}

TEST(WifiPolicyTest, HotspotLostMidSessionAutoFallsBack)
{
    WifiPolicy p;
    p.step(in(true, false, OwnWifi::Auto, 0));
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, 3000)), WifiAction::None);
    EXPECT_EQ(p.mode(), Mode::Hotspot);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, 100000)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 101000)), WifiAction::None);  // the 20 s count from the last time connected
    EXPECT_EQ(p.mode(), Mode::Connecting);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 100000 + kStaTimeoutMs - 1)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 100000 + kStaTimeoutMs)), WifiAction::StartAp);
}

TEST(WifiPolicyTest, OwnWifiChangeFromLcdApplies)
{
    WifiPolicy p;
    p.step(in(true, false, OwnWifi::Off, 0));
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Off, 1000)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::On, 2000)), WifiAction::StartAp);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Off, 3000)), WifiAction::StopAp);
    EXPECT_EQ(p.mode(), Mode::Hotspot);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Off, 4000)), WifiAction::None);
}

// WPA2 passphrases are 8..63 printable ASCII characters; a Turkish keyboard's "şifre123" is not one. SSIDs stay raw
// bytes (iPhone hotspot names carry U+2019 and Turkish letters).
TEST(WifiPolicyTest, PassMustBePrintableAscii)
{
    EXPECT_TRUE(validApPass(" !~0123456"));
    EXPECT_FALSE(validApPass("\xc5\x9f" "ifre123"));
    EXPECT_FALSE(validApPass("abc\tdefgh"));
    EXPECT_FALSE(validApPass("abcdefgh\x7f"));
    EXPECT_FALSE(validStaCreds("Phone", "\xc5\x9f" "ifre123"));  // the hotspot's pass follows the same WPA2 rule
    EXPECT_TRUE(validStaCreds("Ay\xc5\x9f" "e\xe2\x80\x99s iPhone", "12345678"));
}

TEST(WifiPolicyTest, ValidatesCredentialLengths)
{
    EXPECT_TRUE(validApPass("12345678"));
    EXPECT_FALSE(validApPass("1234567"));
    EXPECT_FALSE(validApPass(nullptr));
    EXPECT_TRUE(validApPass(std::string(63, 'a').c_str()));
    EXPECT_FALSE(validApPass(std::string(64, 'a').c_str()));

    EXPECT_TRUE(validStaCreds("Phone", "12345678"));
    EXPECT_TRUE(validStaCreds("Phone", ""));  // open hotspot
    EXPECT_FALSE(validStaCreds("", "12345678"));
    EXPECT_FALSE(validStaCreds("Phone", "short"));
    EXPECT_TRUE(validStaCreds(std::string(32, 'a').c_str(), "12345678"));
    EXPECT_FALSE(validStaCreds(std::string(33, 'a').c_str(), "12345678"));
    EXPECT_FALSE(validStaCreds(nullptr, "12345678"));
    EXPECT_FALSE(validStaCreds("Phone", nullptr));
}
