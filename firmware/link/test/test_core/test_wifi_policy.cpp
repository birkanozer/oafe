#include <gtest/gtest.h>

#include <string>

#include "core/WifiPolicy.hpp"

using namespace bridge;

namespace
{
WifiInputs in(bool creds, bool sta, OwnWifi own, uint32_t now, bool busy = false)
{
    return WifiInputs{creds, sta, own, busy, now};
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

// The access point waits for the first :XNG# answer (or cfg::kOwnWifiWaitMs), so a Drive set to Auto never sees it up
// at power-up; the saved networks may start meanwhile.
namespace
{
WifiInputs unknown(bool creds, OwnWifi own, uint32_t now)
{
    WifiInputs w = in(creds, false, own, now);
    w.ownKnown   = false;
    return w;
}
}  // namespace

TEST(WifiPolicyTest, BootWaitsForTheOwnWifiAnswer)
{
    WifiPolicy p;  // Auto answered at 1 s with a saved hotspot: no access point raised
    EXPECT_EQ(p.step(unknown(true, OwnWifi::On, 0)), WifiAction::StartSta);  // joining may start meanwhile
    EXPECT_EQ(p.step(unknown(true, OwnWifi::On, 500)), WifiAction::None);    // the On assumption raises nothing yet
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 1000)), WifiAction::None);  // the answer: Auto
    EXPECT_NE(p.mode(), Mode::OwnWifi);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 1000 + kStaTimeoutMs)), WifiAction::StartAp);  // Auto's own fallback

    WifiPolicy off;  // an Off answer: never
    EXPECT_EQ(off.step(unknown(false, OwnWifi::On, 0)), WifiAction::None);
    EXPECT_EQ(off.step(in(false, false, OwnWifi::Off, 1000)), WifiAction::None);
    for (uint32_t t = 2000; t < 20000; t += 1000) EXPECT_EQ(off.step(in(false, false, OwnWifi::Off, t)), WifiAction::None);
    EXPECT_NE(off.mode(), Mode::OwnWifi);

    WifiPolicy on;  // an On answer: the access point right away
    EXPECT_EQ(on.step(unknown(false, OwnWifi::On, 0)), WifiAction::None);
    EXPECT_EQ(on.step(in(false, false, OwnWifi::On, 1000)), WifiAction::StartAp);
}

TEST(WifiPolicyTest, NoAnswerMeansOnAfterTheWait)
{
    WifiPolicy p;  // no Drive: the fallback On, the access point comes after the wait
    EXPECT_EQ(p.step(unknown(false, OwnWifi::On, 100)), WifiAction::None);
    EXPECT_EQ(p.step(unknown(false, OwnWifi::On, 100 + cfg::kOwnWifiWaitMs - 1)), WifiAction::None);
    EXPECT_EQ(p.step(unknown(false, OwnWifi::On, 100 + cfg::kOwnWifiWaitMs)), WifiAction::StartAp);
    EXPECT_EQ(p.mode(), Mode::OwnWifi);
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

TEST(WifiPolicyTest, AutoStopsApWhenHotspotLinks)
{
    WifiPolicy p;
    p.step(in(true, false, OwnWifi::Auto, 0));
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, kStaTimeoutMs)), WifiAction::StartAp);
    const uint32_t up = kStaTimeoutMs + 1000;  // linked from here
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up + kStaTimeoutMs - 1)), WifiAction::None);  // debounced
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up + kStaTimeoutMs)), WifiAction::StopAp);    // the hotspot only
    EXPECT_EQ(p.mode(), Mode::Hotspot);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up + kStaTimeoutMs + 1000)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up + 60000)), WifiAction::None);
    // Link lost: the access point returns after the same timeout, counted from the last time connected.
    const uint32_t lost = up + 60000;
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, lost + 1000)), WifiAction::None);
    EXPECT_EQ(p.mode(), Mode::Connecting);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, lost + kStaTimeoutMs - 1)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, lost + kStaTimeoutMs)), WifiAction::StartAp);
    EXPECT_EQ(p.mode(), Mode::OwnWifi);
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, lost + 5 * kStaTimeoutMs)), WifiAction::None);  // stays up until it links
}

