#include "core/PlaneTrack.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bridge
{
namespace
{
double wrap12(double h)
{
    h = std::fmod(h, 24.0);
    if (h > 12)
        h -= 24;
    else if (h < -12)
        h += 24;
    return h;
}
double wrap180(double d)
{
    d = std::fmod(d, 360.0);
    if (d > 180)
        d -= 360;
    else if (d < -180)
        d += 360;
    return d;
}

bool is(const char *p, size_t n, const char *s)
{
    return n == std::strlen(s) && std::memcmp(p, s, n) == 0;
}
}  // namespace

const char *trackEndName(TrackEnd e)
{
    static const char *const kNames[] = {"",     "user", "interrupted", "mount",   "stale",  "low",
                                         "fast", "limit", "refused",    "noreply", "timeout", "busy"};
    const auto i = static_cast<size_t>(e);
    return i < sizeof(kNames) / sizeof(kNames[0]) ? kNames[i] : "";
}

int raSolution(double raDeg, double lstDeg, double lat, double &marginH)
{
    const double delta = wrap12(raDeg / 15 - lstDeg / 15 - 6);  // target RA minus the firmware's home RA
    const double l     = lat >= 0 ? -cfg::kRaLimitLeftH : -cfg::kRaLimitRightH;
    const double r     = lat >= 0 ? cfg::kRaLimitRightH : cfg::kRaLimitLeftH;
    marginH            = std::min({std::fabs(delta - l), std::fabs(delta - r), 12 - std::fabs(delta)});
    return delta > r ? 2 : delta < l ? 3 : 1;
}

bool parseXuLite(const char *p, size_t n, XuLite &out)
{
    char b[96];
    if (n == 0 || n >= sizeof(b) || p[n - 1] != '#')
        return false;
    std::memcpy(b, p, n - 1);
    b[n - 1] = '\0';
    const char *f[13];  // the first 12 fields are read; the loop stops at 13, so later ones (v0.18 unsaved, v0.20 limit refusals, ...) stay in the last
    int k    = 0;
    f[k++]   = b;
    for (char *c = b; *c && k < 13; ++c)
        if (*c == ',')
        {
            *c     = '\0';
            f[k++] = c + 1;
        }
    if (k != 12 && k != 13)
        return false;
    out.state  = std::atoi(f[0]);
    out.clock  = f[1][0] == '1' && f[2][0] == '1';
    out.fault  = std::atoi(f[6]);
    out.target = f[9][0] == '1';
    out.tgtRa  = static_cast<int32_t>(std::atol(f[10]));
    out.tgtDec = static_cast<int32_t>(std::atol(f[11]));
    return true;
}

void PlaneTrack::start(const TrackStart &s, uint32_t epoch, uint32_t nowMs)
{
    *this    = PlaneTrack();
    start_   = s;
    state_   = TrackState::Running;
    epoch_   = epoch;
    startMs_ = nowMs;
}

void PlaneTrack::fix(const TrackFix &f)
{
    fix_     = f;
    haveFix_ = true;
}

void PlaneTrack::stop(TrackEnd why)
{
    if (state_ == TrackState::Running)
        finish(why);
}

void PlaneTrack::finish(TrackEnd why)
{
    state_    = TrackState::Ended;
    end_      = why;
    sent_     = false;
    step_     = Step::Wait;
    stopOwed_ = why != TrackEnd::Interrupted && why != TrackEnd::Mount && why != TrackEnd::Busy;
}

bool PlaneTrack::takeStop()
{
    const bool s = stopOwed_;
    stopOwed_    = false;
    return s;
}

bool PlaneTrack::aim(uint32_t now)
{
    if (!(static_cast<int32_t>(now - fix_.atMs) <= static_cast<int32_t>(cfg::kTrackStaleMs)))
        return finish(TrackEnd::Stale), false;
    const Plane &p = fix_.p;
    const Site &s  = start_.site;
    if (!p.vel)
        return finish(TrackEnd::Stale), false;  // no speed or track: nothing to predict with
    const double lead = (static_cast<int32_t>(now - fix_.atMs) + static_cast<double>(cfg::kTrackLeadMs)) / 1000;
    const int64_t utc = start_.utcMs + static_cast<int32_t>(now - start_.atMs) + static_cast<int64_t>(cfg::kTrackLeadMs);
    double ra[2], dec[2];
    Look look{};
    for (int i = 0; i < 2; ++i)  // the target, and one second later for the rates
    {
        double lat, lon, h;
        deadReckon(p, lead + i, lat, lon, h);
        const Look l = lookAngle(s, lat, lon, h);
        if (i == 0)
            look = l;
        const double lst = gmstDeg(jdFromUnixMs(utc + i * 1000)) + s.lon;
        altAzToRaDec(l.el, l.az, s.lat, lst, ra[i], dec[i]);
    }
    double margin  = 0;
    const int side = raSolution(ra[0], gmstDeg(jdFromUnixMs(utc)) + s.lon, s.lat, margin);
    // Every gate fails closed: a NaN or infinity anywhere (bad data) ends the track before any number reaches :Sr/:Sd.
    if (!std::isfinite(look.el) || !std::isfinite(look.az) || !std::isfinite(ra[0]) || !std::isfinite(ra[1]) ||
        !std::isfinite(dec[0]) || !std::isfinite(dec[1]) || !std::isfinite(margin))
        return finish(TrackEnd::Stale), false;
    el_ = static_cast<float>(look.el);
    az_ = static_cast<float>(look.az);
    if (!(look.el >= std::max(start_.minAlt, -10) + cfg::kTrackAltMarginDeg))
        return finish(TrackEnd::Low), false;
    if (!(std::fabs(wrap180(ra[1] - ra[0])) <= cfg::kTrackMaxRateDegS &&
          std::fabs(dec[1] - dec[0]) <= cfg::kTrackMaxRateDegS))
        return finish(TrackEnd::Fast), false;
    if (!(margin >= cfg::kTrackFlipGuardH) || (side_ && side != side_))
        return finish(TrackEnd::Limit), false;
    side_   = side;
    raSec_  = static_cast<int32_t>(std::lround(ra[0] * 240)) % 86400;
    decSec_ = static_cast<int32_t>(std::lround(dec[0] * 3600));
    return true;
}

size_t PlaneTrack::next(uint32_t now, uint32_t epoch, char *out, size_t cap)
{
    if (state_ != TrackState::Running)
        return 0;
    if (epoch != epoch_)
        return finish(TrackEnd::Interrupted), 0;
    if (now - startMs_ >= cfg::kTrackMaxMs)
        return finish(TrackEnd::Timeout), 0;
    if (sent_)
        return 0;
    int n = 0;
    switch (step_)
    {
        case Step::Wait:
            if (!haveFix_)  // the fetch after the start brings the first one
            {
                if (now - startMs_ >= cfg::kTrackStaleMs)
                    finish(TrackEnd::Stale);
                return 0;
            }
            if (cycled_ && now - cycleMs_ < cfg::kTrackPeriodMs)
                return 0;
            cycled_  = true;
            cycleMs_ = now;
            if (!aim(now))
                return 0;
            n     = std::snprintf(out, cap, ":Sr%02d:%02d:%02d#", static_cast<int>(raSec_ / 3600),
                                  static_cast<int>(raSec_ / 60 % 60), static_cast<int>(raSec_ % 60));
            step_ = Step::Sr;
            break;
        case Step::Sd:
        {
            const int32_t a = std::abs(decSec_);
            n = std::snprintf(out, cap, ":Sd%c%02d*%02d:%02d#", decSec_ < 0 ? '-' : '+', static_cast<int>(a / 3600),
                              static_cast<int>(a / 60 % 60), static_cast<int>(a % 60));
            break;
        }
        case Step::Xu:  // the mount state comes from the bridge's one :XU# poll (main.cpp): wait for it
            sent_ = true;
            return 0;
        case Step::Ms: n = std::snprintf(out, cap, ":MS#"); break;
        case Step::Sr: return 0;  // never: Sr is only the step while its reply is awaited
    }
    if (n <= 0 || static_cast<size_t>(n) >= cap)
        return 0;
    sent_ = true;
    return static_cast<size_t>(n);
}

void PlaneTrack::reply(const char *p, size_t n)
{
    if (state_ != TrackState::Running || !sent_)
        return;
    sent_ = false;
    switch (step_)
    {
        case Step::Sr:
        case Step::Sd:
            if (!is(p, n, "1"))
                return finish(TrackEnd::Refused);
            step_ = step_ == Step::Sr ? Step::Sd : Step::Xu;
            return;
        case Step::Xu:
        {
            XuLite x{};
            if (!parseXuLite(p, n, x) || x.fault != 0 || x.state == 7)
                return finish(TrackEnd::Mount);
            if (accepted_ == 0)
            {
                if (x.state != 0 && x.state != 1)  // something else moves the mount: not ours to take over
                    return finish(TrackEnd::Mount);
            }
            else
            {
                int32_t dra = std::abs(x.tgtRa - lastRa_);
                dra         = std::min(dra, 86400 - dra);
                // Our GoTo ends in slewing or tracking; idle = a STOP, anything else or a new target = the LCD.
                if ((x.state != 1 && x.state != 2) || !x.target || dra > 2 || std::abs(x.tgtDec - lastDec_) > 30)
                    return finish(TrackEnd::Mount);
            }
            step_ = Step::Ms;
            return;
        }
        case Step::Ms:
            if (is(p, n, "0"))
            {
                lastRa_  = raSec_;
                lastDec_ = decSec_;
                ++accepted_;
                step_ = Step::Wait;
                return;
            }
            if (is(p, n, "1Stopped#"))  // the arbiter dropped it for a STOP
                return finish(TrackEnd::Interrupted);
            {
                const size_t body = n >= 2 && p[0] == '1' && p[n - 1] == '#' ? n - 2 : 0;
                const size_t k    = std::min(body, sizeof(refusal_) - 1);
                for (size_t i = 0; i < k; ++i)  // shown in JSON: printable, no quote or backslash
                {
                    const char c = p[1 + i];
                    refusal_[i]  = c >= 0x20 && c < 0x7F && c != '"' && c != '\\' ? c : '?';
                }
                refusal_[k] = '\0';
            }
            return finish(TrackEnd::Refused);
        case Step::Wait: return;
    }
}

void PlaneTrack::unanswered()
{
    if (state_ == TrackState::Running && sent_)
        finish(TrackEnd::NoReply);
}

size_t PlaneTrack::json(char *out, size_t cap) const
{
    static const char *const kState[] = {"idle", "running", "ended"};
    const int n = std::snprintf(out, cap, "{\"state\":\"%s\",\"hex\":\"%s\",\"end\":\"%s\",\"msg\":\"%s\",\"el\":%.1f,"
                                          "\"az\":%.1f,\"n\":%u}",
                                kState[static_cast<int>(state_)], start_.hex, trackEndName(end_), refusal_, el_, az_,
                                static_cast<unsigned>(accepted_));
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}
}  // namespace bridge
