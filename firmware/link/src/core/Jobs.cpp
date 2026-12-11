#include "core/Jobs.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bridge::jobs
{
namespace
{
bool is(const char *a, const char *b)
{
    return a && std::strcmp(a, b) == 0;
}

bool driveBusy(const char *p)  // idle, done and failed are not running
{
    return !is(p, "idle") && !is(p, "done") && !is(p, "failed");
}

// "checking" is the page's release lookup, no install behind it.
bool driveInstall(const Inputs &in)
{
    return driveBusy(in.drive) && !is(in.drive, "checking") && !running(in, Kind::All);
}

bool driveBeforeLoader(const char *p)
{
    return is(p, "checking") || is(p, "downloading") || is(p, "verifying") || is(p, "backup");
}

int pct(uint64_t part, uint64_t whole)
{
    return whole ? static_cast<int>(part * 100 / whole) : -1;
}

int sessionKind(const Inputs &in)  // Kind, or -1: none
{
    if (!in.run)
        return -1;
    if (in.stacking && in.count == 0)
        return static_cast<int>(Kind::Restack);
    return static_cast<int>(in.dark || in.pairs > 0 ? Kind::Dark : Kind::Light);
}
}  // namespace

namespace
{
// The integer after `"key":` in a flat body whose string values never hold a quote (ids and folders are [A-Za-z0-9_-]).
int intOf(const char *body, const char *key, int none)
{
    char pat[16];
    std::snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = std::strstr(body, pat);
    return p ? std::atoi(p + std::strlen(pat)) : none;
}
}  // namespace

bool sessionFromStatus(const char *body, Inputs &in)
{
    const char *p = std::strstr(body, "\"state\":\"");
    if (!p)
        return false;
    p += 9;
    bool found = false;
    for (SessionState s : {SessionState::Idle, SessionState::Metering, SessionState::Exposing, SessionState::Saving,
                           SessionState::Stacking, SessionState::Done, SessionState::Failed})
    {
        const char *n = sessionStateName(s);
        const size_t l = std::strlen(n);
        if (std::strncmp(p, n, l) == 0 && p[l] == '"')
        {
            in.state = s;
            found    = true;
        }
    }
    in.count = intOf(body, "count", 0);
    in.done  = intOf(body, "done", 0);
    in.pair  = intOf(body, "pair", 0);
    in.pairs = intOf(body, "pairs", 0);
    return found;
}

const char *kindName(Kind k)
{
    switch (k)
    {
    case Kind::Light: return "light";
    case Kind::Dark: return "dark";
    case Kind::Restack: return "restack";
    case Kind::Link: return "link";
    case Kind::Drive: return "drive";
    case Kind::All: return "all";
    case Kind::Catalog: return "catalog";
    }
    return "light";
}

bool running(const Inputs &in, Kind k)
{
    switch (k)
    {
    case Kind::Light:
    case Kind::Dark:
    case Kind::Restack: return sessionKind(in) == static_cast<int>(k);
    case Kind::Link: return in.link == updapi::Phase::Downloading || in.link == updapi::Phase::Verifying;
    case Kind::Drive: return driveInstall(in);
    case Kind::All: return is(in.all, "checking") || is(in.all, "running");
    case Kind::Catalog:
        return in.cat == catapi::Phase::Build || in.cat == catapi::Phase::Waiting || in.cat == catapi::Phase::Upload;
    }
    return false;
}

Verdict cancelVerdict(const Inputs &in, Kind k)
{
    if (!running(in, k))
        return Verdict::NoJob;
    switch (k)
    {
    case Kind::Light:
    case Kind::Dark:
    case Kind::Restack: return Verdict::Ok;
    case Kind::Link: return in.link == updapi::Phase::Downloading && in.linkGot == 0 ? Verdict::Ok : Verdict::NotNow;
    case Kind::Drive: return driveBeforeLoader(in.drive) ? Verdict::Ok : Verdict::NotNow;
    case Kind::All: return is(in.all, "checking") || is(in.allStep, "drive") ? Verdict::Ok : Verdict::NotNow;
    case Kind::Catalog:
    {
        const bool finishing = in.catAssembling || (in.catFiles && in.catFile >= in.catFiles);
        return in.cat == catapi::Phase::Upload || (in.cat == catapi::Phase::Build && finishing) ? Verdict::NotNow
                                                                                                : Verdict::Ok;
    }
    }
    return Verdict::NoJob;
}

const char *verdictCode(Verdict v)
{
    return v == Verdict::Ok ? "ok" : v == Verdict::NotNow ? "notnow" : "nojob";
}

bool toJson(const Inputs &in, char *out, size_t cap)
{
    size_t n = 0;
    bool ok  = true;
    auto add = [&](const char *fmt, auto... a) {
        if (!ok)
            return;
        const int w = std::snprintf(out + n, n < cap ? cap - n : 0, fmt, a...);
        ok          = w >= 0 && n + static_cast<size_t>(w) < cap;
        if (ok)
            n += static_cast<size_t>(w);
    };
    bool first = true;
    // One job: {"kind","state"<extra>[,"percent"],"cancel"}; `extra` is a ready fragment starting with a comma, or "".
    auto job = [&](Kind k, const char *state, const char *extra, int percent) {
        char p[24] = "";
        if (percent >= 0)
            std::snprintf(p, sizeof(p), ",\"percent\":%d", percent > 100 ? 100 : percent);
        add("%s{\"kind\":\"%s\",\"state\":\"%s\"%s%s,\"cancel\":%s}", first ? "" : ",", kindName(k), state, extra, p,
            cancelVerdict(in, k) == Verdict::Ok ? "true" : "false");
        first = false;
    };
    add("%s", "{\"jobs\":[");
    char ex[96];
    const int sk = sessionKind(in);
    if (sk >= 0)
    {
        const Kind k = static_cast<Kind>(sk);
        const char *st = in.stacking ? "stacking" : sessionStateName(in.state);
        if (k == Kind::Restack)
            ex[0] = 0;
        else if (k == Kind::Dark && in.pairs > 0)
            std::snprintf(ex, sizeof(ex), ",\"done\":%d,\"count\":%d,\"pair\":%d,\"pairs\":%d", in.done, in.count, in.pair, in.pairs);
        else
            std::snprintf(ex, sizeof(ex), ",\"done\":%d,\"count\":%d", in.done, in.count);
        job(k, st, ex, -1);
    }
    if (running(in, Kind::Link))
        job(Kind::Link, in.link == updapi::Phase::Verifying ? "verifying" : "downloading", "",
            in.link == updapi::Phase::Verifying ? 100 : pct(in.linkGot, in.linkTotal));
    if (running(in, Kind::Drive))
        job(Kind::Drive, in.drive, "", in.drivePercent);
    if (running(in, Kind::All))
    {
        std::snprintf(ex, sizeof(ex), ",\"step\":%d,\"steps\":%d,\"name\":\"%s\"", in.allStepNo, in.allSteps, in.allStep ? in.allStep : "");
        job(Kind::All, in.all, ex, in.allPercent);
    }
    if (running(in, Kind::Catalog))
        job(Kind::Catalog, catapi::phaseName(in.cat), "",
            in.cat == catapi::Phase::Build && in.catFiles ? pct(in.catFile, in.catFiles) : -1);
    add("%s", "]}");
    return ok;
}
}  // namespace bridge::jobs