TEST(WifiPolicyTest, AutoFlappingLinkNeverTakesTheAp)
{
    WifiPolicy p;  // a marginal hotspot: the link must hold kStaTimeoutMs before the access point (and its phone) goes
    p.step(in(true, false, OwnWifi::Auto, 0));
    ASSERT_EQ(p.step(in(true, false, OwnWifi::Auto, kStaTimeoutMs)), WifiAction::StartAp);
    uint32_t t = kStaTimeoutMs;
    for (int i = 0; i < 4; ++i)
    {
        t += 1000;
        EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, t)), WifiAction::None);
        t += kStaTimeoutMs - 1000;  // 19 s linked
        EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, t)), WifiAction::None);
        t += 100;
        EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, t)), WifiAction::None);  // dropped: the clock restarts
    }
    EXPECT_EQ(p.mode(), Mode::OwnWifi);
}

TEST(WifiPolicyTest, AutoStopApWaitsForTheMountAndTheJobsToRest)
{
    WifiPolicy p;
    p.step(in(true, false, OwnWifi::Auto, 0));
    ASSERT_EQ(p.step(in(true, false, OwnWifi::Auto, kStaTimeoutMs)), WifiAction::StartAp);
    const uint32_t up = kStaTimeoutMs + 1000;
    p.step(in(true, true, OwnWifi::Auto, up));
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up + kStaTimeoutMs, true)), WifiAction::None);  // a jog is held, or a session / download / update runs
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up + kStaTimeoutMs + 5000, true)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, up + kStaTimeoutMs + 6000)), WifiAction::StopAp);
}

TEST(WifiPolicyTest, AutoLinkedAtBootNeverStartsAp)
{
    WifiPolicy p;  // saved network found inside the 20 s window: no access point at all
    EXPECT_EQ(p.step(in(true, false, OwnWifi::Auto, 0)), WifiAction::StartSta);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, 8000)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, kStaTimeoutMs + 5000)), WifiAction::None);
    EXPECT_EQ(p.mode(), Mode::Hotspot);
}

TEST(WifiPolicyTest, OnKeepsApWhenHotspotLinks)
{
    WifiPolicy p;
    p.step(in(true, false, OwnWifi::On, 0));
    EXPECT_EQ(p.step(in(true, false, OwnWifi::On, 10)), WifiAction::StartAp);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::On, 5000)), WifiAction::None);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::On, 500000)), WifiAction::None);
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
    EXPECT_EQ(p.step(in(true, true, OwnWifi::On, 5000)), WifiAction::StartAp);
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, 6000)), WifiAction::None);  // linked 5 s: not yet
    EXPECT_EQ(p.step(in(true, true, OwnWifi::Auto, 1000 + kStaTimeoutMs)), WifiAction::StopAp);  // linked hotspot wins in Auto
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
// Access point down (Off, Auto before its fallback); linked implies busy (the driver holds a connection)
JoinInputs j(uint32_t now, bool linked = false, bool assoc = false, bool quiet = true, bool moving = false)
{
    return JoinInputs{linked, assoc || linked, quiet && !moving, moving, false, false, false, now};
}
// Access point up (auto-join; On: clients hold the cycle)
JoinInputs ap(uint32_t now, bool clients = false, bool linked = false, bool assoc = false, bool quiet = true,
              bool moving = false)
{
    return JoinInputs{linked, assoc || linked, quiet && !moving, moving, clients, true, false, now};
}
// Access point up as Own WiFi Auto's fallback: clients do not hold the cycle
JoinInputs apAuto(uint32_t now, bool clients = false, bool linked = false, bool assoc = false, bool quiet = true,
                  bool moving = false)
{
    return JoinInputs{linked, assoc || linked, quiet && !moving, moving, clients, true, true, now};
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
    EXPECT_EQ(c.step(j(3000, false, true)), JoinAction::Drop);  // stops the driver retrying on its own
    EXPECT_EQ(c.step(j(3001)), JoinAction::Scan);              // at once
}

