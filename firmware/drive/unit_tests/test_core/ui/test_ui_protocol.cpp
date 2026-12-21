// :XU / :XC bodies, the shared GoTo check, LX200 settings sets and the Polar alt row (docs/lx200-extensions.md).

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include "UiHarness.hpp"
#include "core/ui/SkyMath.hpp"
#include "core/ui/UiProtocol.hpp"

using core::GotoVerdict;
using core::Lang;
using core::SettingId;
using core::TargetCheck;
using core::UiSettings;

namespace {

constexpr char kDeg[] = "\xC2\xB0";
constexpr size_t kBody = 126;  // MeadeResponse holds 127 characters, one of them the '#'

std::string state(const MountSnapshot &m, bool have = false, int32_t ra = 0, int32_t dec = 0, bool low = false)
{
    char b[128];
    EXPECT_GT(core::formatUiState(b, sizeof b, m, have, ra, dec, low), 0u);
    return b;
}

std::string settingRow(uint8_t id, const UiSettings &s)
{
    char b[128];
    return core::formatSettingRow(b, sizeof b, id, s) ? b : "";
}

std::string steps(uint8_t axis, const MountSnapshot &m)
{
    char b[128];
    return core::formatAdjustSteps(b, sizeof b, axis, m) ? b : "";
}

bool clean(const char *s)  // a choice: no wire separator at all
{
    return !std::strpbrk(s, "|/,#");
}

bool cleanLabel(const char *s)  // a label sits between '|'s ("Dil/Lang" is fine)
{
    return !std::strpbrk(s, "|#");
}

}  // namespace

// ---------------- :XU ----------------

TEST(UiProtocolTest, StateFieldsInOrder)
{
    MountSnapshot m = base();  // Tracking, date and time set, nothing fitted beyond RA and DEC
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,-,0,0", state(m));
    m.synced = true;
    m.rebooted = true;
    m.hasAz = m.hasAlt = m.hasFocus = true;
    m.state = MountState::Parked;
    EXPECT_EQ("6,1,1,1,1,1,0,00000,11111,1,45296,-163800,0,0,11111,1,0,0,0,-,0,0", state(m, true, 45296, -163800, true));
    m.dateSet = false;
    m.timeSet = false;
    m.state = MountState::Idle;
    EXPECT_EQ("0,0,0,1,1,0,0,00000,11111,0,0,0,0,0,11111,1,c,0,0,-,0,0", state(m, false, 45296, -163800));  // no target: zeros
}

// Field 13 (v0.18): a settings change still waits for the flash write. Appended, so a 12-field reader still parses.
TEST(UiProtocolTest, StateUnsavedField)
{
    MountSnapshot m = base();
    m.unsaved = true;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,1,0,11---,1,0,0,0,-,0,0", state(m));
}

// Field 14 (v0.20): how many AZ/ALT moves the software limit refused, a count 0..9 that wraps. A client compares two reads
// (the Link: the polar loop's :MAL/:MAZ are silent, so this is how it learns a correction was refused). Appended.
TEST(UiProtocolTest, StateLimitRefusedField)
{
    MountSnapshot m = base();
    m.limitRefused = 3;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,3,11---,1,0,0,0,-,0,0", state(m));
}

TEST(UiProtocolTest, StateAxisFaults)
{
    MountSnapshot m = base();
    m.hasAz = m.hasAlt = m.hasFocus = true;
    m.faultCode = 1;
    EXPECT_EQ("1,1,1,0,0,0,1,10000,11111,0,0,0,0,0,11111,1,0,0,0,-,0,0", state(m));
    m.faultCode = 2;
    EXPECT_EQ("1,1,1,0,0,0,2,01000,11111,0,0,0,0,0,11111,1,0,0,0,-,0,0", state(m));
    m.faultCode = 3;  // another driver: which one is in its own flag (axis ids 2 AZ, 3 Focus, 4 ALT)
    m.azFault = m.focusFault = m.altFault = true;
    EXPECT_EQ("1,1,1,0,0,0,3,00111,11111,0,0,0,0,0,11111,1,0,0,0,-,0,0", state(m));
}

