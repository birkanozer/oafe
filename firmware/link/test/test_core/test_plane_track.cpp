#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

#include "core/PlaneTrack.hpp"

using namespace bridge;

namespace
{
constexpr double kRad = 3.14159265358979323846 / 180;
constexpr int64_t kUtc = 1796015670501;  // 2026-11-30
constexpr uint32_t kT0 = 100000;

// A plane `km` from the site (lat 40, lon 30) on bearing `bearing`, at `alt` metres, flying `track` at `gs` m/s.
Plane plane(double bearing, double km, double alt, double track = 0, double gs = 100)
{
    Plane p{};
    std::strcpy(p.hex, "abc123");
    const double d = km * 1000 / 6371000.0;
    p.lat   = 40 + d * std::cos(bearing * kRad) / kRad;
    p.lon   = 30 + d * std::sin(bearing * kRad) / std::cos(40 * kRad) / kRad;
    p.alt   = alt;
    p.gs    = static_cast<float>(gs);
    p.track = static_cast<float>(track);
    p.vel   = true;
    return p;
}

TrackStart startAt(int minAlt = 10)
{
    TrackStart s{};
    std::strcpy(s.hex, "abc123");
    s.site   = Site{40, 30, 0};
    s.utcMs  = kUtc;
    s.atMs   = kT0;
    s.minAlt = minAlt;
    return s;
}

std::string next(PlaneTrack &t, uint32_t now, uint32_t epoch = 7)
{
    char out[40];
    const size_t n = t.next(now, epoch, out, sizeof(out));
    return std::string(out, n);
}
void reply(PlaneTrack &t, const std::string &r)
{
    t.reply(r.data(), r.size());
}

// :Sr hh:mm:ss -> seconds of time; :Sd sdd*mm:ss -> arc-seconds
int32_t raSec(const std::string &sr)
{
    int h, m, s;
    EXPECT_EQ(std::sscanf(sr.c_str(), ":Sr%d:%d:%d#", &h, &m, &s), 3) << sr;
    return h * 3600 + m * 60 + s;
}
int32_t decSec(const std::string &sd)
{
    char sign;
    int d, m, s;
    EXPECT_EQ(std::sscanf(sd.c_str(), ":Sd%c%d*%d:%d#", &sign, &d, &m, &s), 4) << sd;
    return (sign == '-' ? -1 : 1) * (d * 3600 + m * 60 + s);
}

// One whole update: :Sr, :Sd, the :XU poll's reply (xu), :MS (answered with ms). Returns the target sent.
std::pair<int32_t, int32_t> update(PlaneTrack &t, uint32_t now, const std::string &xu, const std::string &ms = "0")
{
    const std::string sr = next(t, now);
    EXPECT_EQ(sr.rfind(":Sr", 0), 0u) << sr;
    EXPECT_EQ(next(t, now), "");  // one command at a time
    reply(t, "1");
    const std::string sd = next(t, now);
    EXPECT_EQ(sd.rfind(":Sd", 0), 0u) << sd;
    reply(t, "1");
    EXPECT_FALSE(t.wantsXu());
    EXPECT_EQ(next(t, now), "");  // the :XU step sends nothing: it waits for the bridge's one :XU# poll
    EXPECT_TRUE(t.wantsXu());
    reply(t, xu);
    EXPECT_FALSE(t.wantsXu());
    if (t.state() == TrackState::Running)
    {
        EXPECT_EQ(next(t, now), ":MS#");
        reply(t, ms);
    }
    return {raSec(sr), decSec(sd)};
}
std::string xuTracking(int state, int32_t ra, int32_t dec)
{
    return std::to_string(state) + ",1,1,0,0,0,0,00000,11000,1," + std::to_string(ra) + "," + std::to_string(dec) + "#";
}
const std::string kXuIdle = "0,1,1,0,0,0,0,00000,11000,0,0,0#";
}  // namespace

