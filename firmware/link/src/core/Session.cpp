#include "core/Session.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "core/Fits.hpp"
#include "core/JsonLite.hpp"
#include "core/Nights.hpp"
#include "core/Solve.hpp"

namespace bridge
{
SessionPost sessionPostVerdict(const char *body, size_t n, SessionStart &start, bool &stack)
{
    SessionStart s{};
    double exp = 0;
    long count = 0, gain = 1;
    bool stop = false, stk = true, dark = false, preset = false, autoExp = false, dither = false;
    bool hasExp = false, hasCount = false, hasGain = false, hasTarget = false, hasTime = false, hasStop = false,
         hasStack = false, hasDark = false, hasPreset = false, hasAuto = false, hasTz = false, hasName = false,
         hasDither = false, moon = false, hasMoon = false;
    long tz = 0;
    if (!jsonFlatDecimal(body, n, "exp", exp, hasExp) || !jsonFlatInt(body, n, "count", count, hasCount) ||
        !jsonFlatInt(body, n, "gain", gain, hasGain) ||
        !jsonFlatString(body, n, "target", s.target, sizeof(s.target), hasTarget) ||
        !jsonFlatString(body, n, "time", s.time, sizeof(s.time), hasTime) ||
        !jsonFlatBool(body, n, "stop", stop, hasStop) || !jsonFlatBool(body, n, "stack", stk, hasStack) ||
        !jsonFlatBool(body, n, "dark", dark, hasDark) || !jsonFlatBool(body, n, "preset", preset, hasPreset) ||
        !jsonFlatBool(body, n, "auto", autoExp, hasAuto) || !jsonFlatInt(body, n, "tz", tz, hasTz) ||
        !jsonFlatString(body, n, "name", s.name, sizeof(s.name), hasName) ||
        !jsonFlatBool(body, n, "dither", dither, hasDither) || !jsonFlatBool(body, n, "moon", moon, hasMoon))
        return SessionPost::BadRequest;
    if (hasStop)
    {
        if (!stop || hasExp || hasCount || hasGain || hasTarget || hasTime || hasDark || hasPreset || hasAuto || hasTz ||
            hasName || hasDither || hasMoon)
            return SessionPost::BadRequest;
        stack = !hasStack || stk;
        return SessionPost::Stop;
    }
    if ((hasPreset && !preset) || (hasAuto && !autoExp) || (hasPreset && hasAuto))
        return SessionPost::BadRequest;
    if (hasMoon)
    {
        // The Link sets everything but the shots (1 or the two batch sizes), the time and the page's notes.
        if (!moon || hasExp || hasGain || hasTarget || hasDark || hasDither || hasStack || hasPreset || hasAuto ||
            !hasCount || (count != 1 && count != 50 && count != 100))
            return SessionPost::BadRequest;
        std::snprintf(s.target, sizeof(s.target), "MOON");
    }
    if (hasPreset || hasAuto)
    {
        // Shots 10 or 20, or 1 (a single shot: the camera button), and the gain named; Auto's gain is x1/x2/x4 and its
        // exposure the Link's; neither is a dark.
        const bool gainOk = hasAuto ? gain == 1 || gain == 2 || gain == 4 : gain >= 1;
        if (hasDark || !hasGain || !gainOk || (count != 1 && count != 10 && count != 20) || (hasAuto && hasExp))
            return SessionPost::BadRequest;
    }
    if (hasStack || (!hasExp && !hasAuto && !hasMoon) || (hasExp && (exp < kSessionExpMin || exp > kSessionExpMax)) ||
        !hasCount || count < 1 || count > kSessionCountMax || gain < 0 || gain > kSessionGainMax || !nights::targetOk(s.target))
        return SessionPost::BadRequest;
    if (hasTime && s.time[0] && nights::phoneUtc(s.time) == 0)
        return SessionPost::BadRequest;
    if (hasTz && (tz < -kSessionTzMax || tz > kSessionTzMax))
        return SessionPost::BadRequest;
    if ((hasName && !s.name[0]) || (dither && dark))
        return SessionPost::BadRequest;
    for (const char *p = s.name; *p; ++p)  // text for session.txt: printable ASCII, no quote or backslash
        if (*p < 0x20 || *p > 0x7E || *p == '"' || *p == '\\')
            return SessionPost::BadRequest;
    s.tzMin = hasTz ? static_cast<int>(tz) : kSessionTzNone;
    s.mode  = hasMoon ? SessionMode::Moon : hasAuto ? SessionMode::Auto : hasPreset ? SessionMode::Preset : SessionMode::Custom;
    s.exp   = exp;  // Auto: 0 until sessionAutoLock
    s.count = static_cast<int>(count);
    s.gain  = gain < 1 ? 1 : static_cast<int>(gain);
    s.dark   = dark;
    s.dither = dither;
    if (dark && !s.target[0])
        std::snprintf(s.target, sizeof(s.target), "DARK");
    start   = s;
    return SessionPost::Start;
}

const char *sessionModeName(SessionMode m)
{
    switch (m)
    {
    case SessionMode::Custom: return "custom";
    case SessionMode::Preset: return "preset";
    case SessionMode::Auto: return "auto";
    case SessionMode::Moon: return "moon";
    }
    return "custom";
}

double sessionAutoExposure(double probeExp, int median)
{
    constexpr int kRungs = static_cast<int>(sizeof(kAutoLadder) / sizeof(kAutoLadder[0]));
    if (median >= kAutoSatAdu)
        return kAutoLadder[0];
    if (median <= kAutoBlackAdu)
        return kAutoLadder[kRungs - 1];
    const double want = probeExp * (kAutoTargetAdu - kAutoBlackAdu) / (median - kAutoBlackAdu);
    double e          = kAutoLadder[0];
    for (double r : kAutoLadder)
        if (r <= want * (1 + 1e-9))  // down to the ladder; an exact rung stays
            e = r;
    return e;
}

bool sessionAutoLock(SessionStart &s, double probeExp, int median)
{
    if (s.mode != SessionMode::Auto || s.exp > 0)
        return false;
    s.exp = sessionAutoExposure(probeExp, median);
    return true;
}

bool sessionDarkAdvice(SessionMode mode, bool listed, bool dark, SessionState state, int count, int done, int stacked,
                       bool masterThere)
{
    return mode != SessionMode::Moon && !(mode == SessionMode::Preset && listed) && !dark && state == SessionState::Done && count > 0 &&
           done == count && stacked == count && !masterThere;
}

bool sessionRestackOk(double exp, int gain)
{
    return exp > 0 && exp <= kSessionExpMax && gain >= 1 && gain <= kSessionGainMax;
}

bool sessionExpText(double exp, char *out, size_t cap)
{
    if (!(exp > 0) || exp > 1e6)
        return false;
    const long milli = std::lround(exp * 1000);
    int n;
    if (milli < 10)  // the Moon's millisecond exposures: five decimals (every value of 10 ms or more keeps its bytes)
    {
        const long c = std::lround(exp * 1e5);
        if (c < 1)
            return false;
        n = std::snprintf(out, cap, "0.%05ld", c);
        while (n > 0 && static_cast<size_t>(n) < cap && out[n - 1] == '0')
            out[--n] = '\0';
    }
    else if (milli % 1000 == 0)
        n = std::snprintf(out, cap, "%ld", milli / 1000);
    else
    {
        n = std::snprintf(out, cap, "%ld.%03ld", milli / 1000, milli % 1000);
        while (n > 0 && static_cast<size_t>(n) < cap && out[n - 1] == '0')
            out[--n] = '\0';
    }
    return n > 0 && static_cast<size_t>(n) < cap;
}

namespace
{
bool stampOfStart(const SessionStart &s, uint32_t seq, nights::Stamp &st)
{
    if (s.time[0])
    {
        const uint32_t utc = nights::utcOfCompact(s.time);
        nights::Stamp at;  // a dark batch's night: its first pair's
        if (utc < nights::kClockFrom || !nights::stampOf(utc, 0, s.site, st) ||
            (s.nightUtc && !nights::stampOf(s.nightUtc, 0, s.site, at)))
            return false;
        if (s.nightUtc)
            std::memcpy(st.night, at.night, sizeof(st.night));
        return true;
    }
    return nights::stampOf(0, seq, s.site, st);
}
}  // namespace

bool sessionId(const SessionStart &s, uint32_t seq, char *out, size_t cap)
{
    nights::Stamp st;
    return s.exp > 0 && stampOfStart(s, seq, st) &&  // Auto: no name before sessionAutoLock
           nights::runLeaf(st, s.dark, s.target, s.mode == SessionMode::Auto, s.exp, s.gain, s.count, out, cap);
}

bool sessionDir(const SessionStart &s, uint32_t seq, char *out, size_t cap)
{
    nights::Stamp st;
    char leaf[nights::kLeafMax];
    return s.exp > 0 && stampOfStart(s, seq, st) &&  // Auto: no folder before sessionAutoLock
           nights::runLeaf(st, s.dark, s.target, s.mode == SessionMode::Auto, s.exp, s.gain, s.count, leaf, sizeof(leaf)) &&
           (s.dark ? nights::runDir("", nights::Group::DarkRuns, leaf, out, cap)  // OAFE/DARKS/RUNS, beside the masters
                   : nights::runDir(st.night, nights::Group::Sessions, leaf, out, cap));
}

bool sessionPointing(const char *ra, const char *dec, uint32_t utc, char *raOut, char *decOut)
{
    RaDec p{};
    if (!ra || !dec || !utc || !lxParseRa(ra, std::strlen(ra), p.ra) || !lxParseDec(dec, std::strlen(dec), p.dec))
        return false;
    p = precessToJ2000(p, utc / 86400.0 + 2440587.5);
    // RA in tenths of a second of time, Dec in whole arcseconds, rounded once (no "60" field).
    const unsigned t = static_cast<unsigned>(std::lround(p.ra / 15.0 * 36000.0)) % (24u * 36000u);
    const unsigned a = std::min(static_cast<unsigned>(std::lround(std::fabs(p.dec) * 3600.0)), 90u * 3600u);
    std::snprintf(raOut, kSessionPointingMax, "%02u %02u %02u.%u", t / 36000u, t / 600u % 60u, t / 10u % 60u, t % 10u);
    std::snprintf(decOut, kSessionPointingMax, "%c%02u %02u %02u", p.dec < 0 ? '-' : '+', a / 3600u, a / 60u % 60u,
                  a % 60u);
    return true;
}

bool sessionLocalIso(uint32_t utc, int tzMin, char *out, size_t cap)
{
    char iso[24];
    if (!utc || tzMin < -kSessionTzMax || tzMin > kSessionTzMax ||
        !nights::isoOf(static_cast<uint32_t>(static_cast<int64_t>(utc) + tzMin * 60), iso, sizeof(iso)))
        return false;
    const int a = tzMin < 0 ? -tzMin : tzMin;
    const int k = std::snprintf(out, cap, "%.19s%c%02d:%02d", iso, tzMin < 0 ? '-' : '+', a / 60, a % 60);
    return k > 0 && static_cast<size_t>(k) < cap;
}

bool sessionLogTail(const SessionTail &t, char *out, size_t cap)
{
    char local[32] = "", guide[64] = "guide_rms=none\n";
    if (!sessionLocalIso(t.endUtc, t.tzMin, local, sizeof(local)))
        local[0] = '\0';
    if (t.guideN > 0)
        std::snprintf(guide, sizeof(guide), "guide_rms=%.2f/%.2f/%.2f\nguide_rms_n=%d\n", t.rmsRa, t.rmsDec, t.rmsTotal,
                      t.guideN);
    const int k = std::snprintf(out, cap, "%s%s%s%ssat_max_pct=%.2f\nsat_frames=%d\n", local[0] ? "end_local=" : "", local,
                                local[0] ? "\n" : "", guide, t.satMaxPct, t.satFrames);
    return k > 0 && static_cast<size_t>(k) < cap;
}

bool sessionMoonLine(char *out, size_t cap, int saved, int skipped, float sMin, float sMed, float sMax, int nMed)
{
    const int k = std::snprintf(out, cap, "moon: frames=%d skipped=%d sharp=%.5f/%.5f/%.5f disc_n=%d\n", saved, skipped,
                                static_cast<double>(sMin), static_cast<double>(sMed), static_cast<double>(sMax), nMed);
    return k > 0 && static_cast<size_t>(k) < cap;
}

bool sessionModeOfText(const char *head, size_t n, SessionMode &m)
{
    static const char kKey[] = "mode=";
    const char *last         = nullptr;
    size_t lastLen           = 0;
    for (size_t i = 0; head && i < n;)
    {
        const char *nl = static_cast<const char *>(std::memchr(head + i, '\n', n - i));
        if (!nl)
            break;  // a cut line is not a line
        const size_t len = static_cast<size_t>(nl - (head + i));
        if (len >= sizeof(kKey) - 1 && std::strncmp(head + i, kKey, sizeof(kKey) - 1) == 0)
        {
            last    = head + i + sizeof(kKey) - 1;
            lastLen = len - (sizeof(kKey) - 1);
            if (lastLen && last[lastLen - 1] == '\r')
                --lastLen;
        }
        i = static_cast<size_t>(nl - head) + 1;
    }
    if (!last)
        return false;
    for (SessionMode c : {SessionMode::Custom, SessionMode::Preset, SessionMode::Auto, SessionMode::Moon})
        if (std::strlen(sessionModeName(c)) == lastLen && std::strncmp(last, sessionModeName(c), lastLen) == 0)
        {
            m = c;
            return true;
        }
    return false;
}

bool sessionLogHead(const SessionLog &l, char *out, size_t cap)
{
    const SessionStart &s = *l.s;
    char exp[16];
    if (!sessionExpText(s.exp, exp, sizeof(exp)))
        return false;
    size_t n = 0;
    bool ok  = true;
    auto add = [&](const char *key, const char *val, size_t len) {
        if (!val || !ok)
            return;
        const int k = std::snprintf(out + n, cap - n, "%s=%.*s\n", key, static_cast<int>(len), val);
        ok          = k > 0 && static_cast<size_t>(k) < cap - n;
        n += ok ? static_cast<size_t>(k) : 0;
    };
    auto line = [&](const char *key, const char *val) { add(key, val, val ? std::strlen(val) : 0); };
    char num[24];
    line("mode", sessionModeName(s.mode));
    line("type", s.dark ? "dark" : "light");
    line("target", s.target);
    line("exposure", exp);
    std::snprintf(num, sizeof(num), "%.6f", l.exposureSet);
    line("exposure_set", num);
    if (s.mode == SessionMode::Moon)
    {
        line("exposure_locked", exp);
        std::snprintf(num, sizeof(num), "%d", l.lines);
        line("exposure_lines", l.lines > 0 ? num : nullptr);
        char probes[64] = "";
        for (int i = 0, k = 0; i < l.nProbes && i < kSessionMoonProbesMax; ++i)
            k += std::snprintf(probes + k, sizeof(probes) - k, "%s%d:%d", i ? "/" : "", l.probes[i].lines, l.probes[i].stat);
        line("moon_probes", probes[0] ? probes : nullptr);
        char disc[48];
        std::snprintf(disc, sizeof(disc), "%.1f,%.1f,%d", static_cast<double>(l.discCx), static_cast<double>(l.discCy), l.discN);
        line("disc", l.disc ? disc : nullptr);
    }
    if (s.mode == SessionMode::Auto)
    {
        char probe[16];
        line("probe_exposure", sessionExpText(l.probeExp, probe, sizeof(probe)) ? probe : nullptr);
        std::snprintf(num, sizeof(num), "%d", l.probeMedian);
        line("probe_median", l.probeMedian >= 0 ? num : nullptr);
        line("exposure_locked", exp);
    }
    std::snprintf(num, sizeof(num), "%d", s.gain);
    line("gain", num);
    std::snprintf(num, sizeof(num), "%d", s.count);
    line("count", num);
    line("dither", s.dither ? "on" : nullptr);  // off: no line (older texts never had one)
    line("start_utc", l.start);
    const uint32_t start = nights::phoneUtc(s.time);  // the night's noon (none for NODATE)
    const uint32_t utc   = start && s.nightUtc ? s.nightUtc : start;
    const OpticsSite none{};
    const OpticsSite &site = l.site ? *l.site : none;  // only what the location setting lets out (was: the night's)
    // The night's local solar noon is 12:00 UTC minus the longitude: with a site it is written only when the setting
    // lets the longitude out, from that longitude (Fuzzy: whole degrees); with no site it is noon UTC (nothing to hide).
    const nights::Site noonSite{site.lon, true};
    char noon[24];
    line("night_noon_utc",
         utc && (!s.site.known || site.hasLon) &&
                 nights::isoOf(nights::nightNoonUtc(nights::nightOf(utc, s.site.lonEast, s.site.known),
                                                    s.site.known ? noonSite : s.site),
                               noon, sizeof(noon))
             ? noon
             : nullptr);
    char local[32];
    line("start_local", sessionLocalIso(start, s.tzMin, local, sizeof(local)) ? local : nullptr);
    line("target_name", s.name[0] ? s.name : nullptr);
    std::snprintf(num, sizeof(num), "%.4f", site.lat);
    line("site_lat", site.hasLat ? num : nullptr);
    std::snprintf(num, sizeof(num), "%.4f", site.lon);
    line("site_lon", site.hasLon ? num : nullptr);
    line("mount_ra", l.ra);
    line("mount_dec", l.dec);
    line("camera", l.camera);
    if (l.optics)
    {
        const char *o = std::strncmp(l.optics, "optics: ", 8) == 0 ? l.optics + 8 : l.optics;
        add("optics", o, std::strcspn(o, "\n"));
    }
    line("link", l.link);
    line("drive", l.drive);
    return ok;
}

bool sessionStackHistory(const StackHistory &h, char *out, size_t cap)
{
    if (cap == 0)
        return false;
    int n = 0;
    if (h.moon)
    {
        char sk[24] = "";
        if (h.moonSkipped >= 0)
            std::snprintf(sk, sizeof(sk), ", %d skipped", h.moonSkipped);
        n = std::snprintf(out, cap, "moon: disc centroid alignment, %d frames%s\n", h.moonFrames, sk);
    }
    else if (!h.dark && h.master && h.off)
    {
        const char *dot = std::strstr(h.master, ".fits");
        n = std::snprintf(out, cap, "%.*s not applied: %s\n", dot ? static_cast<int>(dot - h.master) : 40, h.master, h.off);
    }
    else if (!h.dark && h.master)
    {
        const char *dot = std::strstr(h.master, ".fits");
        n = std::snprintf(out, cap, "%.*s bias %.1f k %.2f/%.2f/%.2f list %d/frame\n",
                          dot ? static_cast<int>(dot - h.master) : 40, h.master, h.bias, h.kMin, h.kMed, h.kMax, h.listMed);
    }
    else if (!h.dark)
        n = std::snprintf(out, cap, "no matching master dark: no bias, dark or list repair\n");
    if (n < 0 || static_cast<size_t>(n) >= cap || (n > 0 && static_cast<size_t>(n) - 1 > kFitsHistoryMax))
        return false;
    char comb[48];
    if (h.comb == StackComb::Clip)
        std::snprintf(comb, sizeof(comb), "sigma-clip kappa 3, %.2f %% rejected", h.rejectedPct);
    else
        std::snprintf(comb, sizeof(comb), "%s", h.comb == StackComb::Small ? "mean, N <= 4" : "mean, no temporal sigma");
    const int m = h.moon ? std::snprintf(out + n, cap - n, "plain mean; repairs off (moon)")
                : h.dark ? std::snprintf(out + n, cap - n, "%s", comb)
                         : std::snprintf(out + n, cap - n, "%s; repairs hot %d cold %d", comb, h.hot, h.cold);
    return m >= 0 && static_cast<size_t>(m) < cap - n && static_cast<size_t>(m) <= kFitsHistoryMax;
}

const char *sessionEndReason(const char *error, const char *stopReason)
{
    return error ? error : stopReason ? stopReason : "done";
}

bool sessionCalibText(bool master, float k, bool fallback, float sigma, float die, char *out, size_t cap)
{
    char kt[16] = "";
    if (master && fallback)
        std::snprintf(kt, sizeof(kt), " k=fallback");
    else if (master)
        std::snprintf(kt, sizeof(kt), " k=%.4f", k);
    char dt[16] = "";
    if (die >= 0)
        std::snprintf(dt, sizeof(dt), " die=%.1f", die);
    const int n = std::snprintf(out, cap, "%s sigma=%.2f%s", kt, sigma, dt);
    return n > 0 && static_cast<size_t>(n) < cap;
}

uint32_t sessionSeqOf(const char *name)
{
    nights::Leaf l;
    const bool run = nights::parseLeaf(name, l);  // a run folder, either form: S nnnn at the end (new) or the start (old)
    const char *s  = run ? l.head : name;         // else an older name: the start
    if (s == nullptr || (s[0] != 'S' && s[0] != 's'))
        return 0;
    uint32_t v = 0;
    for (int i = 1; i <= 4; ++i)
    {
        if (s[i] < '0' || s[i] > '9')
            return 0;
        v = v * 10 + static_cast<uint32_t>(s[i] - '0');
    }
    return (run ? s[5] == '\0' : s[5] == '_') && v >= 1 && v <= kSessionSeqMax ? v : 0;
}

int sessionLostSlots(int64_t prevUs, int64_t curUs, uint32_t frameMs, uint32_t busyMs)
{
    if (frameMs == 0 || curUs <= prevUs || busyMs >= frameMs)
        return 0;
    const long periods = std::lround(static_cast<double>(curUs - prevUs) / (frameMs * 1000.0));
    return periods > 1 ? static_cast<int>(periods - 1) : 0;
}

SessionTiming sessionTiming(double exp)
{
    constexpr double kSysclk = 1e7;  // Hz
    SessionTiming t{};
    const double clocks = exp * kSysclk;  // exposure in SYSCLK periods = lines * HTS
    int hts             = static_cast<int>(std::ceil(clocks / kOvLinesMax));
    t.hts               = hts < kOvHtsMin ? kOvHtsMin : hts > kOvHtsMax ? kOvHtsMax : hts;
    long lines          = std::lround(clocks / t.hts);
    t.lines             = lines < 1 ? 1 : lines > kOvLinesMax ? kOvLinesMax : static_cast<int>(lines);
    t.vts               = t.lines + 8 < kOvVtsMin ? kOvVtsMin : t.lines + 8;
    t.exposure          = t.lines * static_cast<double>(t.hts) / kSysclk;
    t.frame             = t.vts * static_cast<double>(t.hts) / kSysclk;
    return t;
}

int sessionGainReg(int gain)
{
    const int g = gain < 1 ? 1 : gain;
    const int r = g * 16;
    return r > 1023 ? 1023 : r;
}

const char *sessionStateName(SessionState s)
{
    switch (s)
    {
    case SessionState::Idle: return "idle";
    case SessionState::Metering: return "metering";
    case SessionState::Exposing: return "exposing";
    case SessionState::Saving: return "saving";
    case SessionState::Stacking: return "stacking";
    case SessionState::Done: return "done";
    case SessionState::Failed: return "failed";
    }
    return "idle";
}

bool sessionStatusJson(const SessionStatus &s, char *out, size_t cap)
{
    char error[48] = "";
    if (s.error)
        std::snprintf(error, sizeof(error), ",\"error\":\"%s\"", s.error);
    char exp[16] = "0";
    if (s.exp > 0 && !sessionExpText(s.exp, exp, sizeof(exp)))
        return false;
    char pair[48] = "";
    if (s.pairs > 0)
        std::snprintf(pair, sizeof(pair), ",\"pair\":%d,\"pairs\":%d,\"gain\":%d", s.pair, s.pairs, s.gain);
    char advice[128] = "", temp[64] = "";
    const bool other = s.adviceUsed && *s.adviceUsed && s.adviceKey && std::strcmp(s.adviceUsed, s.adviceKey) != 0;
    if (s.adviceKey && *s.adviceKey && std::strcmp(s.adviceKey, kTempKeyNone) != 0)
        std::snprintf(temp, sizeof(temp), other ? ",\"temp\":\"%.11s\",\"used\":\"%.11s\",\"gap\":%d"
                                                                         : ",\"temp\":\"%.11s\"",
                      s.adviceKey, s.adviceUsed, s.adviceGap);
    if (s.darkAdvice)
        std::snprintf(advice, sizeof(advice), ",\"darkAdvice\":{\"exp\":%s,\"gain\":%d%s}", exp, s.adviceGain, temp);
    char skipped[24] = "";
    if (s.mode == SessionMode::Moon)
        std::snprintf(skipped, sizeof(skipped), ",\"skipped\":%d", s.skipped);
    const int n = std::snprintf(out, cap,
                                "{\"state\":\"%s\",\"mode\":\"%s\",\"id\":\"%s\",\"dir\":\"%s\",\"exp\":%s,\"count\":%d,\"done\":%d,"
                                "\"stacked\":%d%s,\"stack\":\"%s\",\"fits\":\"%s\",\"sat\":%.2f,\"over\":%s%s%s%s}",
                                sessionStateName(s.state), sessionModeName(s.mode), s.id ? s.id : "", s.dir ? s.dir : "", exp,
                                s.count, s.done, s.stacked, error, s.stack ? s.stack : "", s.fits ? s.fits : "",
                                static_cast<double>(s.sat), s.sat > kSessionOverPct ? "true" : "false", skipped, pair, advice);
    return n > 0 && static_cast<size_t>(n) < cap;
}

namespace
{
using nights::civilFromDays;
using nights::daysFromCivil;

int digits(const char *p, int n)
{
    int v = 0;
    for (int i = 0; i < n; ++i)
        v = v * 10 + (p[i] - '0');
    return v;
}
}  // namespace

bool sessionTimeOfFits(const char *d, char *out, size_t cap)
{
    if (cap)
        out[0] = '\0';
    // "YYYY-MM-DDTHH:MM:SS": the digits and separators in place (utcOfCompact checks the date and time of day).
    static const char kForm[] = "dddd-dd-ddTdd:dd:dd";
    for (size_t i = 0; i + 1 < sizeof(kForm); ++i)
        if (!d || (kForm[i] == 'd' ? !std::isdigit(static_cast<unsigned char>(d[i])) : d[i] != kForm[i]))
            return false;
    char c[17];
    std::snprintf(c, sizeof(c), "%.4s%.2s%.2sT%.2s%.2s%.2sZ", d, d + 5, d + 8, d + 11, d + 14, d + 17);
    if (cap < sizeof(c) || nights::phoneUtc(c) == 0)
        return false;
    std::memcpy(out, c, sizeof(c));
    return true;
}

int sessionBiasLine(const char *line, double &bias)
{
    static const char kKey[] = "bias=";
    if (!line || std::strncmp(line, kKey, sizeof(kKey) - 1) != 0)
        return 0;
    const char *v = line + sizeof(kKey) - 1;
    char *end     = nullptr;
    const double b = std::strtod(v, &end);
    if (end == v || !std::isfinite(b) || b < 0 || b > 255)
        return -1;
    while (*end == '\r' || *end == '\n')
        ++end;
    if (*end)
        return -1;
    bias = b;
    return 1;
}

bool sessionTimeAfter(const char *t, uint32_t seconds, char *out, size_t cap)
{
    char check[24];
    if (!fitsDate(t, check, sizeof(check)))
        return false;
    const long day  = daysFromCivil(digits(t, 4), static_cast<unsigned>(digits(t + 4, 2)), static_cast<unsigned>(digits(t + 6, 2)));
    long secs       = day * 86400L + digits(t + 9, 2) * 3600L + digits(t + 11, 2) * 60L + digits(t + 13, 2) +
                static_cast<long>(seconds);
    long y          = 0;
    unsigned m = 0, d = 0;
    civilFromDays(secs / 86400, y, m, d);
    secs %= 86400;
    const int n = std::snprintf(out, cap, "%04ld-%02u-%02uT%02ld:%02ld:%02ld", y, m, d, secs / 3600, secs / 60 % 60,
                                secs % 60);
    return n == 19 && static_cast<size_t>(n) < cap;
}

bool sessionFitsCard(int count, uint64_t frameBytes, uint64_t stackBytes, uint32_t freeMB)
{
    constexpr uint64_t kMB = 1024ull * 1024ull;
    const uint64_t need    = static_cast<uint64_t>(count < 0 ? 0 : count) * frameBytes + stackBytes;
    return (need + kMB - 1) / kMB + kSessionMarginMB <= freeMB;
}

bool darkName(double exposure, int gain, const char *tempKey, char *out, size_t cap)
{
    char exp[16];
    if (!sessionExpText(exposure, exp, sizeof(exp)) || gain < 1)
        return false;
    const int n = std::snprintf(out, cap, "%ss_x%d_%s_%s.fits", exp, gain, kModeKey, tempKey);
    return n > 0 && static_cast<size_t>(n) < cap;
}

MasterPick pickMaster(double exposure, int gain, const char *wantKey, bool (*have)(void *, const char *), void *ctx)
{
    MasterPick m{"", 0, false};
    char name[56];
    auto try_ = [&](const char *key) {
        if (!darkName(exposure, gain, key, name, sizeof(name)) || !have(ctx, name))
            return false;
        std::snprintf(m.key, sizeof(m.key), "%s", key);
        m.found = true;
        return true;
    };
    int want = 0;
    if (std::strcmp(wantKey, kTempKeyNone) != 0 && std::sscanf(wantKey, "t%d", &want) == 1)
    {
        want = std::clamp(want, -100, 100);  // a real key is -23..~100 C; keeps want + gap far from overflow
        for (int gap : {0, -5, 5, -10, 10})  // colder first at each distance
        {
            char key[16];  // an int fits "t%d"
            std::snprintf(key, sizeof(key), "t%d", want + gap);
            if (try_(key))
            {
                m.gapC = gap < 0 ? -gap : gap;
                return m;
            }
        }
    }
    try_(kTempKeyNone);
    return m;
}

bool sessionTempText(const TempStats &st, const char *key, int gapC, char *out, size_t cap)
{
    if (cap == 0)
        return false;
    out[0] = '\0';
    if (st.n == 0 && std::strcmp(key, kTempKeyNone) == 0)
        return true;
    char c[48] = "none";
    if (st.n > 0)
        std::snprintf(c, sizeof(c), "%.1f/%.1f/%.1f", st.min, st.med, st.max);
    char g[24] = "";
    if (gapC >= 0)
        std::snprintf(g, sizeof(g), "dark_gap_c=%d\n", gapC);
    const int n = std::snprintf(out, cap, "ccd_temp=%s\ntemp_key=%s\n%s", c, key, g);
    return n > 0 && static_cast<size_t>(n) < cap;
}

bool sessionMasterKey(const char *tail, size_t n, double exposure, int gain, char *key, size_t cap)
{
    static const char kLine[] = "\nmaster=";
    constexpr size_t kL       = sizeof(kLine) - 1;
    if (!tail || n < kL)
        return false;
    const char *v = nullptr;  // the last one's value
    for (size_t i = 0; i + kL <= n; ++i)
        if (std::memcmp(tail + i, kLine, kL) == 0)
            v = tail + i + kL;
    if (!v)
        return false;
    const char *end = static_cast<const char *>(std::memchr(v, '\n', n - (v - tail)));
    if (!end)  // a whole line only
        return false;
    std::string_view line(v, static_cast<size_t>(end - v));
    if (line.substr(0, 5) == "kept:")
        line.remove_prefix(5);
    if (line.substr(0, 11) != "OAFE/DARKS/")
        return false;
    line.remove_prefix(11);
    const size_t us = line.rfind('_');
    if (us == std::string_view::npos || line.size() < 5 || line.substr(line.size() - 5) != ".fits")
        return false;
    const std::string_view k = line.substr(us + 1, line.size() - 5 - us - 1);
    bool ok = k == kTempKeyNone;
    if (!ok && k.size() >= 2 && k.size() <= 5 && k[0] == 't')
    {
        ok = true;
        for (size_t i = 1; i < k.size(); ++i)
            ok = ok && (std::isdigit(static_cast<unsigned char>(k[i])) || (i == 1 && k[i] == '-' && k.size() > 2));
    }
    char want[12], name[64];
    if (!ok || k.size() >= sizeof(want) || k.size() >= cap)
        return false;
    std::memcpy(want, k.data(), k.size());
    want[k.size()] = '\0';
    if (!darkName(exposure, gain, want, name, sizeof(name)) || line != name)
        return false;
    std::memcpy(key, want, k.size() + 1);
    return true;
}

bool stackPartWaits(long partSize, int partErr, long fileSize)
{
    return (partSize >= 0 || partErr != ENOENT) && fileSize < 0;
}

bool darkCurrent(const char *hdr, size_t n)
{
    char v[72], w[72];
    if (!fitsCard(hdr, n, "EXPTIME", v, sizeof(v)))
        return true;
    return !exposureWasCut(fitsCard(hdr, n, "OAFEVTS", w, sizeof(w)) ? 1 : 0, std::strtod(v, nullptr));
}

bool darkMatches(const char *hdr, size_t n, double exposure, int gain, int w, int h, const char *tempKey)
{
    char v[72];
    auto num = [&](const char *key, double &out) {
        if (!fitsCard(hdr, n, key, v, sizeof(v)))
            return false;
        char *end = nullptr;
        out       = std::strtod(v, &end);
        return end != v;
    };
    double bitpix = 0, w1 = 0, h1 = 0, e = 0, g = 0;
    if (!num("BITPIX", bitpix) || !num("NAXIS1", w1) || !num("NAXIS2", h1) || !num("EXPTIME", e) || !num("GAIN", g))
        return false;
    if (!fitsCard(hdr, n, "IMAGETYP", v, sizeof(v)) || std::strcmp(v, "DARK") != 0 || !darkCurrent(hdr, n))
        return false;
    if (!fitsCard(hdr, n, "OAFEMODE", v, sizeof(v)) || std::strcmp(v, kModeKey) != 0 ||
        !fitsCard(hdr, n, "OAFETEMP", v, sizeof(v)) || std::strcmp(v, tempKey) != 0)
        return false;
    const double tol = std::fmax(0.001, 0.005 * exposure);
    return bitpix == -32 && w1 == w && h1 == h && g == gain && std::fabs(e - exposure) <= tol;
}

}  // namespace bridge
