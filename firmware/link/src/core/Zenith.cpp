#include "core/Zenith.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/Frame.hpp"
#include "core/JsonLite.hpp"
#include "core/Session.hpp"
#include "core/Sky.hpp"
#include "core/Solve.hpp"

namespace bridge
{
namespace
{
double wrap(double h, double span)  // into [0, span)
{
    h = std::fmod(h, span);
    return h < 0 ? h + span : h;
}
}  // namespace

ZenithTarget zenithTarget(double lstHours, double latDeg)
{
    return {wrap(lstHours + 0.3, 24), latDeg};
}

bool zenithInRing(double raHours, double lstHours, double /*latDeg*/, const RaRing &ring)
{
    const double ha = wrap(lstHours - raHours + 12, 24) - 12;  // [-12, 12)
    double use      = 0;
    return polarTurnFits(ha + 6, 0, 1, ring.limitH, use) && polarTurnFits(ha - 6, 0, 1, ring.limitH, use);
}

const char *zenithRefusal(const ZenithAsk &a)
{
    if (!a.xu)
        return "nolink";
    if (a.session)
        return "session";
    if (a.busy || (a.state >= 2 && a.state <= 5) || a.state == 7)
        return "busy";
    if (a.state == 6)
        return "parked";
    switch (a.lock)
    {
    case 'c': return "noclock";
    case 's': return "nosite";
    case 'h': return "nohome";
    default: return nullptr;
    }
}

DarkPair zenithPreset(const DarkPlan &plan)
{
    DarkPair best{0, 0};
    for (int i = 0; i < plan.n; ++i)
    {
        const DarkPair &p = plan.pair[i];
        if (p.gain <= 4 && p.exp <= kSessionExpMax && (p.exp > best.exp || (p.exp == best.exp && p.gain > best.gain)))
            best = p;
    }
    if (best.gain > 0)
        return best;
    DarkPlan d;
    darkPlanDefault(d);
    return zenithPreset(d);  // the default list has x4 pairs: no second fall-back
}

bool zenithPostParse(const char *body, size_t n, bool &lease, char *time, size_t timeCap)
{
    bool found = false;
    lease      = false;
    time[0]    = '\0';
    double jd  = 0;
    return jsonFlatBool(body, n, "lease", lease, found) && jsonFlatString(body, n, "time", time, timeCap, found) &&
           (!found || solveJd(time, jd));
}

ZenithBack zenithBack(int stateAtStart, bool targetKnown)
{
    return stateAtStart == 1 && targetKnown ? ZenithBack::Target : ZenithBack::Home;
}

size_t zenithSkyLine(const SkyCards &c, const char *utc, char *out, size_t cap)
{
    char line[200];
    const size_t n = skyLine(c, line, sizeof(line));
    const char *meth = n ? std::strstr(line, "meth=") : nullptr;
    if (!meth)
        return 0;
    const int k = std::snprintf(out, cap, "%.*s%s%s%skind=zenith %s", static_cast<int>(meth - line), line,
                                utc && utc[0] ? "utc=" : "", utc && utc[0] ? utc : "", utc && utc[0] ? " " : "", meth);
    return k > 0 && static_cast<size_t>(k) < cap ? static_cast<size_t>(k) : 0;
}

bool zenithStatusJson(const ZenithStatus &s, char *out, size_t cap)
{
    static const char *const kState[] = {"idle", "goto", "expose", "measure", "return", "done", "failed"};
    size_t n = 0;
    bool ok  = true;
    auto put = [&](const char *fmt, auto... v) {
        const int k = std::snprintf(out + n, cap - n, fmt, v...);
        ok          = ok && k >= 0 && n + static_cast<size_t>(k) < cap;
        if (ok)
            n += static_cast<size_t>(k);
    };
    put("{\"state\":\"%s\",\"sky\":", kState[static_cast<int>(s.step)]);
    if (s.hasSky)
    {
        const SkyCards &c = s.sky;
        put("%s", "{");
        if (std::isfinite(c.sqm))
            put("\"sqm\":%.2f,", static_cast<double>(c.sqm));
        if (std::isfinite(c.zp))
            put("\"zp\":%.2f,", static_cast<double>(c.zp));
        if (c.nStars > 0)
            put("\"n\":%d,", c.nStars);
        if (std::isfinite(c.rms))
            put("\"rms\":%.2f,", static_cast<double>(c.rms));
        if (c.alt != kSkyAltNone)
            put("\"alt\":%d,", c.alt);
        if (c.altBand != kSkyAltNone)
            put("\"altb\":%d,", c.altBand);
        if (c.err[0])
            put("\"err\":\"%s\",", c.err);
        put("\"flags\":\"%s\"}", c.flags);  // the flags and the reason are fixed tokens (core/Sky)
    }
    else
        put("%s", "null");
    if (s.err)
        put(",\"err\":\"%s\"}", s.err);
    else
        put("%s", ",\"err\":null}");
    return ok;
}

bool zenithIdleArrival(bool posRead, double sepDeg) { return posRead && sepDeg <= kZenithArrivedDeg; }  // NaN: false

const char *zenithMoveGate(bool read, int state, bool moved, bool driveStopped, bool lcd)
{
    if (moved)
        return "moved";
    if (read && lcd)
        return "lcd";
    return read && driveStopped ? "stopped" : frameNudgeGate(read, state);
}

const char *zenithRun(ZenithPort &p, SkyCards &sky, bool &measured)
{
    measured = false;
    p.step(ZenithStep::Goto);
    if (const char *e = p.aim())
        return e;
    if (const char *e = p.go())
        return e;
    p.step(ZenithStep::Expose);
    if (const char *e = p.shoot(sky))
        return e;
    p.record(sky);
    measured = true;
    if (p.stopped())  // a STOP during the card write: nothing more moves
        return "stopped";
    p.step(ZenithStep::Return);
    return p.back();
}
}  // namespace bridge