TEST(PlaneTrackTest, UpdatesTheTargetEverySecond)
{
    PlaneTrack t;
    EXPECT_EQ(t.state(), TrackState::Idle);
    EXPECT_EQ(next(t, kT0), "");  // nothing before a start
    t.start(startAt(), 7, kT0);
    // 17 km east at 10 km: ~30 deg up, Dec ~ +19, hour angle ~ -4.4 h (well inside the firmware's normal RA range)
    t.fix({plane(90, 17, 10000), kT0});
    const auto first = update(t, kT0, kXuIdle);
    EXPECT_EQ(t.state(), TrackState::Running);
    EXPECT_NEAR(first.second / 3600.0, 19, 2);

    // The target sent is the plane's position kTrackLeadMs ahead, converted with the phone's clock.
    double lat, lon, h, ra, dec;
    deadReckon(plane(90, 17, 10000), cfg::kTrackLeadMs / 1000.0, lat, lon, h);
    const Look l = lookAngle(Site{40, 30, 0}, lat, lon, h);
    altAzToRaDec(l.el, l.az, 40, gmstDeg(jdFromUnixMs(kUtc + cfg::kTrackLeadMs)) + 30, ra, dec);
    EXPECT_NEAR(first.first, ra * 240, 1.01);
    EXPECT_NEAR(first.second, dec * 3600, 1.01);

    EXPECT_EQ(next(t, kT0 + cfg::kTrackPeriodMs - 1), "");  // bounded rate
    t.fix({plane(90, 17, 10000), kT0 + 900});
    const auto second = update(t, kT0 + cfg::kTrackPeriodMs, xuTracking(2, first.first, first.second));
    EXPECT_EQ(t.state(), TrackState::Running);
    EXPECT_NE(second, first);
    update(t, kT0 + 2 * cfg::kTrackPeriodMs, xuTracking(1, second.first, second.second));  // arrived: tracking
    EXPECT_EQ(t.state(), TrackState::Running);

    char js[200];
    ASSERT_GT(t.json(js, sizeof(js)), 0u);
    EXPECT_EQ(std::string(js).rfind("{\"state\":\"running\",\"hex\":\"abc123\",\"end\":\"\",\"msg\":\"\",\"el\":", 0), 0u);
    EXPECT_NE(std::string(js).find("\"n\":3}"), std::string::npos);

    t.stop(TrackEnd::User);
    EXPECT_EQ(t.state(), TrackState::Ended);
    EXPECT_EQ(t.end(), TrackEnd::User);
    EXPECT_TRUE(t.takeStop());
    EXPECT_FALSE(t.takeStop());  // once
    EXPECT_EQ(next(t, kT0 + 5000), "");
    t.stop(TrackEnd::Stale);  // already ended: kept
    EXPECT_EQ(t.end(), TrackEnd::User);
}

TEST(PlaneTrackTest, AnyStopOrClientMotionEndsItForGood)
{
    PlaneTrack t;
    t.start(startAt(), 7, kT0);
    t.fix({plane(90, 17, 10000), kT0});
    update(t, kT0, kXuIdle);
    EXPECT_EQ(next(t, kT0 + 1000, 8), "");  // the arbiter's counter moved
    EXPECT_EQ(t.state(), TrackState::Ended);
    EXPECT_EQ(t.end(), TrackEnd::Interrupted);
    EXPECT_FALSE(t.takeStop());  // whoever stopped or moved it owns the mount now

    t.start(startAt(), 7, kT0);  // a GoTo the arbiter dropped for a STOP
    t.fix({plane(90, 17, 10000), kT0});
    update(t, kT0, kXuIdle, "1Stopped#");
    EXPECT_EQ(t.end(), TrackEnd::Interrupted);
    EXPECT_FALSE(t.takeStop());
}

TEST(PlaneTrackTest, TheLcdStoppingOrMovingTheMountEndsIt)
{
    PlaneTrack t;
    t.start(startAt(), 7, kT0);
    t.fix({plane(90, 17, 10000), kT0});
    const auto first = update(t, kT0, kXuIdle);
    update(t, kT0 + 1000, kXuIdle);  // idle after our GoTo: the LCD's STOP
    EXPECT_EQ(t.end(), TrackEnd::Mount);
    EXPECT_FALSE(t.takeStop());

    for (const std::string &xu : {xuTracking(2, first.first + 100, first.second),  // the LCD's GoTo elsewhere
                                  xuTracking(3, first.first, first.second),        // jogging
                                  std::string("2,1,1,0,0,0,1,10000,11000,1,0,0#"),  // fault
                                  std::string("garbage#")})
    {
        t.start(startAt(), 7, kT0);
        t.fix({plane(90, 17, 10000), kT0});
        const auto f = update(t, kT0, kXuIdle);
        EXPECT_EQ(f, first);
        update(t, kT0 + 1000, xu);
        EXPECT_EQ(t.end(), TrackEnd::Mount) << xu;
    }

    t.start(startAt(), 7, kT0);  // a GoTo of someone else under way at the start: not ours to take over
    t.fix({plane(90, 17, 10000), kT0});
    update(t, kT0, xuTracking(2, 0, 0));
    EXPECT_EQ(t.end(), TrackEnd::Mount);
}

