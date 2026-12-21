#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Nights.hpp"

// The Robin's clock from SNTP when no phone sets it (docs/architecture.md "Time sources"). Once per Robin boot (the Link's
// own boot or a Robin reset with the Link up, seen as `:XU` date and time unset after they were set: observeXu), after
// SNTP has the time (the station is online): if the Robin's date and time were both never set since its boot (`:XU`
// fields 2 and 3 are 0) and no client sent `:SC`, `:SL` or `:SG` since then, the bridge sets the Robin's
// local date and time (`:SC`, `:SL`) from UTC and the Robin's own stored UTC offset (`:GG#`). It never sends `:SG`: the
// bridge knows no time zone, and the offset the phone or the LCD set last stays in the Robin's EEPROM. A clock someone
// set (phone, LCD, Stellarium) is never touched, nor one under a Sync (`:XU` `synced` 1: a new clock would shift the
// alignment; it ends for this boot); while the mount tracks or moves (`state` not 0) the step waits for a later read. Every command goes as the bridge's own (client 0), one at a time,
// only while the arbiter is idle; an unanswered or refused one is sent again after cfg::kClockRetryMs (no cap: one
// command every 30 s while the Robin is away costs nothing).
namespace bridge
{
struct Civil
{
    int year, month, day, hour, minute, second;
};
Civil civilOf(int64_t unixSec);  // proleptic Gregorian, UTC (no gmtime_r on the host build)

bool parseGg(const char *reply, size_t n, int &hoursToUtc);           // ":GG#" "-03#" -> -3 (local = UTC - hours)
bool parseXuClock(const char *reply, size_t n, bool &date, bool &time);  // ":XU#" fields 2 and 3
// ":XU#" fields 1 and 4: the state (0 idle, 1 tracking, ...) and synced.
bool parseXuSync(const char *reply, size_t n, int &state, bool &synced);

class ClockSync
{
  public:
    enum class State : uint8_t { Wait, Xu, Gg, Date, Time, Done, Skipped };

    // The command due now, written to out (its length), or 0. Call only while the arbiter is idle and submit the result
    // as client 0. utcMs: the SNTP time in ms since 1970, 0 until SNTP has synced. clientClock: a client sent a clock
    // command since the Robin's boot (Arbiter::clientClock, cleared by main.cpp when observeXu re-arms), which ends this step.
    size_t next(int64_t utcMs, bool clientClock, uint32_t nowMs, char *out, size_t cap);
    void reply(const char *p, size_t n, uint32_t nowMs);  // the reply to the command next() gave last
    void noReply(uint32_t nowMs);                         // that command got none (the arbiter gave up)
    bool awaiting() const { return awaiting_; }
    // Every :XU# reply of the shared poll (main.cpp), whatever asked for it. A Drive that reported a clock set (or got
    // one from us) and now reports date and time both unset has reset: start over (true, so main.cpp forgets the client
    // clock commands of the old Drive boot). Never while a step runs; an unset Drive never seen set re-arms nothing.
    bool observeXu(const char *p, size_t n);
    // The Xu step sends no command of its own: it waits for a fresh reply of the bridge's :XU# poll (main.cpp), given to
    // reply() (its loss to noReply()).
    bool wantsXu() const { return awaiting_ && state_ == State::Xu; }
    State state() const { return state_; }

  private:
    void retry(uint32_t nowMs);

    State state_   = State::Wait;
    bool awaiting_ = false;
    bool waitSet_  = false;  // retryMs_ holds a time to wait for
    bool clockSeen_ = false;  // the Drive's clock was seen set (or set by us) since the last unset reading
    bool ownSet_    = false;  // Done by our own :SC and :SL (not Skipped): a date lost after it is ours to send again
    uint32_t retryMs_ = 0;
    int gg_       = 0;
    int64_t day_  = 0;  // the local day (days since 1970) the :SC carried
};

// The site longitude the Drive stores, read with `:Gg#` for the card's night rule (core/Nights nightOf), and right after
// it the latitude with `:Gt#` (the images' site, core/Optics opticsSite; it never holds up the longitude), trusted only
// while the Drive's `:XU#` says a site is set (onXu): read when that flag comes on, again after a client's `:Sg` (the
// arbiter's watch: the Link's read goes only once the arbiter is idle, so after it), when the Drive answers again after
// a lost `:XU#` or after a Drive reset seen by its clock (main.cpp: ClockSync::observeXu, for a site set on the LCD
// before the first poll of the new boot), and every cfg::kSiteRecheckMs (an LCD edit). A lost or unreadable reply is
// asked again after cfg::kClockRetryMs; the last value read stays meanwhile. As every Link command: client 0, one at a
// time, only while the arbiter is idle.
class SiteRead
{
  public:
    // ":Gg#" in out (its length) when due, then ":Gt#" once that is answered, else 0. Nothing while the Drive's site is not set. driveUp: an :XU# was
    // answered and none lost since. quiet: no client command and no motion the Drive reports (main.cpp `siteQuiet`;
    // guiding, a session or a download do not hold it): every read waits for it (the first, the retries, the one every
    // cfg::kSiteRecheckMs: an LCD edit changes nothing in :XU#).
    size_t next(bool driveUp, bool quiet, uint32_t nowMs, char *out, size_t cap);
    void reply(const char *p, size_t n, uint32_t nowMs);  // the reply to that command
    void noReply(uint32_t nowMs);                         // it got none
    void onClient(const char *cmd, size_t len);           // every client command at submit: an :Sg or :St asks again
    // Every :XU# reply's field 16 (core/Solve XuMotors siteSet: 1 set since the Drive's boot, 0 not, -1 an older Drive
    // without it). Only a set site is trusted: the Drive loads its stored one (100 E when never stored) at boot but
    // counts it only once set or confirmed (core::setupLock). Set after unset reads it at once.
    void onXu(int siteSet);
    void again()  // read now (a retry wait no longer counts): an :Sg, the Drive back after a lost :XU#
    {
        due_     = true;
        waitSet_ = false;
    }
    void onDriveReset()  // a Drive reset seen by its clock: the old boot's site is not trusted until read again
    {
        have_ = latHave_ = false;
        step_            = 0;
        again();
    }
    nights::Site site() const { return nights::Site{lon_, set_ && have_, lat_, set_ && latHave_}; }

  private:
    void retry(uint32_t nowMs);

    double lon_     = 0;
    bool have_      = false;  // lon_ was read
    double lat_     = 0;
    bool latHave_   = false;  // lat_ was read
    int step_       = 0;      // 0: the next read is :Gg#, 1: :Gt# (the longitude just came)
    bool set_       = false;  // the Drive's site flag
    bool due_       = false;
    bool waitSet_   = false;
    uint32_t retryMs_ = 0;
    uint32_t readMs_  = 0;  // the last answered read
};
}  // namespace bridge
