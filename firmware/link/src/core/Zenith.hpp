#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Darks.hpp"
#include "core/Fits.hpp"

// Measure sky (m27, plans/m27-sky-zenith/design.md): the pure half of hw/Solve's zenith run: the target and its RA ring
// check, the refusals, the exposure, the run's order (behind a port), the SKY.txt line and the status body.
namespace bridge
{
struct ZenithTarget
{
    double raHours;  // [0, 24), JNow as the Drive's :Sr
    double decDeg;   // = the site latitude (altitude ~86 deg)
};

// The run's RA ring: how far from home the RA axis may go, hours (the Robin's raphys, or the Link's mirror, minus
// cfg::kPolarLimitGuardH, as hw/Solve's polar turn counts it).
struct RaRing
{
    double limitH;
};

// Hour angle -0.3 h (RA = LST + 0.3 h), declination = latitude, both hemispheres. lstHours may be any real (wrapped).
ZenithTarget zenithTarget(double lstHours, double latDeg);

// Whether the Drive can place the RA axis for that target inside the ring. The Drive's GoTo never refuses a limit; it
// picks the unflipped solution (axis at HA + 6 h from home in the north, HA - 6 h in the south) or, past its RA limits,
// the flipped one (the other sign), by
// settings the Link does not read here, so both must fit (polarTurnFits' rule, a zero turn). The pair is the same in
// either hemisphere, so latDeg only keeps the signature the run calls; NaN anywhere: false.
bool zenithInRing(double raHours, double lstHours, double latDeg, const RaRing &ring);

// What POST /api/sky/zenith knows when it asks (the httpd task).
struct ZenithAsk
{
    bool session;  // an imaging session, a stack, a dark run or a sky test
    bool busy;     // a solve-task job, autofocus, a guide calibration, guiding that is not the finder's automatic loop,
                   // another camera job, a card format or a catalog upload
    bool xu;       // a fresh :XU# reply that parses
    int state;     // its state (0 idle, 1 tracking, 2-5 moving, 6 parked, 7 fault)
    char lock;     // its setup lock (field 15): 'c' no clock, 's' no site, 'h' no home; anything else: none known
};
// The first refusal, in the phone's order (app/zenith.js refusal()): "nolink", "session", "busy" (a move or a fault
// too), "parked", "noclock", "nosite", "nohome"; nullptr = go. The catalog ("nocat") is the caller's, after these.
const char *zenithRefusal(const ZenithAsk &a);

// The exposure (ruling 2): the longest Frame preset whose gain is at most x4 and exposure at most kSessionExpMax, the
// higher gain of two equal exposures; a list with none: the same rule on the default list (darkPlanDefault).
DarkPair zenithPreset(const DarkPlan &plan);

// POST {"lease":true,"time":"YYYYMMDDTHHMMSSZ"} (both optional; time a valid phone time). False: a bad body.
bool zenithPostParse(const char *body, size_t n, bool &lease, char *time, size_t timeCap);

// Where the run goes back to: the target the mount tracked at the start (tracking, and the Drive's target read), then
// the Link's Centre; else Go home (:hF#).
enum class ZenithBack : uint8_t
{
    Target,
    Home,
};
ZenithBack zenithBack(int stateAtStart, bool targetKnown);

// After the zenith GoTo the mount is idle (ruling b; the Drive tracks on arrival unless a STOP or tracking off came in
// the slew): within kZenithArrivedDeg of the zenith (posRead: :GR#/:GD# read, sepDeg from there) it just did not start
// tracking -> true: the frame is skipped (SKYERR "notrack") and the mount goes back with an idle gate, no Centre while
// idle. Farther, unread or NaN: someone stopped or moved it -> false: a STOP, the mount stays where it is.
constexpr double kZenithArrivedDeg = 1.0;
bool zenithIdleArrival(bool posRead, double sepDeg);

// Measure sky's gate before each of its own moves (hw/Solve zenithGate, on a fresh :XU#): "moved" a client moved or
// stopped the mount since the run began, "lcd" the Drive's LCD took the mount (lcdTaken; before the STOP count, as
// waitStill), "stopped" the Drive took a STOP the Link did not write since then (driveStopped: the :XU# STOP count, an
// LCD STOP even from idle), else core/Frame frameNudgeGate (idle or tracking).
const char *zenithMoveGate(bool read, int state, bool moved, bool driveStopped, bool lcd = false);

// The night's SKY.txt line (ruling 3): core/Sky skyLine's `sky:` line with "utc=<utc> kind=zenith " before meth= (utc ""
// leaves utc= out). Its length, 0 when it does not fit.
size_t zenithSkyLine(const SkyCards &c, const char *utc, char *out, size_t cap);

enum class ZenithStep : uint8_t
{
    Idle,
    Goto,
    Expose,
    Measure,
    Return,
    Done,
    Failed,
};
struct ZenithStatus
{
    ZenithStep step = ZenithStep::Idle;
    bool hasSky     = false;  // a measurement ended (a value or its reason): `sky`
    SkyCards sky;
    const char *err = nullptr;  // the run's error (Failed)
};
// GET /api/sky/zenith: {"state":"idle|goto|expose|measure|return|done|failed","sky":null|{"sqm":20.41,"zp":18.32,"n":14,
// "rms":0.12,"alt":86,"altb":80,"flags":"moon,floor","err":"nodark"},"err":null|"<token>"} (sky keys only when present).
bool zenithStatusJson(const ZenithStatus &s, char *out, size_t cap);

// The run (hw/Solve's Zenith job): the target and the ring check, the GoTo, one frame measured, its SKY.txt line, the
// return. Each step is the port's; a step's error ends the run there and nothing after it moves (a STOP, the lease, a
// refusal: "the mount stays where it stopped"; no master dark refuses in aim(), before any move). A measurement that
// gives no value is no error: its reason goes into `sky` and the line, and the mount still returns. measured: the line
// was recorded.
struct ZenithPort
{
    virtual const char *aim()                = 0;  // the master dark ("nodark"), the zenith and the ring check ("limit"); the
                                                   // target to go back to
    virtual const char *go()                 = 0;  // the GoTo to the zenith and its end (zenithIdleArrival)
    virtual const char *shoot(SkyCards &out) = 0;  // the frame and its photometry (steps Expose, Measure)
    virtual void record(const SkyCards &c)   = 0;  // the SKY.txt line
    virtual const char *back()               = 0;  // the return (zenithBack)
    virtual bool stopped()                   = 0;
    virtual void step(ZenithStep s)          = 0;
    virtual ~ZenithPort()                    = default;
};
const char *zenithRun(ZenithPort &p, SkyCards &sky, bool &measured);
}  // namespace bridge