TEST(PlaneTrackTest, EndsOnBadDataAndStopsTheMount)
{
    PlaneTrack t;
    t.start(startAt(), 7, kT0);
    EXPECT_EQ(next(t, kT0), "");  // no position yet: the next fetch brings it
    EXPECT_EQ(t.state(), TrackState::Running);
    t.fix({plane(90, 17, 10000), kT0 + 3000});
    EXPECT_EQ(next(t, kT0 + 3000).rfind(":Sr", 0), 0u);
    t.start(startAt(), 7, kT0);
    EXPECT_EQ(next(t, kT0 + cfg::kTrackStaleMs - 1), "");
    EXPECT_EQ(t.state(), TrackState::Running);
    EXPECT_EQ(next(t, kT0 + cfg::kTrackStaleMs), "");  // none came
    EXPECT_EQ(t.end(), TrackEnd::Stale);
    EXPECT_TRUE(t.takeStop());

    t.start(startAt(), 7, kT0);
    t.fix({plane(90, 17, 10000), kT0});
    update(t, kT0, kXuIdle);
    EXPECT_EQ(next(t, kT0 + cfg::kTrackStaleMs + 1), "");  // the fix aged
    EXPECT_EQ(t.end(), TrackEnd::Stale);
    EXPECT_TRUE(t.takeStop());

    Plane slow = plane(90, 17, 10000);
    slow.vel   = false;  // no track or speed: nothing to predict with
    t.start(startAt(), 7, kT0);
    t.fix({slow, kT0});
    EXPECT_EQ(next(t, kT0), "");
    EXPECT_EQ(t.end(), TrackEnd::Stale);

    t.start(startAt(40), 7, kT0);  // 30 deg up, minimum altitude 40
    t.fix({plane(90, 17, 10000), kT0});
    EXPECT_EQ(next(t, kT0), "");
    EXPECT_EQ(t.end(), TrackEnd::Low);
    EXPECT_TRUE(t.takeStop());

    t.start(startAt(), 7, kT0);  // 1 km away at 1 km, 250 m/s: about 10 deg/s
    t.fix({plane(90, 1, 1000, 0, 250), kT0});
    EXPECT_EQ(next(t, kT0), "");
    EXPECT_EQ(t.end(), TrackEnd::Fast);

    t.start(startAt(), 7, kT0);  // south-south-east, 30 deg up: hour angle ~ -1.2 h, next to where the firmware flips
    t.fix({plane(160, 17, 10000), kT0});
    EXPECT_EQ(next(t, kT0), "");
    EXPECT_EQ(t.end(), TrackEnd::Limit);
    EXPECT_TRUE(t.takeStop());
}

TEST(PlaneTrackTest, NonFiniteDataNeverMakesATarget)
{
    const double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
    for (int k = 0; k < 6; ++k)  // fields a broken record could carry if it ever got past parsePlane
    {
        Plane p = plane(90, 17, 10000);
        if (k == 0) p.lat = nan;
        if (k == 1) p.lon = inf;
        if (k == 2) p.alt = nan;
        if (k == 3) p.gs = std::numeric_limits<float>::infinity();
        if (k == 4) p.track = std::numeric_limits<float>::quiet_NaN();
        if (k == 5) p.vr = std::numeric_limits<float>::quiet_NaN();
        PlaneTrack t;
        t.start(startAt(), 7, kT0);
        t.fix({p, kT0});
        EXPECT_EQ(next(t, kT0), "") << k;
        EXPECT_EQ(t.state(), TrackState::Ended) << k;
        EXPECT_TRUE(t.takeStop()) << k;
    }
    TrackStart s = startAt();  // a broken site too
    s.site.lat   = nan;
    PlaneTrack t;
    t.start(s, 7, kT0);
    t.fix({plane(90, 17, 10000), kT0});
    EXPECT_EQ(next(t, kT0), "");
    EXPECT_EQ(t.state(), TrackState::Ended);
}

TEST(PlaneTrackTest, RefusalsNoReplyAndTimeout)
{
    PlaneTrack t;
    t.start(startAt(), 7, kT0);
    t.fix({plane(90, 17, 10000), kT0});
    update(t, kT0, kXuIdle, "1Below minimum altitude#");
    EXPECT_EQ(t.end(), TrackEnd::Refused);
    EXPECT_STREQ(t.refusal(), "Below minimum altitude");
    EXPECT_TRUE(t.takeStop());

    t.start(startAt(), 7, kT0);
    t.fix({plane(90, 17, 10000), kT0});
    EXPECT_EQ(next(t, kT0).rfind(":Sr", 0), 0u);
    reply(t, "0");
    EXPECT_EQ(t.end(), TrackEnd::Refused);
    EXPECT_STREQ(t.refusal(), "");

    t.start(startAt(), 7, kT0);
    t.fix({plane(90, 17, 10000), kT0});
    EXPECT_EQ(next(t, kT0).rfind(":Sr", 0), 0u);
    t.unanswered();
    EXPECT_EQ(t.end(), TrackEnd::NoReply);
    EXPECT_TRUE(t.takeStop());

    t.start(startAt(), 7, kT0);
    uint32_t now = kT0;
    for (; t.state() == TrackState::Running && now < kT0 + cfg::kTrackMaxMs + 5000; now += cfg::kTrackPeriodMs)
    {
        t.fix({plane(90, 17, 10000, 0, 1), now});  // a near-still plane, always fresh
        const std::string sr = next(t, now);
        if (sr.empty())
            break;
        reply(t, "1");
        const std::string sd = next(t, now);
        reply(t, "1");
        next(t, now);
        reply(t, now == kT0 ? kXuIdle : xuTracking(1, raSec(sr), decSec(sd)));
        next(t, now);
        reply(t, "0");
    }
    EXPECT_EQ(t.end(), TrackEnd::Timeout);
    EXPECT_GE(now, kT0 + cfg::kTrackMaxMs);
    EXPECT_LE(now, kT0 + cfg::kTrackMaxMs + cfg::kTrackPeriodMs);
}

