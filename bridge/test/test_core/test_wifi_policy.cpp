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

TEST(WifiPolicyTest, LastNetworkRemovedStopsStation)
{
    WifiPolicy p;
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Off, 0)), WifiAction::StartSta);
    EXPECT_EQ(p.step(in(false, false, OwnWifi::Off, 100)), WifiAction::StopSta);
    EXPECT_EQ(p.mode(), Mode::Off);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Off, 200)), WifiAction::StartSta);  // a network saved again

    WifiPolicy q;  // Auto: no network left means the access point comes up
    q.step(in(true, false, OwnWifi::Auto, 0));
    EXPECT_EQ(q.step(in(false, false, OwnWifi::Auto, 100)), WifiAction::StopSta);
    EXPECT_EQ(q.step(in(false, false, OwnWifi::Auto, 100)), WifiAction::StartAp);
    EXPECT_EQ(q.mode(), Mode::OwnWifi);
}

namespace
{
// linked implies busy (the driver holds a connection)
JoinInputs j(uint32_t now, bool linked = false, bool assoc = false, bool quiet = true, bool apClients = false,
             bool moving = false)
{
    return JoinInputs{linked, assoc || linked, quiet && !moving, moving, apClients, now};
}
}  // namespace

TEST(JoinCycleTest, ScansAtOnceThenTriesSeenInListOrder)
{
    JoinCycle c;
    EXPECT_EQ(c.step(j(0)), JoinAction::Scan);
    EXPECT_TRUE(c.scanning());
    EXPECT_EQ(c.step(j(500)), JoinAction::None);
    const uint8_t order[] = {2, 0};
    c.scanned(order, 2);
    EXPECT_EQ(c.step(j(2000)), JoinAction::Try);
    EXPECT_EQ(c.net(), 2);
    EXPECT_EQ(c.step(j(2000 + cfg::kJoinTimeoutMs - 1)), JoinAction::None);
    EXPECT_EQ(c.step(j(2000 + cfg::kJoinTimeoutMs)), JoinAction::Drop);  // no link in time: the next one
    EXPECT_EQ(c.step(j(12100, false, true)), JoinAction::None);         // driver still busy: a connect would fail
    EXPECT_EQ(c.step(j(12200)), JoinAction::Try);
    EXPECT_EQ(c.net(), 0);
    EXPECT_EQ(c.step(j(14000, true)), JoinAction::None);
    EXPECT_TRUE(c.linked());
    EXPECT_EQ(c.step(j(500000, true)), JoinAction::None);  // no scans while joined
}

TEST(JoinCycleTest, LinkDropStartsRoundAtOnce)
{
    JoinCycle c;
    c.step(j(0));
    const uint8_t order[] = {0};
    c.scanned(order, 1);
    c.step(j(1000));
    c.step(j(2000, true));
    ASSERT_TRUE(c.linked());
    EXPECT_EQ(c.step(j(3000, false, true, true, true)), JoinAction::Drop);  // stops the driver retrying on its own
    EXPECT_EQ(c.step(j(3001, false, false, true, true)), JoinAction::Scan);  // at once, even with access point clients
}

TEST(JoinCycleTest, RoundsAreSpacedAndStopWithApClients)
{
    JoinCycle c;
    EXPECT_EQ(c.step(j(0, false, false, true, true)), JoinAction::Scan);  // boot scans even with clients
    c.scanned(nullptr, 0);  // nothing saved in range (or the scan failed)
    EXPECT_EQ(c.step(j(cfg::kScanRetryMs - 1)), JoinAction::None);
    EXPECT_EQ(c.step(j(cfg::kScanRetryMs)), JoinAction::Scan);
    c.scanned(nullptr, 0);
    const uint32_t t = cfg::kScanRetryMs;
    for (uint32_t k = 1; k < 30; ++k)  // a long GoTo looks quiet after 5 s: no periodic scan under AP clients
        EXPECT_EQ(c.step(j(t + k * cfg::kScanRetryMs, false, false, true, true)), JoinAction::None);
    c.restart();  // a list edit still scans
    EXPECT_EQ(c.step(j(t + 31 * cfg::kScanRetryMs, false, false, true, true)), JoinAction::Scan);
    c.scanned(nullptr, 0);
    EXPECT_EQ(c.step(j(t + 32 * cfg::kScanRetryMs)), JoinAction::Scan);  // clients gone: periodic again
}

TEST(JoinCycleTest, NothingStartsWhileMountBusy)
{
    JoinCycle c;
    EXPECT_EQ(c.step(j(0, false, false, false)), JoinAction::None);
    EXPECT_EQ(c.step(j(100)), JoinAction::Scan);
    const uint8_t order[] = {0, 1};
    c.scanned(order, 2);
    EXPECT_EQ(c.step(j(2000, false, false, false)), JoinAction::None);  // no try while busy: the round ends
    EXPECT_FALSE(c.scanning());
    EXPECT_EQ(c.step(j(2100)), JoinAction::None);  // next round after the gap
    EXPECT_EQ(c.step(j(100 + cfg::kScanRetryMs)), JoinAction::Scan);
    c.scanned(order, 2);
    c.step(j(20000));  // try 0
    EXPECT_EQ(c.step(j(20000 + cfg::kJoinTimeoutMs, false, false, false)), JoinAction::Drop);
    EXPECT_EQ(c.step(j(30001, false, false, false)), JoinAction::None);  // net 1 not tried while busy
}