TEST(JoinCycleTest, RoundsAreSpacedWhileApDown)
{
    JoinCycle c;
    EXPECT_EQ(c.step(j(0)), JoinAction::Scan);  // boot scans at once: the station is the only way in
    c.scanned(nullptr, 0);  // nothing saved in range (or the scan failed)
    EXPECT_EQ(c.step(j(cfg::kScanRetryMs - 1)), JoinAction::None);
    EXPECT_EQ(c.step(j(cfg::kScanRetryMs)), JoinAction::Scan);
    c.scanned(nullptr, 0);
    c.restart();  // a list edit scans at once
    EXPECT_EQ(c.step(j(cfg::kScanRetryMs + 1)), JoinAction::Scan);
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
    EXPECT_EQ(c.step(j(500, false, false, false, true)), JoinAction::StopScan);
    EXPECT_FALSE(c.scanning());
    const uint8_t order[] = {0};
    c.scanned(order, 1);  // a late result of the aborted scan: ignored
    EXPECT_EQ(c.step(j(600, false, false, false)), JoinAction::None);  // not quiet yet
    EXPECT_EQ(c.step(j(5600)), JoinAction::Scan);                      // retried once quiet, no gap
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
    EXPECT_EQ(c.step(j(101)), JoinAction::Scan);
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

// ---- auto-join: the access point is up (On, Auto after its fallback) ----

TEST(JoinCycleTest, AutoJoinWaitsThenScansEveryMinute)
{
    JoinCycle c;
    const uint32_t t0 = 5000;  // the cycle starts with the station, not at boot
    EXPECT_EQ(c.step(ap(t0)), JoinAction::None);  // a phone may rejoin the access point first
    EXPECT_EQ(c.step(ap(t0 + cfg::kAutoJoinFirstMs - 1)), JoinAction::None);
    EXPECT_EQ(c.phase(), JoinPhase::Idle);
    EXPECT_EQ(c.step(ap(t0 + cfg::kAutoJoinFirstMs)), JoinAction::Scan);
    EXPECT_EQ(c.phase(), JoinPhase::Scanning);
    c.scanned(nullptr, 0);
    const uint32_t t1 = t0 + cfg::kAutoJoinFirstMs;
    EXPECT_EQ(c.step(ap(t1 + cfg::kAutoJoinScanMs - 1)), JoinAction::None);
    EXPECT_EQ(c.step(ap(t1 + cfg::kAutoJoinScanMs)), JoinAction::Scan);
    const uint8_t order[] = {1};
    c.scanned(order, 1);
    EXPECT_EQ(c.phase(), JoinPhase::Joining);
    EXPECT_EQ(c.step(ap(t1 + cfg::kAutoJoinScanMs + 2000)), JoinAction::Try);
    EXPECT_EQ(c.net(), 1);
    EXPECT_EQ(c.step(ap(t1 + cfg::kAutoJoinScanMs + 4000, false, true)), JoinAction::None);
    EXPECT_TRUE(c.linked());
    EXPECT_EQ(c.phase(), JoinPhase::Idle);
    EXPECT_EQ(c.step(ap(t1 + 100 * cfg::kAutoJoinScanMs, false, true)), JoinAction::None);  // joined: no roaming scans
}

TEST(JoinCycleTest, AutoJoinNothingWhileApHasClients)
{
    JoinCycle c;
    for (uint32_t t = 0; t < 10 * cfg::kAutoJoinScanMs; t += 1000)  // boot with a phone on the access point
        ASSERT_EQ(c.step(ap(t, true)), JoinAction::None);
    c.restart();  // a hotspot added from that phone: no scan while it is on the access point
    const uint32_t t = 10 * cfg::kAutoJoinScanMs;
    EXPECT_EQ(c.step(ap(t, true)), JoinAction::None);
    EXPECT_EQ(c.step(ap(t + 1)), JoinAction::None);  // the phone left: wait for the first-scan delay
    EXPECT_EQ(c.step(ap(t + cfg::kAutoJoinFirstMs - 1)), JoinAction::None);
    EXPECT_EQ(c.step(ap(t + cfg::kAutoJoinFirstMs)), JoinAction::Scan);
}

TEST(JoinCycleTest, AutoJoinLostLinkWaitsForEmptyAp)
{
    JoinCycle c;
    c.step(ap(0));
    c.step(ap(cfg::kAutoJoinFirstMs));  // scan
    const uint8_t order[] = {0};
    c.scanned(order, 1);
    c.step(ap(cfg::kAutoJoinFirstMs + 100));  // try
    c.step(ap(cfg::kAutoJoinFirstMs + 200, false, true));
    ASSERT_TRUE(c.linked());
    const uint32_t t = 100000;
    EXPECT_EQ(c.step(ap(t, true, true)), JoinAction::None);                // a phone joins the access point: the link stays
    EXPECT_EQ(c.step(ap(t + 1000, true, false, true)), JoinAction::Drop);  // the link drops: stop the driver
    EXPECT_EQ(c.step(ap(t + 2000, true)), JoinAction::None);               // no scan under that phone
    EXPECT_EQ(c.step(ap(t + 3000)), JoinAction::None);                     // it left
    EXPECT_EQ(c.step(ap(t + 3000 + cfg::kAutoJoinFirstMs)), JoinAction::Scan);

    JoinCycle d;  // the link drops with the access point empty: a round at once
    d.step(ap(0));
    d.step(ap(cfg::kAutoJoinFirstMs));
    d.scanned(order, 1);
    d.step(ap(cfg::kAutoJoinFirstMs + 100));
    d.step(ap(cfg::kAutoJoinFirstMs + 200, false, true));
    EXPECT_EQ(d.step(ap(t, false, false, true)), JoinAction::Drop);
    EXPECT_EQ(d.step(ap(t + 1)), JoinAction::Scan);
}

TEST(JoinCycleTest, AutoJoinClientAbortsScan)
{
    JoinCycle c;
    c.step(ap(0));
    EXPECT_EQ(c.step(ap(cfg::kAutoJoinFirstMs)), JoinAction::Scan);
    EXPECT_EQ(c.step(ap(cfg::kAutoJoinFirstMs + 500, true)), JoinAction::StopScan);
    EXPECT_EQ(c.phase(), JoinPhase::Idle);
    const uint8_t order[] = {0};
    c.scanned(order, 1);  // a late result of the aborted scan: ignored
    const uint32_t t = 30000;
    EXPECT_EQ(c.step(ap(t, true)), JoinAction::None);
    EXPECT_EQ(c.step(ap(t + 1)), JoinAction::None);
    EXPECT_EQ(c.step(ap(t + cfg::kAutoJoinFirstMs)), JoinAction::Scan);  // redone once the access point is empty again
}

TEST(JoinCycleTest, AutoJoinClientAbortsTryWithoutCountingIt)
{
    JoinCycle c;
    const uint8_t order[] = {0, 1};
    uint32_t t = 0;
    c.step(ap(t));
    for (int round = 0; round < cfg::kAutoJoinMaxFails + 2; ++round)
    {
        t += cfg::kAutoJoinFirstMs;
        ASSERT_EQ(c.step(ap(t)), JoinAction::Scan);
        c.scanned(order, 2);
        ASSERT_EQ(c.step(ap(t + 100)), JoinAction::Try);
        ASSERT_EQ(c.net(), 0);  // never backed off: an abort is not a failure
        EXPECT_EQ(c.step(ap(t + 200, true, false, true)), JoinAction::Drop);  // a phone joins the access point
        EXPECT_EQ(c.step(ap(t + 300, true)), JoinAction::None);               // round over: net 1 not tried
        EXPECT_EQ(c.phase(), JoinPhase::Idle);
        t += 300;
    }
}

TEST(JoinCycleTest, AutoJoinBacksOffAFailingNetwork)
{
    JoinCycle c;
    const uint8_t order[] = {0, 1};
    c.step(ap(0));
    uint32_t t = cfg::kAutoJoinFirstMs;
    for (int round = 0; round < cfg::kAutoJoinMaxFails; ++round, t += cfg::kAutoJoinScanMs)
    {
        ASSERT_EQ(c.step(ap(t)), JoinAction::Scan);
        c.scanned(order, 1);
        ASSERT_EQ(c.step(ap(t + 100)), JoinAction::Try);
        ASSERT_EQ(c.net(), 0);
        ASSERT_EQ(c.step(ap(t + 100 + cfg::kJoinTimeoutMs)), JoinAction::Drop);  // timed out: counts
        ASSERT_EQ(c.step(ap(t + 200 + cfg::kJoinTimeoutMs)), JoinAction::None);  // round over
    }
    const uint32_t lastFail = t - cfg::kAutoJoinScanMs + 100 + cfg::kJoinTimeoutMs;
    ASSERT_EQ(c.step(ap(t)), JoinAction::Scan);
    c.scanned(order, 2);
    EXPECT_EQ(c.step(ap(t + 100)), JoinAction::Try);
    EXPECT_EQ(c.net(), 1);  // 0 is backed off
    c.tryFailed();          // refused at once: does not count
    EXPECT_EQ(c.step(ap(t + 101)), JoinAction::Drop);
    EXPECT_EQ(c.step(ap(t + 102)), JoinAction::None);

    t = lastFail + cfg::kAutoJoinBackoffMs;  // backoff over: one more try
    ASSERT_EQ(c.step(ap(t)), JoinAction::Scan);
    c.scanned(order, 2);
    EXPECT_EQ(c.step(ap(t + 100)), JoinAction::Try);
    EXPECT_EQ(c.net(), 0);
    EXPECT_EQ(c.step(ap(t + 100 + cfg::kJoinTimeoutMs)), JoinAction::Drop);  // fails again: backed off again at once
    EXPECT_EQ(c.step(ap(t + 200 + cfg::kJoinTimeoutMs)), JoinAction::Try);
    EXPECT_EQ(c.net(), 1);
    EXPECT_EQ(c.step(ap(t + 300 + cfg::kJoinTimeoutMs, false, true)), JoinAction::None);  // joined
    EXPECT_TRUE(c.linked());

    c.listChanged();  // e.g. the pass of 0 was fixed: the backoff is forgotten
    c.restart();
    t += 100000;
    EXPECT_EQ(c.step(ap(t, false, true)), JoinAction::Drop);
    ASSERT_EQ(c.step(ap(t + 1)), JoinAction::Scan);
    c.scanned(order, 2);
    EXPECT_EQ(c.step(ap(t + 100)), JoinAction::Try);
    EXPECT_EQ(c.net(), 0);
}

TEST(JoinCycleTest, NoBackoffWhileApDown)
{
    JoinCycle c;
    const uint8_t order[] = {0};
    uint32_t t = 0;
    for (int round = 0; round < cfg::kAutoJoinMaxFails + 2; ++round, t += cfg::kScanRetryMs + cfg::kJoinTimeoutMs)
    {
        ASSERT_EQ(c.step(j(t)), JoinAction::Scan);
        c.scanned(order, 1);
        ASSERT_EQ(c.step(j(t + 100)), JoinAction::Try);  // the only way in: always tried
        ASSERT_EQ(c.step(j(t + 100 + cfg::kJoinTimeoutMs)), JoinAction::Drop);
    }
}

TEST(JoinCycleTest, AutoFallbackStartsTheFirstScanWait)
{
    JoinCycle c;  // Own WiFi Auto: station alone first, then the access point comes up
    EXPECT_EQ(c.step(j(0)), JoinAction::Scan);
    c.scanned(nullptr, 0);
    EXPECT_EQ(c.step(j(cfg::kScanRetryMs)), JoinAction::Scan);
    c.scanned(nullptr, 0);
    const uint32_t t = cfg::kStaTimeoutMs;
    EXPECT_EQ(c.step(ap(t)), JoinAction::None);  // access point up: phones get the first-scan delay to join it
    EXPECT_EQ(c.step(ap(t + cfg::kAutoJoinFirstMs - 1)), JoinAction::None);
    EXPECT_EQ(c.step(ap(t + cfg::kAutoJoinFirstMs)), JoinAction::Scan);
    c.scanned(nullptr, 0);
    EXPECT_EQ(c.step(ap(t + cfg::kAutoJoinFirstMs + cfg::kScanRetryMs)), JoinAction::None);  // now a minute apart
    EXPECT_EQ(c.step(ap(t + cfg::kAutoJoinFirstMs + cfg::kAutoJoinScanMs)), JoinAction::Scan);
}

TEST(JoinCycleTest, AutoJoinClientBeforeFirstTryEndsRound)
{
    JoinCycle c;
    c.step(ap(0));
    ASSERT_EQ(c.step(ap(cfg::kAutoJoinFirstMs)), JoinAction::Scan);
    const uint8_t order[] = {0, 1};
    c.scanned(order, 2);
    EXPECT_EQ(c.step(ap(cfg::kAutoJoinFirstMs + 100, true)), JoinAction::None);  // a phone joined: no Try
    EXPECT_EQ(c.phase(), JoinPhase::Idle);
    EXPECT_EQ(c.step(ap(cfg::kAutoJoinFirstMs + 200)), JoinAction::None);  // round over, first-scan wait again
}

// ---- Own WiFi Auto's fallback access point: a phone on it does not stop the search for a saved network ----

TEST(JoinCycleTest, AutoApWithClientsStillScansAndJoins)
{
    JoinCycle c;
    const uint32_t t0 = 20000;  // the access point came up with a phone on it
    EXPECT_EQ(c.step(apAuto(t0, true)), JoinAction::None);
    EXPECT_EQ(c.step(apAuto(t0 + cfg::kAutoJoinFirstMs - 1, true)), JoinAction::None);
    const uint32_t t1 = t0 + cfg::kAutoJoinFirstMs;
    EXPECT_EQ(c.step(apAuto(t1, true)), JoinAction::Scan);
    const uint8_t order[] = {1};
    c.scanned(order, 1);
    EXPECT_EQ(c.step(apAuto(t1 + 2000, true)), JoinAction::Try);  // the phone stays: not a reason to hold off
    EXPECT_EQ(c.net(), 1);
    EXPECT_EQ(c.step(apAuto(t1 + 3000, true)), JoinAction::None);  // a second phone arriving does not abort the try
    EXPECT_EQ(c.step(apAuto(t1 + 4000, true, true)), JoinAction::None);
    EXPECT_TRUE(c.linked());
}

TEST(JoinCycleTest, AutoApWithClientsKeepsTheScanGap)
{
    JoinCycle c;
    c.step(apAuto(0, true));
    ASSERT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs, true)), JoinAction::Scan);
    c.scanned(nullptr, 0);
    // A phone on the access point is not disturbed more than once per cfg::kAutoJoinScanMs (60 s).
    for (uint32_t t = cfg::kAutoJoinFirstMs + 1000; t < cfg::kAutoJoinFirstMs + cfg::kAutoJoinScanMs; t += 1000)
        ASSERT_EQ(c.step(apAuto(t, true)), JoinAction::None);
    EXPECT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs + cfg::kAutoJoinScanMs, true)), JoinAction::Scan);
}