// Fields 15-17 (v0.20): home set since boot per axis (axis-id order, '-' = not counted: not fitted), the site set since
// boot, and the setup lock: 0 ready, else the first missing of c (date/time), s (site), h (home). Appended.
TEST(UiProtocolTest, StateHomeSiteLockFields)
{
    MountSnapshot m = base();
    m.hasAz = m.hasAlt = m.hasFocus = true;
    m.homeSet = 0x01 | 0x04;  // RA and AZ
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,10100,1,h,0,0,-,0,0", state(m));
    m.hasFocus = false;  // the Link's focus not reported: not counted
    m.homeSet = 0x1F & ~0x08;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11101,0,0,0,0,0,111-1,1,0,0,0,-,0,0", state(m));
    m.siteSet = false;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11101,0,0,0,0,0,111-1,0,s,0,0,-,0,0", state(m));
    m.dateSet = false;
    EXPECT_EQ("1,0,1,0,0,0,0,00000,11101,0,0,0,0,0,111-1,0,c,0,0,-,0,0", state(m));
}

// Field 18 (m25): the pointing model's geometry epoch, 0..65535 (bumped by every geometry change). Appended.
TEST(UiProtocolTest, StatePointingEpochField)
{
    MountSnapshot m = base();
    m.pmEpoch       = 65535;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,65535,0,-,0,0", state(m));
}

// Field 19: STOPs since boot, 0..255 wrapping (Mount wraps the uint8_t), appended after pmEpoch: a reader of 18 fields
// still finds pmEpoch where it was.
TEST(UiProtocolTest, StateStopCountField)
{
    MountSnapshot m = base();
    m.stops = 1;
    m.pmEpoch = 7;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,7,1,-,0,0", state(m));
    m.stops = 255;
    m.siteSet = false;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,0,s,7,255,-,0,0", state(m));
}

// Field 20: the Link's saved-network list the Drive holds (its tag, 3 digits), '-' none. A Link reads the field's
// presence as "this Drive takes :XNS and :XNC".
TEST(UiProtocolTest, StateNetsField)
{
    MountSnapshot m = base();
    m.net.tag = 7;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,007,0,0", state(m));
    m.net.tag = 999;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,999,0,0", state(m));
}

// Field 21 (m15): a move started on the Drive's LCD runs (LX200 moves are refused meanwhile).
TEST(UiProtocolTest, StateLcdField)
{
    MountSnapshot m = base();
    m.lcdMove = true;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,-,1,0", state(m));
}

// The LCD-move flag: on from the LCD's start until the mount was seen moving and then not (or 500 ms with no motion
// seen: a step too short to show); a STOP ends it at once.
TEST(UiProtocolTest, LcdMoveLatch)
{
    core::LcdMoveLatch l;
    EXPECT_FALSE(l.update(MountState::Slewing, 0));  // never started: an LX200 move is not the LCD's
    l.start(1000);
    EXPECT_TRUE(l.update(MountState::Idle, 1000));  // the snapshot lags: not seen yet
    EXPECT_TRUE(l.update(MountState::Tracking, 1499));
    EXPECT_FALSE(l.update(MountState::Idle, 1500));  // never seen moving: 500 ms
    EXPECT_FALSE(l.update(MountState::Slewing, 1600));  // and it stays off

    l.start(2000);  // a GoTo: on for the whole slew, off in the same evaluation that sees it end in tracking
    EXPECT_TRUE(l.update(MountState::Slewing, 2010));
    EXPECT_TRUE(l.update(MountState::Slewing, 60000));
    EXPECT_FALSE(l.update(MountState::Tracking, 60001));

    for (MountState moving : {MountState::Jogging, MountState::Homing, MountState::Parking})
    {
        l.start(0);
        EXPECT_TRUE(l.update(moving, 5000));
    }
    for (MountState ended : {MountState::Idle, MountState::Parked, MountState::Fault})
    {
        l.start(0);
        EXPECT_TRUE(l.update(MountState::Jogging, 1));
        EXPECT_FALSE(l.update(ended, 2));
    }

    l.start(3000);  // STOP: at once, also while the axes still slow down
    EXPECT_TRUE(l.update(MountState::Slewing, 3010));
    l.stop();
    EXPECT_FALSE(l.update(MountState::Slewing, 3011));

    l.start(0xFFFFFF00u);  // millis() wraps
    EXPECT_TRUE(l.update(MountState::Idle, 0xFFFFFF00u + 499u));
    EXPECT_FALSE(l.update(MountState::Idle, 0xFFFFFF00u + 500u));
}

