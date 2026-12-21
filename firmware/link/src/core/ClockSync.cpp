#include "core/ClockSync.hpp"

#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/Solve.hpp"

namespace bridge
{
namespace
{
int64_t floorDiv(int64_t a, int64_t b)
{
    return a / b - ((a % b) != 0 && ((a < 0) != (b < 0)));
}
}  // namespace

Civil civilOf(int64_t unixSec)
{
    // H. Hinnant's civil_from_days.
    const int64_t days = floorDiv(unixSec, 86400), sod = unixSec - days * 86400;
    const int64_t z = days + 719468, era = floorDiv(z, 146097), doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    const int64_t m = mp < 10 ? mp + 3 : mp - 9;
    Civil c{};
    c.year   = static_cast<int>(yoe + era * 400 + (m <= 2));
    c.month  = static_cast<int>(m);
    c.day    = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    c.hour   = static_cast<int>(sod / 3600);
    c.minute = static_cast<int>(sod / 60 % 60);
    c.second = static_cast<int>(sod % 60);
    return c;
}

bool parseGg(const char *reply, size_t n, int &hoursToUtc)
{
    // "sHH#" (the firmware's form); a sign, one or two digits, then '#' or a fraction (".0").
    if (n < 3 || (reply[0] != '+' && reply[0] != '-'))
        return false;
    size_t i = 1;
    int v    = 0;
    for (; i < n && i < 3 && reply[i] >= '0' && reply[i] <= '9'; ++i)
        v = v * 10 + (reply[i] - '0');
    if (i == 1 || i >= n || (reply[i] != '#' && reply[i] != '.') || v > 14)
        return false;
    hoursToUtc = reply[0] == '-' ? -v : v;
    return true;
}

bool parseXuClock(const char *reply, size_t n, bool &date, bool &time)
{
    // "<state>,<date>,<time>,..." : the state's digits, then ",d,t,"
    size_t i = 0;
    while (i < n && reply[i] >= '0' && reply[i] <= '9')
        ++i;
    if (i == 0 || i + 5 > n || reply[i] != ',' || reply[i + 2] != ',' || reply[i + 4] != ',')
        return false;
    const char d = reply[i + 1], t = reply[i + 3];
    if ((d != '0' && d != '1') || (t != '0' && t != '1'))
        return false;
    date = d == '1';
    time = t == '1';
    return true;
}

bool parseXuSync(const char *reply, size_t n, int &state, bool &synced)
{
    // "<state>,<date>,<time>,<synced>,..."
    size_t i = 0;
    int s    = 0;
    for (; i < n && i < 3 && reply[i] >= '0' && reply[i] <= '9'; ++i)
        s = s * 10 + (reply[i] - '0');
    if (i == 0 || i + 7 > n || reply[i] != ',' || reply[i + 6] != ',' || (reply[i + 5] != '0' && reply[i + 5] != '1'))
        return false;
    state  = s;
    synced = reply[i + 5] == '1';
    return true;
}

size_t ClockSync::next(int64_t utcMs, bool clientClock, uint32_t nowMs, char *out, size_t cap)
{
    if (state_ == State::Done || state_ == State::Skipped || awaiting_)
        return 0;
    if (clientClock)  // a phone or another client handles the clock: not again until observeXu re-arms (a Drive reset)
    {
        state_ = State::Skipped;
        return 0;
    }
    if (utcMs <= 0 || (waitSet_ && static_cast<int32_t>(nowMs - retryMs_) < 0))
        return 0;
    waitSet_ = false;
    // Whole seconds, rounded, plus 100 ms for the way to the Robin (as the phone page does).
    const int64_t local = (utcMs + 600) / 1000 - static_cast<int64_t>(gg_) * 3600;
    const Civil c       = civilOf(local);
    int n               = 0;
    if (state_ == State::Wait)
        state_ = State::Gg;
    if (state_ == State::Time && floorDiv(local, 86400) != day_)
        state_ = State::Date;  // midnight passed since the :SC: send the new date first
    switch (state_)
    {
        case State::Gg:
            n = std::snprintf(out, cap, ":GG#");
            break;
        case State::Xu:  // read just before the :SC, so a clock set meanwhile (the LCD) is seen; main.cpp's one :XU#
            awaiting_ = true;  // poll goes at once for it (wantsXu) and its reply comes to reply()
            return 0;
        case State::Date:
            day_ = floorDiv(local, 86400);
            n    = std::snprintf(out, cap, ":SC%02d/%02d/%02d#", c.month, c.day, c.year % 100);
            break;
        case State::Time:
            n = std::snprintf(out, cap, ":SL%02d:%02d:%02d#", c.hour, c.minute, c.second);
            break;
        default:
            return 0;
    }
    if (n <= 0 || static_cast<size_t>(n) >= cap)
        return 0;
    awaiting_ = true;
    return static_cast<size_t>(n);
}

void ClockSync::reply(const char *p, size_t n, uint32_t nowMs)
{
    if (!awaiting_)
        return;
    awaiting_ = false;
    bool date = false, time = false;
    const bool ack = n > 0 && p[0] == '1';  // :SC "1Updating Planetary Data#...#", :SL "1"; "0" refused
    switch (state_)
    {
        case State::Gg:
            if (parseGg(p, n, gg_))
                state_ = State::Xu;
            else
                retry(nowMs);
            break;
        case State::Xu:
        {
            int st      = 0;
            bool synced = false;
            if (!parseXuClock(p, n, date, time) || !parseXuSync(p, n, st, synced))
                retry(nowMs);  // no reply body (a firmware without :XU answers "#"): try again later
            else if (date || time || synced)
                state_ = State::Skipped;  // someone set it, or an alignment a new clock would shift: leave it
            else if (st != 0)
                retry(nowMs);  // tracking or moving (TRACK_ON_BOOT, a GoTo, jog, homing): not now
            else
                state_ = State::Date;
            break;
        }
        case State::Date:
            if (ack)
                state_ = State::Time;
            else
                retry(nowMs);
            break;
        case State::Time:
            if (ack)
            {
                state_     = State::Done;
                clockSeen_ = true;  // the Drive has a clock now: unset again means it reset
                ownSet_    = true;
            }
            else
                retry(nowMs);
            break;
        default:
            break;
    }
}

bool ClockSync::observeXu(const char *p, size_t n)
{
    bool date = false, time = false;
    if (!parseXuClock(p, n, date, time))
        return false;
    // B3: the Drive reset after our :SC was taken and before (or as) our :SL landed: its date is gone, the time may be
    // ours on its new boot. Both again, from the date (no :GG#: the offset is the stored one).
    if (!date && !awaiting_ && (state_ == State::Time || (state_ == State::Done && time && ownSet_)))
    {
        state_     = State::Date;
        waitSet_   = false;
        clockSeen_ = false;
        return false;
    }
    if (date || time)
    {
        clockSeen_ = true;
        return false;
    }
    if (!clockSeen_)
        return false;
    clockSeen_ = false;
    if (state_ != State::Done && state_ != State::Skipped)
        return false;
    state_   = State::Wait;
    waitSet_ = false;
    ownSet_  = false;
    return true;
}

void ClockSync::noReply(uint32_t nowMs)
{
    if (!awaiting_)
        return;
    awaiting_ = false;
    retry(nowMs);
}

void ClockSync::retry(uint32_t nowMs)  // the same step again later (a date already set must not skip the time)
{
    waitSet_ = true;
    retryMs_ = nowMs + cfg::kClockRetryMs;
}

size_t SiteRead::next(bool driveUp, bool quiet, uint32_t nowMs, char *out, size_t cap)
{
    if (!set_ || !driveUp || !quiet || cap < 5)
        return 0;
    if (step_ == 0 && !due_ && have_ && nowMs - readMs_ >= cfg::kSiteRecheckMs)
        due_ = true;  // the LCD may have changed it
    if ((step_ == 0 && !due_) || (waitSet_ && static_cast<int32_t>(nowMs - retryMs_) < 0))
        return 0;
    waitSet_ = false;
    if (step_ == 0)
        due_ = false;  // a client's :Sg while this one is in flight asks again (onClient)
    std::memcpy(out, step_ == 0 ? ":Gg#" : ":Gt#", 5);
    return 4;
}

void SiteRead::reply(const char *p, size_t n, uint32_t nowMs)
{
    double v = 0;
    if (step_ == 1)
    {
        if (!lxParseDec(p, n, v))  // "+41*01#", north positive
            return retry(nowMs);
        lat_     = v;
        latHave_ = true;
        step_    = 0;
        return;
    }
    if (!nights::parseSiteLon(p, n, v))
        return retry(nowMs);
    lon_    = v;
    have_   = true;
    readMs_ = nowMs;
    step_   = 1;
}

void SiteRead::noReply(uint32_t nowMs) { retry(nowMs); }

void SiteRead::onXu(int siteSet)
{
    const bool set = siteSet == 1;
    if (set && !set_)  // maybe another site than the one read last: unknown until read
    {
        have_ = latHave_ = false;
        step_            = 0;
        again();
    }
    set_ = set;
}

void SiteRead::onClient(const char *cmd, size_t len)
{
    // :Sg the longitude (:SG is the UTC offset), :St the latitude
    if (len >= 3 && cmd[0] == ':' && cmd[1] == 'S' && (cmd[2] == 'g' || cmd[2] == 't'))
        again();
}

void SiteRead::retry(uint32_t nowMs)  // the step stays: a lost :Gt# asks for the latitude again
{
    due_     = step_ == 0 || due_;
    waitSet_ = true;
    retryMs_ = nowMs + cfg::kClockRetryMs;
}
}  // namespace bridge