TEST(JoinCycleTest, AutoApClientArrivingDoesNotAbortAScanOrTry)
{
    JoinCycle c;
    c.step(apAuto(0));
    ASSERT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs)), JoinAction::Scan);
    EXPECT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs + 500, true)), JoinAction::None);  // no StopScan
    EXPECT_EQ(c.phase(), JoinPhase::Scanning);
    const uint8_t order[] = {0};
    c.scanned(order, 1);
    EXPECT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs + 1000, true)), JoinAction::Try);
    EXPECT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs + 2000, true)), JoinAction::None);  // no Drop
    EXPECT_EQ(c.phase(), JoinPhase::Joining);
}

TEST(JoinCycleTest, AutoApWithClientsKeepsTheMountGates)
{
    JoinCycle c;
    c.step(apAuto(0, true));
    EXPECT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs, true, false, false, false)), JoinAction::None);  // not quiet: no scan
    ASSERT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs + 1, true)), JoinAction::Scan);
    EXPECT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs + 2, true, false, false, true, true)), JoinAction::StopScan);  // motion aborts
    EXPECT_EQ(c.step(apAuto(cfg::kAutoJoinFirstMs + 3, true)), JoinAction::None);  // motion with a phone on it: the wait restarts
    EXPECT_EQ(c.step(apAuto(2 * cfg::kAutoJoinFirstMs + 2, true)), JoinAction::Scan);  // retried once quiet for that long

    JoinCycle d;  // a try is not started while the mount is busy
    d.step(apAuto(0, true));
    ASSERT_EQ(d.step(apAuto(cfg::kAutoJoinFirstMs, true)), JoinAction::Scan);
    const uint8_t order[] = {0};
    d.scanned(order, 1);
    EXPECT_EQ(d.step(apAuto(cfg::kAutoJoinFirstMs + 100, true, false, false, false)), JoinAction::None);
    EXPECT_EQ(d.phase(), JoinPhase::Idle);
}