// Field 22 (m15): LCD-move starts, once per start (also a step too short to show motion), never by a STOP or an update,
// wrapping as field 19.
TEST(UiProtocolTest, LcdMoveStartsCount)
{
    core::LcdMoveLatch l;
    EXPECT_EQ(0, l.starts);
    l.start(0);
    EXPECT_FALSE(l.update(MountState::Idle, 500));  // too short to show: it still counted
    EXPECT_EQ(1, l.starts);
    l.start(1000);
    EXPECT_TRUE(l.update(MountState::Slewing, 1010));
    l.stop();
    EXPECT_FALSE(l.update(MountState::Slewing, 1020));
    EXPECT_EQ(2, l.starts);
    for (int i = 0; i < 254; ++i)
        l.start(2000);
    EXPECT_EQ(0, l.starts);  // 256 starts: wrapped
    MountSnapshot m = base();
    m.lcdStarts = 7;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,-,0,7", state(m));
    m.lcdStarts = 255;
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,-,0,255", state(m));
}

// The :XU reply that first shows an LCD GoTo ended (state Tracking) already shows lcd 0: the Link's automatic Centre
// after the GoTo is never refused.
TEST(UiProtocolTest, LcdGotoEndShowsInTheSameReply)
{
    core::LcdMoveLatch l;
    MountSnapshot m = base();
    l.start(0);
    m.state = MountState::Slewing;
    m.lcdMove = l.update(m.state, 100);
    EXPECT_EQ("2,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,-,1,0", state(m));
    m.state = MountState::Tracking;
    m.lcdMove = l.update(m.state, 200);
    EXPECT_EQ("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0,0,0,-,0,0", state(m));
}

namespace {
std::string reply(core::NetStatus &n, unsigned ch, uint32_t now)
{
    char b[16];
    core::netReply(n, ch, now, b, sizeof b);
    return b;
}
}  // namespace

// :XNS: a list counts once each of its entries came; a new tag starts over and, until it is complete, no list is shown
// or joinable (no entry of the old list can stand for a new one).
TEST(UiProtocolTest, NetListLoadsByTag)
{
    core::NetStatus n{};
    EXPECT_EQ(-1, n.tag);
    core::netListEntry(n, 42, 2, 1, true, "Phone", 0);
    EXPECT_EQ(-1, n.tag);  // entry 0 missing
    EXPECT_EQ(0, n.nets);
    core::netListEntry(n, 42, 2, 0, false, "Home Net", 0);
    EXPECT_EQ(42, n.tag);
    EXPECT_EQ(2, n.nets);
    EXPECT_STREQ("Home Net", n.net[0]);
    EXPECT_STREQ("Phone", n.net[1]);
    EXPECT_EQ(0x2, n.joinedBits);
    core::netListEntry(n, 43, 2, 1, false, "Other", 0);  // a new list starts: the old one is gone at once
    EXPECT_EQ(-1, n.tag);
    EXPECT_EQ(0, n.nets);
    n.channel = 0;  // the Link reports: still nothing to join while the new list loads
    core::netJoin(n, 0, 0);
    EXPECT_EQ(-1, n.joinOrder);
    core::netListEntry(n, 43, 2, 0, false, "Cafe", 0);
    EXPECT_EQ(43, n.tag);
    EXPECT_EQ(2, n.nets);
    EXPECT_STREQ("Cafe", n.net[0]);
    EXPECT_STREQ("Other", n.net[1]);
    EXPECT_EQ(0, n.joinedBits);
    core::netListEntry(n, 44, 0, 0, false, "", 0);  // empty
    EXPECT_EQ(44, n.tag);
    EXPECT_EQ(0, n.nets);
    core::netListEntry(n, 45, 9, 8, false, "Past the cap", 0);  // a longer list than the LCD shows: entries past 5 ignored
    for (unsigned i = 0; i < 5; ++i)
        core::netListEntry(n, 45, 9, i, false, "N", 0);
    EXPECT_EQ(45, n.tag);
    EXPECT_EQ(core::kNetsMax, n.nets);
}