TEST(PlaneTrackTest, RaSolutionAndXu)
{
    double m = 0;
    // north, LST 0: home RA 6 h; the firmware keeps the normal solution for RA - home in -5..7 h
    EXPECT_EQ(raSolution(15 * 3, 0, 40, m), 1);  // RA 3 h: -3 h
    EXPECT_NEAR(m, 2, 1e-9);
    EXPECT_EQ(raSolution(15 * 1, 0, 40, m), 1);  // exactly -5 h: the boundary
    EXPECT_NEAR(m, 0, 1e-9);
    EXPECT_EQ(raSolution(15 * 0.5, 0, 40, m), 3);
    EXPECT_EQ(raSolution(15 * 14, 0, 40, m), 2);  // +8 h
    EXPECT_NEAR(m, 1, 1e-9);
    EXPECT_EQ(raSolution(15 * 12.5, 0, -30, m), 2);  // south: -7..5 h, so +6.5 h flips in the south only
    EXPECT_EQ(raSolution(15 * 12.5, 0, 30, m), 1);
    EXPECT_EQ(raSolution(15 * 0.5, 0, -30, m), 1);  // and -5.5 h in the north only
    EXPECT_EQ(raSolution(15 * 11.5, 0, -30, m), 2);

    XuLite x{};
    const char *xu = "2,1,1,1,0,0,0,00000,11110,1,45296,-163800#";
    ASSERT_TRUE(parseXuLite(xu, std::strlen(xu), x));
    EXPECT_EQ(x.state, 2);
    EXPECT_TRUE(x.clock);
    EXPECT_EQ(x.fault, 0);
    EXPECT_TRUE(x.target);
    EXPECT_EQ(x.tgtRa, 45296);
    EXPECT_EQ(x.tgtDec, -163800);
    const char *xu13 = "2,1,1,1,0,0,0,00000,11110,1,45296,-163800,1#";  // a v0.18 Drive: the unsaved field appended
    x                = XuLite{};
    ASSERT_TRUE(parseXuLite(xu13, std::strlen(xu13), x));
    EXPECT_EQ(x.state, 2);
    EXPECT_EQ(x.tgtDec, -163800);
    for (const char *more : {"2,1,1,1,0,0,0,00000,11110,1,45296,-163800,1,3#",                // v0.20: 14 fields (limit refusals)
                             "2,1,1,1,0,0,0,00000,11110,1,45296,-163800,1,3,0,0,0#"})  // and fields still to come: the lite parse reads the first 12
    {
        x = XuLite{};
        ASSERT_TRUE(parseXuLite(more, std::strlen(more), x)) << more;
        EXPECT_EQ(x.state, 2);
        EXPECT_EQ(x.tgtRa, 45296);
        EXPECT_EQ(x.tgtDec, -163800);
    }
    EXPECT_FALSE(parseXuLite("2,1,1#", 6, x));
    EXPECT_FALSE(parseXuLite(xu, std::strlen(xu) - 1, x));  // no '#'
    EXPECT_STREQ(trackEndName(TrackEnd::Limit), "limit");
    EXPECT_STREQ(trackEndName(TrackEnd::None), "");
}

// Guiding or a plate solve that started between the track's POST and the loop's start (net/Planes) ends it at once:
// nothing was sent, so no STOP either.
TEST(PlaneTrackTest, BusyEndsItWithoutAStop)
{
    PlaneTrack t;
    t.start(startAt(), 7, kT0);
    t.stop(TrackEnd::Busy);
    EXPECT_EQ(t.state(), TrackState::Ended);
    EXPECT_STREQ(trackEndName(t.end()), "busy");
    EXPECT_FALSE(t.takeStop());
    EXPECT_EQ(next(t, kT0 + 1000, 7), "");
}