TEST(JoinCycleTest, OnApWithClientsStaysHeld)
{
    JoinCycle c;  // On: unchanged, no scan or join under a phone
    for (uint32_t t = 0; t < 3 * cfg::kAutoJoinScanMs; t += 1000)
        ASSERT_EQ(c.step(ap(t, true)), JoinAction::None);
}

TEST(JoinCycleTest, AutoApMotionAbortsATryWithoutCountingIt)
{
    JoinCycle c;  // a phone on Auto's access point is jogging: a join must give its channel back, as for On
    const uint8_t order[] = {0, 1};
    uint32_t t = 0;
    c.step(apAuto(t, true));
    for (int round = 0; round < cfg::kAutoJoinMaxFails + 2; ++round)
    {
        t += cfg::kAutoJoinFirstMs;
        ASSERT_EQ(c.step(apAuto(t, true)), JoinAction::Scan);
        c.scanned(order, 2);
        ASSERT_EQ(c.step(apAuto(t + 100, true)), JoinAction::Try);
        ASSERT_EQ(c.net(), 0);  // never backed off: an abort is not a failure
        EXPECT_EQ(c.step(apAuto(t + 200, true, false, true, true, true)), JoinAction::Drop);  // the mount moves
        EXPECT_EQ(c.step(apAuto(t + 300, true)), JoinAction::None);  // round over: net 1 not tried
        EXPECT_EQ(c.phase(), JoinPhase::Idle);
        t += 300;
    }
}