// :XNC: the reply is the channel the Link is to use, plus a join order. Orders go out in kNetOrderSends replies (a reply
// may be lost; a pick the Link reports back ends at once), expire after kNetOrderMs, and need the Link to report
// (netsFresh). Without :XNC for kNoBridgeMs the list and orders go.
TEST(UiProtocolTest, NetOrdersRideTheChannelReply)
{
    core::NetStatus n{};
    core::netPickChannel(n, 1, 0);  // no Link yet: ignored
    core::netJoin(n, 0, 0);
    EXPECT_EQ("0", reply(n, 0, 100));
    EXPECT_TRUE(core::netsFresh(n));
    core::netListEntry(n, 42, 2, 0, false, "A", 100);
    core::netListEntry(n, 42, 2, 1, false, "B", 100);
    core::netJoin(n, 1, 200);
    core::netPickChannel(n, 1, 200);
    EXPECT_EQ("1J1042", reply(n, 0, 300));
    EXPECT_EQ(1, n.channel);  // shown at once
    EXPECT_EQ("1J1042", reply(n, 0, 400));  // the Link has not switched yet: again
    EXPECT_EQ("1J1042", reply(n, 0, 500));  // the third and last
    EXPECT_EQ("0", reply(n, 0, 600));  // dropped: the Link's own channel again
    core::netPickChannel(n, 1, 700);
    EXPECT_EQ("1", reply(n, 0, 800));
    EXPECT_EQ("1", reply(n, 1, 900));  // the Link reports Beta: taken, no more resends
    EXPECT_EQ(-1, n.chanOrder);
    EXPECT_EQ("0", reply(n, 0, 1000));  // a phone switched it back: the Link's word now
    core::netJoin(n, 2, 1000);  // no such entry
    EXPECT_EQ("0", reply(n, 0, 1100));
    core::netJoin(n, 0, 2000);
    EXPECT_EQ("0", reply(n, 0, 2000 + core::kNetOrderMs));  // too old: dropped
    core::expireNet(n, 2000 + core::kNetOrderMs + core::kNoBridgeMs);
    EXPECT_FALSE(core::netsFresh(n));
    EXPECT_EQ(-1, n.tag);
    EXPECT_EQ(0, n.nets);
}

// One rule for the LCD and LX200: clock, then site, then home; home counts every fitted axis (Focus while it is shown).
TEST(UiProtocolTest, SetupLockOrderAndCountedAxes)
{
    using core::SetupLock;
    MountSnapshot m = base();  // RA and DEC only
    m.homeSet = 0x03;
    EXPECT_TRUE(core::homeReady(m));
    EXPECT_EQ(SetupLock::None, core::setupLock(m));
    m.hasFocus = true;  // the Link reports its focus (:XNF within 5 s): Focus counts
    EXPECT_FALSE(core::homeReady(m));
    EXPECT_EQ(SetupLock::Home, core::setupLock(m));
    m.homeSet |= 0x08;
    EXPECT_TRUE(core::homeReady(m));
    m.hasAz = m.hasAlt = true;
    EXPECT_EQ(SetupLock::Home, core::setupLock(m));
    m.homeSet = 0x1F;
    EXPECT_EQ(SetupLock::None, core::setupLock(m));
    m.homeSet = 0x1E;  // RA missing
    EXPECT_EQ(SetupLock::Home, core::setupLock(m));
    m.siteSet = false;
    EXPECT_EQ(SetupLock::Site, core::setupLock(m));
    m.timeSet = false;
    EXPECT_EQ(SetupLock::Clock, core::setupLock(m));
    m = base();
    m.dateSet = false;
    EXPECT_EQ(SetupLock::Clock, core::setupLock(m));
}

// :XHP: idle only (as the LCD's Set home), a fitted axis; -1 = all axes.
TEST(UiProtocolTest, SetHomeAllowed)
{
    MountSnapshot m = base();
    EXPECT_FALSE(core::setHomeAllowed(m, 0));  // tracking
    m.state = MountState::Idle;
    EXPECT_TRUE(core::setHomeAllowed(m, 0));
    EXPECT_TRUE(core::setHomeAllowed(m, 1));
    EXPECT_TRUE(core::setHomeAllowed(m, -1));
    EXPECT_FALSE(core::setHomeAllowed(m, 2));  // AZ not fitted
    EXPECT_FALSE(core::setHomeAllowed(m, 3));  // no focus shown
    m.hasFocus = true;
    EXPECT_TRUE(core::setHomeAllowed(m, 3));
    EXPECT_FALSE(core::setHomeAllowed(m, 5));
    EXPECT_FALSE(core::setHomeAllowed(m, -2));
    m.state = MountState::Jogging;
    EXPECT_FALSE(core::setHomeAllowed(m, -1));
}