// A STOP from a phone on the access point must not wait for the radio to come back from another channel.
TEST(JoinCycleTest, ScanAbortedWhenMountMoves)
{
    JoinCycle c;
    EXPECT_EQ(c.step(j(0)), JoinAction::Scan);
    EXPECT_EQ(c.step(j(300, false, false, false)), JoinAction::None);  // a read in flight (Stellarium poll): scan goes on
    EXPECT_TRUE(c.scanning());
    EXPECT_EQ(c.step(j(500, false, false, false, false, true)), JoinAction::StopScan);
    EXPECT_FALSE(c.scanning());
    const uint8_t order[] = {0};
    c.scanned(order, 1);  // a late result of the aborted scan: ignored
    EXPECT_EQ(c.step(j(600, false, false, false, true)), JoinAction::None);  // not quiet yet
    EXPECT_EQ(c.step(j(5600, false, false, true, true)), JoinAction::Scan);  // retried once quiet, even with clients
}

TEST(JoinCycleTest, ListChangeDuringTryNeverUsesStaleIndex)
{
    JoinCycle c;
    c.step(j(0));
    const uint8_t order[] = {0, 1};
    c.scanned(order, 2);
    EXPECT_EQ(c.step(j(1000)), JoinAction::Try);
    c.listChanged();  // e.g. entry 1 removed or moved up
    EXPECT_EQ(c.step(j(1000 + cfg::kJoinTimeoutMs)), JoinAction::Drop);
    EXPECT_EQ(c.step(j(11001)), JoinAction::Scan);  // a fresh round (the gap is up), not a Try from the old order
}

TEST(JoinCycleTest, RestartSkipsTheGap)
{
    JoinCycle c;
    c.step(j(0));
    c.scanned(nullptr, 0);
    EXPECT_EQ(c.step(j(100)), JoinAction::None);
    c.restart();  // a network was added from the page: scan now, not in 10 or 60 s
    EXPECT_EQ(c.step(j(101, false, false, true, true)), JoinAction::Scan);
}

TEST(JoinCycleTest, RestartDropsLinkAndRescans)
{
    JoinCycle c;
    c.step(j(0));
    const uint8_t order[] = {0};
    c.scanned(order, 1);
    c.step(j(1000));
    c.step(j(2000, true));
    c.restart();  // the joined network was removed or its pass changed
    EXPECT_EQ(c.step(j(3000, true)), JoinAction::Drop);
    EXPECT_EQ(c.step(j(3001, true)), JoinAction::None);  // the disconnect is async: no adopt, no scan yet
    EXPECT_FALSE(c.linked());
    EXPECT_EQ(c.step(j(3010)), JoinAction::Scan);
}

TEST(JoinCycleTest, RestartWhileScanningKeepsTheScanAndTheGap)
{
    JoinCycle c;
    c.step(j(0));
    c.restart();  // the running scan's result is matched against the new list: no second scan
    EXPECT_EQ(c.step(j(10)), JoinAction::None);
    EXPECT_TRUE(c.scanning());
    c.scanned(nullptr, 0);
    EXPECT_EQ(c.step(j(20)), JoinAction::None);
    EXPECT_EQ(c.step(j(cfg::kScanRetryMs)), JoinAction::Scan);
}

TEST(JoinCycleTest, BusyDriverWaitIsBounded)
{
    JoinCycle c;
    c.step(j(0));
    const uint8_t order[] = {0, 1};
    c.scanned(order, 2);
    c.step(j(1000));  // try 0
    EXPECT_EQ(c.step(j(1000 + cfg::kJoinTimeoutMs, false, true)), JoinAction::Drop);
    const uint32_t t = 1000 + cfg::kJoinTimeoutMs;
    EXPECT_EQ(c.step(j(t + cfg::kWifiSettleMs - 1, false, true)), JoinAction::None);  // still connecting: wait
    EXPECT_EQ(c.step(j(t + cfg::kWifiSettleMs, false, true)), JoinAction::Try);       // no disconnect event: go on
    EXPECT_EQ(c.net(), 1);
}

TEST(JoinCycleTest, RefusedConnectEndsTryAtOnce)
{
    JoinCycle c;
    c.step(j(0));
    const uint8_t order[] = {0, 1};
    c.scanned(order, 2);
    EXPECT_EQ(c.step(j(1000)), JoinAction::Try);
    c.tryFailed();
    EXPECT_EQ(c.step(j(1001)), JoinAction::Drop);
    EXPECT_EQ(c.step(j(1002)), JoinAction::Try);
    EXPECT_EQ(c.net(), 1);
    EXPECT_EQ(c.step(j(1003)), JoinAction::None);  // this try runs its full time
    c.tryFailed();
    c.tryFailed();
    EXPECT_EQ(c.step(j(1004)), JoinAction::Drop);
    EXPECT_EQ(c.step(j(1005)), JoinAction::None);  // round over: next scan after the gap
}


TEST(JoinCycleTest, IdleAdoptsLateLinkAndIgnoresStrayScanResult)
{
    JoinCycle c;
    const uint8_t order[] = {0};
    c.scanned(order, 1);  // not scanning: ignored
    EXPECT_EQ(c.step(j(0, true)), JoinAction::None);
    EXPECT_TRUE(c.linked());
}