// Own WiFi Auto's fallback access point with a phone on it: a session, download or update that starts (work) ends a
// running scan or try as a move does, not counted as a failure; nothing starts while it runs, and the scan gap stays
// (a phone downloading now and then is not scanned under more often). Without a phone on the access point a join cuts
// nothing: work holds nothing there.
TEST(JoinCycleTest, AutoApWorkAbortsAScanOrTryWithoutCountingIt)
{
    const auto busy = [](uint32_t t, bool clients) {
        JoinInputs in = apAuto(t, clients, false, false, false);  // work: main's idle (the start gate) is false too
        in.work       = true;
        return in;
    };
    const uint8_t order[] = {0, 1};
    JoinCycle c;
    c.step(apAuto(0, true));
    uint32_t t = cfg::kAutoJoinFirstMs;
    ASSERT_EQ(c.step(apAuto(t, true)), JoinAction::Scan);
    EXPECT_EQ(c.step(busy(t + 50, true)), JoinAction::StopScan);  // a download starts mid-scan
    // Browsing Files: work on and off every 300 ms for 60 s, then off. No scan in its gaps until the gap after the cut
    // scan has passed (each one would delay the phone's next request).
    for (uint32_t u = t + 300; u < t + 60000; u += 300)
        ASSERT_EQ(c.step((u / 300) % 2 ? busy(u, true) : apAuto(u, true)), JoinAction::None) << u;
    t += cfg::kAutoJoinScanMs;
    ASSERT_EQ(c.step(apAuto(t, true)), JoinAction::Scan);  // the gap is up, work has stopped
    for (int round = 0; round < cfg::kAutoJoinMaxFails + 2; ++round)
    {
        if (round > 0)
        {
            t += cfg::kAutoJoinScanMs;
            ASSERT_EQ(c.step(apAuto(t, true)), JoinAction::Scan);
        }
        c.scanned(order, 2);
        ASSERT_EQ(c.step(apAuto(t + 100, true)), JoinAction::Try);
        ASSERT_EQ(c.net(), 0);  // never backed off: an abort is not a failure
        EXPECT_EQ(c.step(busy(t + 200, true)), JoinAction::Drop);  // a session starts mid-try
        EXPECT_EQ(c.step(apAuto(t + 300, true)), JoinAction::None);  // round over: net 1 not tried
        EXPECT_EQ(c.phase(), JoinPhase::Idle);
        // Short work bursts until the gap is up do not bring the next scan forward.
        for (uint32_t u = t + 1000; u < t + cfg::kAutoJoinScanMs; u += 1000)
            ASSERT_EQ(c.step((u / 1000) % 3 == 0 ? busy(u, true) : apAuto(u, true)), JoinAction::None) << u;
    }

    JoinCycle d;  // no phone on the access point: work cuts nothing, the try runs on
    d.step(apAuto(0));
    ASSERT_EQ(d.step(apAuto(cfg::kAutoJoinFirstMs)), JoinAction::Scan);
    EXPECT_EQ(d.step(busy(cfg::kAutoJoinFirstMs + 50, false)), JoinAction::None);
    d.scanned(order, 2);
    ASSERT_EQ(d.step(apAuto(cfg::kAutoJoinFirstMs + 100)), JoinAction::Try);
    EXPECT_EQ(d.step(busy(cfg::kAutoJoinFirstMs + 200, false)), JoinAction::None);
    EXPECT_EQ(d.phase(), JoinPhase::Joining);
}