TEST(UiProtocolTest, StateWorstCaseFits)
{
    MountSnapshot m = base();
    m.state = MountState::Fault;
    m.faultCode = 255;
    m.limitRefused = 9;
    m.stops = 255;
    m.pmEpoch = 65535;
    m.net.tag = 999;
    m.lcdMove = true;
    m.lcdStarts = 255;
    char b[128];
    const size_t n = core::formatUiState(b, sizeof b, m, true, 86399, -324000, true);
    EXPECT_GT(n, 0u);
    EXPECT_LE(n, kBody);
    EXPECT_EQ(nullptr, std::strchr(b, '#'));
    EXPECT_EQ(0u, core::formatUiState(b, 10, m, true, 86399, -324000, true));  // too small: nothing
}

// ---------------- :XC ----------------

TEST(UiProtocolTest, SettingRowsExact)
{
    UiSettings s;
    EXPECT_EQ("0,E,0,1,0,0,S,lang,|Dil/Lang|Dil/Lang|English/Turkce|English/Turkce|0", settingRow(0, s));
    EXPECT_EQ("1,I,-10,30,0,0,S,minalt,deg|Min alt|Min yukseklik|||0", settingRow(1, s));
    EXPECT_EQ("2,B,0,1,1,1,S,beep,|Beep|Bip|Off/On|Kapali/Acik|0", settingRow(2, s));
    EXPECT_EQ("3,E,0,4,0,0,S,supply,|Supply|Besleme|Auto/12 V/15 V/20 V/24 V|Otomatik/12 V/15 V/20 V/24 V|0", settingRow(3, s));
    EXPECT_EQ("4,E,0,2,0,0,N,ownwifi,|Own WiFi|Kendi WiFi|Auto/On/Off|Otomatik/Acik/Kapali|0", settingRow(4, s));
    // Retired (the MPU-6050 level): key, range and value kept, no label, group L
    EXPECT_EQ("5,I,-2000,2000,0,0,L,lvlalt,deg|||||2", settingRow(5, s));
    EXPECT_EQ("6,I,-1800,1800,0,0,L,lvlra,deg|||||1", settingRow(6, s));
    EXPECT_EQ("7,I,5,100,10,10,L,lvltol,deg|||||2", settingRow(7, s));
    s.set(SettingId::MinAlt, -10);
    EXPECT_EQ("1,I,-10,30,0,-10,S,minalt,deg|Min alt|Min yukseklik|||0", settingRow(1, s));
    s.set(SettingId::RetiredLvlAlt, -1234);
    EXPECT_EQ("5,I,-2000,2000,0,-1234,L,lvlalt,deg|||||2", settingRow(5, s));
    EXPECT_EQ("", settingRow(static_cast<uint8_t>(SettingId::Count), s));
    EXPECT_EQ("", settingRow(255, s));
}

// Every row fits the reply in both languages, with exactly the separators the format has.
TEST(UiProtocolTest, EveryRowFitsAndLabelsAreClean)
{
    UiSettings s;
    for (uint8_t id = 0; id < static_cast<uint8_t>(SettingId::Count); ++id)
    {
        const SettingId sid = static_cast<SettingId>(id);
        const core::SettingRow &r = core::settingRow(sid);
        for (int v = r.min; v <= r.max; v += (r.max - r.min > 100 ? 37 : 1))
        {
            s.set(sid, v);
            const std::string row = settingRow(id, s);
            ASSERT_FALSE(row.empty()) << int(id);
            EXPECT_LE(row.size(), kBody) << row;
            EXPECT_EQ(std::string::npos, row.find('#')) << row;
            size_t pipes = 0;
            for (char c : row)
                pipes += c == '|';
            EXPECT_EQ(5u, pipes) << row;
            if (r.type != core::SettingType::Int)
                for (Lang l : {Lang::EN, Lang::TR})
                {
                    EXPECT_STRNE("", core::settingChoice(sid, v, l)) << int(id) << " " << v;
                    EXPECT_TRUE(clean(core::settingChoice(sid, v, l))) << core::settingChoice(sid, v, l);
                }
        }
        for (Lang l : {Lang::EN, Lang::TR})
            EXPECT_TRUE(cleanLabel(core::uiText(r.label, l))) << core::uiText(r.label, l);
        EXPECT_TRUE(clean(r.key) && cleanLabel(r.unit) && !std::strchr(r.unit, ',') && std::strlen(r.key) > 0);  // "st/s" is fine
        EXPECT_TRUE(r.min >= -9999 && r.max <= 9999);  // :XCS takes at most 4 digits
        EXPECT_TRUE(r.decimals == 0 || r.type == core::SettingType::Int);
        EXPECT_STREQ("", core::settingChoice(sid, r.max + 1, Lang::EN));
    }
}

