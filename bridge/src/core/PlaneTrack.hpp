#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"
#include "core/Planes.hpp"

// Plane tracking, the pure half (net/Planes and main.cpp run it in the loop task): the bridge's own GoTos to a plane,
// sent as client 0 through the arbiter while it is idle. Every cfg::kTrackPeriodMs: the plane's position
// cfg::kTrackLeadMs ahead (dead reckoning from its last fix), the checks, then :Sr, :Sd, a fresh :XU (the bridge's one poll; the LCD may have stopped or
// moved the mount: the Robin's knob never passes the bridge) and :MS. The Robin owns the motion: its own slew speed,
// limits and :MS checks apply. Ends, never to resume (a new track needs a new start):
// - user: POST /api/planes/track {"stop":true}; interrupted: a STOP or motion command from any client (the arbiter's
//   interventions() counter moved), or a GoTo the arbiter refused with "1Stopped#";
// - mount: :XU before an update shows the mount stopped, jogging, faulted or sent elsewhere (the LCD); before the first
//   update it must be idle or tracking;
// - stale: no position within cfg::kTrackStaleMs of the start, or the last one older than that; low: the plane below the mount's minimum
//   altitude + cfg::kTrackAltMarginDeg; fast: RA or Dec faster than cfg::kTrackMaxRateDegS; limit: within
//   cfg::kTrackFlipGuardH of the RA limits where the firmware would flip the mount (or past one since the start);
//   refused: :Sr/:Sd/:MS refused by the Robin; noreply: a reply given up; timeout: cfg::kTrackMaxMs.
// stale, low, fast, limit, refused, noreply, timeout and user also stop the mount (takeStop(): the caller writes :Q#);
// interrupted and mount leave it to whoever moved it; busy (guiding or a plate solve started between the POST and the
// loop's start, net/Planes) never sent anything.
// The flip model: the firmware flips when the target's RA minus its home RA leaves -RA_LIMIT_LEFT..RA_LIMIT_RIGHT
// (north; mirrored south). Home RA is taken as LST + 6 h (the firmware's home position while it tracked since homing);
// the guard covers the tracking-off time it cannot see.
namespace bridge
{
enum class TrackState : uint8_t { Idle, Running, Ended };
enum class TrackEnd : uint8_t { None, User, Interrupted, Mount, Stale, Low, Fast, Limit, Refused, NoReply, Timeout, Busy };
const char *trackEndName(TrackEnd e);  // "", "user", "interrupted", "mount", "stale", ...

struct TrackStart
{
    char hex[8];
    Site site;
    int64_t utcMs;   // the phone's clock (ms since 1970)...
    uint32_t atMs;   // ...at this loop clock
    int minAlt;      // the mount's minimum altitude setting, degrees
};
struct TrackFix
{
    Plane p;
    uint32_t atMs;  // loop clock at which p's position was valid (reply time - seen)
};

class PlaneTrack
{
  public:
    void start(const TrackStart &s, uint32_t epoch, uint32_t nowMs);  // replaces a running track
    void fix(const TrackFix &f);  // the tracked plane's newest position
    void stop(TrackEnd why);      // ends a running track (stops the mount unless interrupted/mount)
    // Loop, only while the arbiter is idle: the next command (with its '#'), or 0. epoch: Arbiter::interventions().
    size_t next(uint32_t nowMs, uint32_t epoch, char *out, size_t cap);
    void reply(const char *p, size_t n);  // the reply to the last command next() gave, or the :XU# reply wantsXu() asked
    // The :XU step: next() gives no command but waits for the bridge's :XU# poll (main.cpp sends it at once); its reply
    // goes to reply(), its loss to unanswered().
    bool wantsXu() const { return state_ == TrackState::Running && step_ == Step::Xu && sent_; }
    void unanswered();                    // the arbiter gave that reply up
    bool takeStop();                      // ended for a reason that stops the mount, once

    TrackState state() const { return state_; }
    TrackEnd end() const { return end_; }
    const char *hex() const { return start_.hex; }
    const char *refusal() const { return refusal_; }  // the Robin's refusal text (no '1', no '#') for "refused"
    // {"state":"idle|running|ended","hex":"..","end":"..","msg":"..","el":12.3,"az":71.2,"n":5}; 0: does not fit
    size_t json(char *out, size_t cap) const;

  private:
    enum class Step : uint8_t { Wait, Sr, Sd, Xu, Ms };
    bool aim(uint32_t nowMs);  // the next target and its checks; false: ended
    void finish(TrackEnd why);

    TrackState state_ = TrackState::Idle;
    TrackEnd end_     = TrackEnd::None;
    TrackStart start_{};
    TrackFix fix_{};
    bool haveFix_   = false;
    uint32_t epoch_ = 0;
    uint32_t startMs_ = 0;
    uint32_t cycleMs_ = 0;
    bool cycled_    = false;
    Step step_      = Step::Wait;
    bool sent_      = false;  // a command is out, its reply not in
    bool stopOwed_  = false;
    int side_       = 0;  // the firmware's RA solution (1..3) at the first target
    int32_t raSec_ = 0, decSec_ = 0;     // the target being set: RA seconds of time, Dec arc-seconds
    int32_t lastRa_ = 0, lastDec_ = 0;   // the last accepted one
    uint16_t accepted_ = 0;
    float el_ = 0, az_ = 0;
    char refusal_[32] = {};
};

// :XU# reply fields the tracker reads (docs/lx200-extensions.md). False: not an :XU reply.
struct XuLite
{
    int state;
    bool clock;  // date and time set
    int fault;
    bool target;
    int32_t tgtRa, tgtDec;
};
bool parseXuLite(const char *p, size_t n, XuLite &out);

// Which RA solution the firmware picks for a target (1 normal, 2 / 3 flipped), and the hours to the nearest boundary.
int raSolution(double raDeg, double lstDeg, double lat, double &marginH);
}  // namespace bridge