// ---------------- :XCA ----------------

TEST(UiProtocolTest, AdjustStepLists)
{
    MountSnapshot m = base();
    m.stepsPerDeg[0] = 1422.22f;
    m.stepsPerDeg[1] = 2133.34f;
    m.stepsPerDeg[2] = -77.0f;  // a reversed axis keeps its sign
    m.stepsPerDeg[4] = NAN;
    m.hasAz = true;
    EXPECT_EQ("r,1,1422.2,2|10,100,1000,10000,50000", steps(0, m));
    EXPECT_EQ("d,1,2133.3,2|10,100,1000,10000,50000", steps(1, m));
    EXPECT_EQ("z,1,-77.0,2|100,1000,10000,60000,300000", steps(2, m));
    EXPECT_EQ("f,0,0.0,2|1,10,100,1000,10000", steps(3, m));
    EXPECT_EQ("l,0,0.0,2|100,1000,10000,60000,300000", steps(4, m));
    EXPECT_EQ("", steps(5, m));
}

// ---------------- :MS ----------------

TEST(UiProtocolTest, GotoVerdictMatchesTheLcdCheck)
{
    MountSnapshot m = base();
    const int32_t ra = m.raSeconds, dec = m.decArcSec;
    EXPECT_EQ(TargetCheck::Ok, core::gotoTargetCheck(m, ra, dec, 0));
    EXPECT_EQ(GotoVerdict::Ok, core::gotoVerdict(m, ra, dec, 0));
    EXPECT_EQ(GotoVerdict::BelowMinAlt, core::gotoVerdict(m, ra, -60 * 3600, 0));
    EXPECT_EQ(GotoVerdict::BelowMinAlt, core::gotoVerdict(m, ra, dec, 60));  // the minimum altitude is the setting's

    float sra, sdec;
    core::sunRaDec(2026, 11, 10, 20.0f + 41.0f / 60.0f, sra, sdec);  // 23:41 local, UTC+3
    EXPECT_EQ(GotoVerdict::NearSun, core::gotoVerdict(m, static_cast<int32_t>(sra * 3600), static_cast<int32_t>(sdec * 3600) + 5 * 3600, 0));

    m.year = 2150;
    EXPECT_EQ(GotoVerdict::Invalid, core::gotoVerdict(m, ra, dec, 0));
    m = base();
    m.timeSet = false;
    EXPECT_EQ(GotoVerdict::NoClock, core::gotoVerdict(m, ra, dec, 0));
    m = base();
    m.dateSet = false;
    EXPECT_EQ(GotoVerdict::NoClock, core::gotoVerdict(m, ra, dec, 0));
    m.faultCode = 2;  // a fault wins
    EXPECT_EQ(GotoVerdict::Fault, core::gotoVerdict(m, ra, dec, 0));
    m = base();
    m.state = MountState::Fault;
    EXPECT_EQ(GotoVerdict::Fault, core::gotoVerdict(m, ra, dec, 0));
    m = base();  // v0.20: the site and home since boot too, after the clock
    m.siteSet = false;
    EXPECT_EQ(GotoVerdict::NoSite, core::gotoVerdict(m, ra, dec, 0));
    m.timeSet = false;
    EXPECT_EQ(GotoVerdict::NoClock, core::gotoVerdict(m, ra, dec, 0));
    m = base();
    m.homeSet = 0x01;
    EXPECT_EQ(GotoVerdict::NoHome, core::gotoVerdict(m, ra, dec, 0));
    m.faultCode = 1;
    EXPECT_EQ(GotoVerdict::Fault, core::gotoVerdict(m, ra, dec, 0));
}

// ---------------- :XCS through the controller ----------------

TEST(UiProtocolTest, ApplySettingRangesAndLanguage)
{
    Ui u;
    u.tick();
    EXPECT_FALSE(u.ui.applySetting(SettingId::MinAlt, 31));
    EXPECT_FALSE(u.ui.applySetting(SettingId::MinAlt, -11));
    EXPECT_FALSE(u.ui.applySetting(SettingId::Count, 0));
    EXPECT_EQ(0, u.ui.settings().get(SettingId::MinAlt));
    EXPECT_TRUE(u.ui.applySetting(SettingId::MinAlt, 12));
    EXPECT_EQ(12, u.ui.settings().get(SettingId::MinAlt));
    EXPECT_TRUE(u.ui.applySetting(SettingId::Language, 1));
    u.tick(10);
    EXPECT_TRUE(u.drew("tikla: menu") || u.drew("TARIH/SAAT GIR"));  // the LCD is Turkish at once
    EXPECT_TRUE(u.ui.applySetting(SettingId::Beep, 0));
    EXPECT_TRUE(u.ui.applySetting(SettingId::OwnWifi, 2));
    uint8_t b[UiSettings::kStoreBytes];
    u.ui.settings().save(b);  // what the adapter stores
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(12, r.get(SettingId::MinAlt));
    EXPECT_EQ(2, r.get(SettingId::OwnWifi));
}

TEST(UiProtocolTest, ApplySupplyAsTheLcdDoes)
{
    Ui u;  // no sense input, 24 V applied
    u.tick();
    u.actions();
    EXPECT_FALSE(u.ui.applySetting(SettingId::Supply, 0));  // no Auto without a sense input
    EXPECT_TRUE(u.ui.applySetting(SettingId::Supply, 2));   // 15 V
    bool f = false;
    UiAction a{};
    f = Ui::find(u.acts(), Kind::SetSupplyVoltage, a);
    ASSERT_TRUE(f);
    EXPECT_EQ(15, a.a);
    u.m.supplyVoltage = 15;  // the adapter applied it
    u.tick(10);
    EXPECT_EQ(2, u.ui.settings().get(SettingId::Supply));

    u.state(MountState::Slewing);
    EXPECT_FALSE(u.ui.applySetting(SettingId::Supply, 1));  // never while moving
    EXPECT_TRUE(u.ui.applySetting(SettingId::MinAlt, 5));    // other rows are fine

    Ui s;
    s.m.supplySense = true;
    s.m.supplyVoltage = 12;
    s.tick();
    EXPECT_TRUE(s.ui.applySetting(SettingId::Supply, 4));
    EXPECT_TRUE(s.ui.applySetting(SettingId::Supply, 0));  // with a sense input Auto is allowed
    EXPECT_EQ(0, s.ui.settings().get(SettingId::Supply));
}

TEST(UiProtocolTest, NoteTargetIsTheLastTarget)
{
    Ui u;
    u.m.hasTarget = false;
    u.tick();
    int32_t ra = 1, dec = 1;
    EXPECT_FALSE(u.ui.lastTarget(ra, dec));
    u.ui.noteTarget(3600, -7200);
    EXPECT_TRUE(u.ui.lastTarget(ra, dec));
    EXPECT_EQ(3600, ra);
    EXPECT_EQ(-7200, dec);
}

// ---------------- Polar alt row ----------------

TEST(UiProtocolTest, PolarAltRowIsReadOnly)
{
    Ui u;
    u.m.latArcSec = -(33 * 3600 + 3 * 60);  // 33 03' S: 33.05 -> 33.1
    u.tick();
    u.click();  // menu
    u.turn(4);
    u.click();  // Settings
    u.click();  // Setup
    EXPECT_TRUE(u.drew((std::string("Polar alt") + std::string(19 - 9 - 5, ' ') + "33.1" + kDeg).c_str()));
    u.turn(4);
    u.actions();
    u.click();  // nothing opens
    EXPECT_TRUE(u.drew("SETUP"));
    for (Kind k : u.actions())
        EXPECT_EQ(Kind::Beep, k);
    EXPECT_EQ(0, u.c.violations);
}
