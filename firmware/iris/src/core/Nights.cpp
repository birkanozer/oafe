#include "core/Nights.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/Files.hpp"
#include "core/Session.hpp"

namespace iris::nights
{
const char *const kNoDate = "NODATE";
const char *const kDarkRunsDir = "OAC/DARKS/RUNS";

namespace
{
bool digits(const char *s, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}

int num(const char *p, int n)
{
    int v = 0;
    for (int i = 0; i < n; ++i)
        v = v * 10 + (p[i] - '0');
    return v;
}

bool dateOk(int y, int m, int d)
{
    static const int kDays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > kDays[m - 1])
        return false;
    return !(m == 2 && d == 29 && (y % 4 != 0 || (y % 100 == 0 && y % 400 != 0)));
}

// "HHMMSS" with a real time of day: seconds since midnight, -1 else.
long hhmmss(const char *s, size_t n)
{
    if (n != 6 || !digits(s, 6))
        return -1;
    const int h = num(s, 2), m = num(s + 2, 2), sec = num(s + 4, 2);
    return h < 24 && m < 60 && sec < 60 ? h * 3600L + m * 60L + sec : -1;
}

// "S nnnn": the number 1..kSeqMax, 0 else.
uint32_t seqHead(const char *s, size_t n)
{
    if (n != 5 || (s[0] != 'S' && s[0] != 's') || !digits(s + 1, 4))
        return 0;
    const uint32_t v = static_cast<uint32_t>(num(s + 1, 4));
    return v >= 1 && v <= kSeqMax ? v : 0;
}

// "yyyymmddhhmmss" of a real date and time of day (a new-form name's UTC start).
bool tsOk(const char *s, size_t n)
{
    return n == 14 && digits(s, 14) && dateOk(num(s, 4), num(s + 4, 2), num(s + 6, 2)) && hhmmss(s + 8, 6) >= 0;
}

// The UTC seconds of a tsOk text.
uint32_t tsUtc(const char *s)
{
    return static_cast<uint32_t>(daysFromCivil(num(s, 4), static_cast<unsigned>(num(s + 4, 2)), static_cast<unsigned>(num(s + 6, 2))) *
                                     86400L +
                                 hhmmss(s + 8, 6));
}

bool fits(int n, size_t cap) { return n > 0 && static_cast<size_t>(n) < cap; }

// The head of a name: the part before its first '_' (or '.').
size_t headLen(const char *name)
{
    size_t n = 0;
    while (name[n] && name[n] != '_' && name[n] != '.')
        ++n;
    return n;
}
}  // namespace

long daysFromCivil(long y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const long era     = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long>(doe) - 719468;
}

void civilFromDays(long z, long &y, unsigned &m, unsigned &d)
{
    z += 719468;
    const long era     = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y                  = static_cast<long>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp  = (5 * doy + 2) / 153;
    d                  = doy - (153 * mp + 2) / 5 + 1;
    m                  = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
}

uint32_t utcOfCompact(const char *t)
{
    if (t == nullptr || std::strlen(t) != 16 || !digits(t, 8) || t[8] != 'T' || t[15] != 'Z')
        return 0;
    const long tod = hhmmss(t + 9, 6);
    const int y = num(t, 4), m = num(t + 4, 2), d = num(t + 6, 2);
    if (tod < 0 || !dateOk(y, m, d))
        return 0;
    return static_cast<uint32_t>(daysFromCivil(y, static_cast<unsigned>(m), static_cast<unsigned>(d)) * 86400L + tod);
}

uint32_t phoneUtc(const char *compact)
{
    const uint32_t utc = utcOfCompact(compact);
    return utc >= kClockFrom && std::strncmp(compact, "2100", 4) < 0 ? utc : 0;  // utc != 0: 4 digits there
}

namespace
{
bool format(uint32_t utc, const char *fmt, char *out, size_t cap)
{
    if (utc < kClockFrom)
        return false;
    long y     = 0;
    unsigned m = 0, d = 0;
    civilFromDays(static_cast<long>(utc / 86400), y, m, d);
    const uint32_t s = utc % 86400;
    return fits(std::snprintf(out, cap, fmt, y, m, d, static_cast<unsigned long>(s / 3600),
                              static_cast<unsigned long>(s / 60 % 60), static_cast<unsigned long>(s % 60)),
                cap);
}
}  // namespace

bool compactOf(uint32_t utc, char *out, size_t cap) { return format(utc, "%04ld%02u%02uT%02lu%02lu%02luZ", out, cap); }
bool isoOf(uint32_t utc, char *out, size_t cap) { return format(utc, "%04ld-%02u-%02uT%02lu:%02lu:%02luZ", out, cap); }

namespace
{
// "20261205213000": the full UTC time a new-form name carries.
bool compactHead(uint32_t utc, char *out, size_t cap) { return format(utc, "%04ld%02u%02u%02lu%02lu%02lu", out, cap); }
}  // namespace

bool parseSiteLon(const char *r, size_t n, double &lonEast)
{
    if (r == nullptr)
        return false;
    if (n && r[n - 1] == '#')
        --n;
    const size_t s = n && (r[0] == '+' || r[0] == '-');
    if (n != s + 6 || !digits(r + s, 3) || (r[s + 3] != '*' && r[s + 3] != ':') || !digits(r + s + 4, 2))
        return false;
    const int deg = num(r + s, 3), min = num(r + s + 4, 2);
    if (deg >= 360 || min >= 60)
        return false;
    const double west = (r[0] == '-' ? -1 : 1) * (deg + min / 60.0);  // the wire counts west positive
    lonEast           = -west + 0.0;                                   // + 0.0: Greenwich is 0, not -0
    if (lonEast <= -180)
        lonEast += 360;
    else if (lonEast > 180)
        lonEast -= 360;
    return true;
}

namespace
{
int64_t lonSeconds(double lonEast) { return static_cast<int64_t>(std::llround(lonEast * 240)); }  // 15 degrees an hour
}  // namespace

long nightOf(uint32_t utc, double lonEast, bool known)
{
    const int64_t t = static_cast<int64_t>(utc) +
                      (known ? lonSeconds(lonEast) - (12 - cfg::kNightSwitchBeforeNoonH) * 3600LL : -43200LL);
    return static_cast<long>(t >= 0 ? t / 86400 : (t - 86399) / 86400);
}

uint32_t nightNoonUtc(long night, const Site &site)
{
    return static_cast<uint32_t>(static_cast<int64_t>(night) * 86400 + 43200 - (site.known ? lonSeconds(site.lonEast) : 0));
}

bool stampOf(uint32_t utc, uint32_t seq, const Site &site, Stamp &out)
{
    out = Stamp{};
    if (utc >= kClockFrom)
    {
        long y     = 0;
        unsigned m = 0, d = 0;
        civilFromDays(nightOf(utc, site.lonEast, site.known), y, m, d);
        std::snprintf(out.night, sizeof(out.night), "%04ld-%02u-%02u", y, m, d);
        return compactHead(utc, out.head, sizeof(out.head));
    }
    if (seq < 1 || seq > kSeqMax)
        return false;
    std::snprintf(out.night, sizeof(out.night), "%s", kNoDate);
    std::snprintf(out.head, sizeof(out.head), "S%04lu", static_cast<unsigned long>(seq));
    return true;
}

// FIELD: the OBJECT card of a light with no target (core/Fits, m26): never a target's name, and read back as none.
static bool isFieldCard(const char *t)
{
    static const char kField[] = "FIELD";
    for (size_t i = 0; i < sizeof(kField); ++i)
        if (std::toupper(static_cast<unsigned char>(t[i])) != kField[i])
            return false;
    return true;
}

bool targetOk(const char *t)
{
    for (const char *p = t; *p; ++p)
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-'))
            return false;
    return !((t[0] == 'N' || t[0] == 'n') && (t[1] == 'T' || t[1] == 't') && t[2] == '\0') && !isFieldCard(t);  // NT: "no target"
}

void nameTarget(const char *target, char *out, size_t cap)
{
    size_t n = 0;
    for (const char *p = target ? target : ""; *p && n < kTargetMax && n + 1 < cap; ++p)
    {
        const char c = *p;
        out[n++] = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ? c : '-';
    }
    if (cap)
        out[n] = '\0';
    if (cap && isFieldCard(out))
        out[0] = '\0';
}

const char *groupFolder(Group g)
{
    switch (g)
    {
    case Group::Sessions: return "RAWS";
    case Group::DarkRuns: return "DARKRUNS";
    case Group::Darks: return "DARKS";
    case Group::Stacked: return "STACKED";
    case Group::Bench: return "RAWS";
    }
    return "RAWS";
}

bool runLeaf(const Stamp &st, bool dark, const char *target, bool autoExp, double exp, int gain, int count, char *out,
             size_t cap)
{
    char e[16], t[kTargetMax + 1];
    if (!sessionExpText(exp, e, sizeof(e)) || !st.head[0])
        return false;
    nameTarget(target, t, sizeof(t));
    return fits(std::snprintf(out, cap, "%s_%s%ss_x%d_n%d_%s", dark ? "DARK" : t[0] ? t : "NT", autoExp ? "auto" : "", e,
                              gain, count, st.head),
                cap);
}

bool legacyLeaf(const char *leaf)
{
    Leaf l;
    return !parseLeaf(leaf, l) || l.legacy;
}

bool runFile(RunFile f, const char *leaf, int k, char *out, size_t cap)
{
    const bool old = legacyLeaf(leaf);
    switch (f)
    {
    case RunFile::Frame:
        if (k < 1 || k > 999)
            return false;
        return old ? fits(std::snprintf(out, cap, "%04d.fits", k), cap)
                   : fits(std::snprintf(out, cap, "%s_%03d.fits", leaf, k), cap);
    case RunFile::StackFits: return fits(std::snprintf(out, cap, "%s%s", old ? "stack" : leaf, ".fits"), cap);
    case RunFile::StackJpg: return fits(std::snprintf(out, cap, "%s%s", old ? "stack" : leaf, ".jpg"), cap);
    case RunFile::Text: return fits(std::snprintf(out, cap, "%s%s", old ? "session" : leaf, ".txt"), cap);
    }
    return false;
}

bool groupDir(const char *night, Group g, char *out, size_t cap)
{
    if (g == Group::Darks)
        return fits(std::snprintf(out, cap, "OAC/DARKS"), cap);
    if (!night || !night[0])
        return g == Group::DarkRuns && fits(std::snprintf(out, cap, "%s", kDarkRunsDir), cap);
    return fits(std::snprintf(out, cap, "OAC/NIGHTS/%s/%s", night, groupFolder(g)), cap);
}

bool runDir(const char *night, Group g, const char *leaf, char *out, size_t cap)
{
    char dir[kRunDirMax];
    return groupDir(night, g, dir, sizeof(dir)) && fits(std::snprintf(out, cap, "%s/%s", dir, leaf), cap);
}

bool stackJpg(const char *dir, char *out, size_t cap)
{
    const char *rel = dir ? std::strstr(dir, "OAC/NIGHTS/") : nullptr;
    RunDir rd;
    if (rel && parseRunDir(rel, rd) && rd.group == Group::Sessions)
        return fits(std::snprintf(out, cap, "OAC/NIGHTS/%s/STACKED/%s.jpg", rd.night, rd.leaf), cap);
    const char *slash = dir ? std::strrchr(dir, '/') : nullptr;
    char name[kLeafMax + 8];
    return slash && runFile(RunFile::StackJpg, slash + 1, 0, name, sizeof(name)) &&
           fits(std::snprintf(out, cap, "%s/%s", dir, name), cap);
}

bool newRunDir(char *dir, size_t cap, int (*make)(void *, const char *, const char *), void *ctx)
{
    char cand[kRunDirMax + 4], jpg[kRunDirMax + 16];
    const size_t lim = cap < sizeof(cand) ? cap : sizeof(cand);
    for (int n = 1; n <= 99; ++n)
    {
        const bool named = n == 1 ? fits(std::snprintf(cand, sizeof(cand), "%s", dir), lim)
                                  : fits(std::snprintf(cand, sizeof(cand), "%s-%d", dir, n), lim);
        const char *leaf = named ? std::strrchr(cand, '/') : nullptr;
        if (!leaf || std::strlen(leaf + 1) >= kLeafMax || !stackJpg(cand, jpg, sizeof(jpg)))
            return false;  // the run's id holds its leaf (kLeafMax)
        const int r = make(ctx, cand, jpg);
        if (r < 0)
            return false;
        if (r > 0)
        {
            std::memcpy(dir, cand, std::strlen(cand) + 1);
            return true;
        }
    }
    return false;
}

namespace
{
bool parseLeafInto(const char *leaf, Leaf &out)
{
    if (leaf == nullptr)
        return false;
    const char *part[5];
    size_t len[5];
    int k = 0;
    for (const char *p = leaf;; ++k)
    {
        if (k == 5)
            return false;
        const char *e = std::strchr(p, '_');
        part[k]       = p;
        len[k]        = e ? static_cast<size_t>(e - p) : std::strlen(p);
        if (!e)
        {
            ++k;
            break;
        }
        p = e + 1;
    }
    if (k < 4)
        return false;
    // A clash suffix "-<n>" at the end of the name (newRunDir for a taken name; older Iris versions wrote them too).
    size_t last = len[k - 1];
    if (const char *dash = static_cast<const char *>(std::memchr(part[k - 1], '-', last)))
    {
        const size_t sl = last - static_cast<size_t>(dash - part[k - 1]) - 1;
        if (sl < 1 || sl > 2 || !digits(dash + 1, sl))
            return false;
        last = static_cast<size_t>(dash - part[k - 1]);
    }
    // The new form ends in the start (a UTC time or S nnnn) and has all five parts; the old one starts with it.
    const bool fresh = k == 5 && (tsOk(part[4], last) || seqHead(part[4], last) != 0);
    const char *hp, *tp = nullptr, *ep, *gp, *cp;
    size_t hl, tl = 0, el, gl, cl;
    if (fresh)
    {
        tp = part[0], tl = len[0], ep = part[1], el = len[1], gp = part[2], gl = len[2], cp = part[3], cl = len[3];
        hp = part[4], hl = last;
    }
    else
    {
        if (hhmmss(part[0], len[0]) < 0 && seqHead(part[0], len[0]) == 0)
            return false;
        hp = part[0], hl = len[0];
        if (k == 5)
            tp = part[1], tl = len[1];
        ep = part[k - 3], el = len[k - 3], gp = part[k - 2], gl = len[k - 2], cp = part[k - 1], cl = last;
    }
    if (fresh && el > 4 && std::strncmp(ep, "auto", 4) == 0)
    {
        out.autoExp = true;
        ep += 4;
        el -= 4;
    }
    if (el < 2 || el >= sizeof(out.exp) || ep[el - 1] != 's' || gl < 2 || gl > 3 || gp[0] != 'x' ||
        !digits(gp + 1, gl - 1) || cl < 2 || cl > 4 || cp[0] != 'n' || !digits(cp + 1, cl - 1))
        return false;
    // The exposure: digits, at most one '.', digits on both sides of it, no leading zero unless it is the only one.
    size_t dot = 0, ndot = 0;
    for (size_t i = 0; i + 1 < el; ++i)
        if (ep[i] == '.')
            dot = i, ++ndot;
        else if (ep[i] < '0' || ep[i] > '9')
            return false;
    const size_t intLen = ndot ? dot : el - 1;
    if (ndot > 1 || (ndot == 1 && (dot == 0 || dot + 2 == el)) || (intLen > 1 && ep[0] == '0'))
        return false;
    if (tp)
    {
        if (tl < 1 || tl > kTargetMax)
            return false;
        for (size_t i = 0; i < tl; ++i)
        {
            const char c = tp[i];
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
                return false;
        }
        if (!(fresh && tl == 2 && tp[0] == 'N' && tp[1] == 'T'))  // NT: no target
            std::memcpy(out.target, tp, tl);
    }
    const int gain = num(gp + 1, static_cast<int>(gl - 1)), count = num(cp + 1, static_cast<int>(cl - 1));
    if (gain < 1 || count < 1)
        return false;
    std::memcpy(out.head, hp, hl);
    std::memcpy(out.exp, ep, el - 1);
    out.expS   = std::strtod(out.exp, nullptr);
    out.gain   = gain;
    out.count  = count;
    out.legacy = !fresh;
    return true;
}
}  // namespace

bool parseLeaf(const char *leaf, Leaf &out)
{
    out = Leaf{};
    if (parseLeafInto(leaf, out))
        return true;
    out = Leaf{};
    return false;
}

uint32_t orderKey(const char *name)
{
    if (name == nullptr)
        return 0;
    Leaf l;
    if (parseLeaf(name, l) && !l.legacy)
        return l.head[0] == 'S' || l.head[0] == 's' ? seqHead(l.head, std::strlen(l.head)) : tsUtc(l.head);
    const size_t n  = headLen(name);
    const long tod  = hhmmss(name, n);
    if (tod >= 0)
        return static_cast<uint32_t>((tod + 43200) % 86400) + 1;
    return seqHead(name, n);
}

bool nightOk(const char *s, size_t n)
{
    if (n == 6 && std::strncmp(s, kNoDate, 6) == 0)
        return true;
    return n == 10 && digits(s, 4) && s[4] == '-' && digits(s + 5, 2) && s[7] == '-' && digits(s + 8, 2) &&
           dateOk(num(s, 4), num(s + 5, 2), num(s + 8, 2));
}

uint32_t nightKey(const char *name)
{
    const size_t n = name ? std::strlen(name) : 0;
    if (!nightOk(name, n))
        return 0;
    if (n == 6)
        return 0xFFFFFFFFu;
    return static_cast<uint32_t>(num(name, 4) * 10000 + num(name + 5, 2) * 100 + num(name + 8, 2));
}

bool runDate(const char *night, const char *head, char *out, size_t cap)
{
    if (cap)
        out[0] = '\0';
    if (head && tsOk(head, std::strlen(head)))  // the new form's own time
    {
        const bool ok = fits(std::snprintf(out, cap, "%.8s-%s", head, head + 8), cap);
        if (!ok && cap)
            out[0] = '\0';
        return ok;
    }
    const long tod = head ? hhmmss(head, std::strlen(head)) : -1;
    if (tod < 0 || !night || std::strlen(night) != 10 || !nightOk(night, 10))
        return false;
    const long day = daysFromCivil(num(night, 4), static_cast<unsigned>(num(night + 5, 2)),
                                   static_cast<unsigned>(num(night + 8, 2))) +
                     (tod < 43200 ? 1 : 0);
    long y     = 0;
    unsigned m = 0, d = 0;
    civilFromDays(day, y, m, d);
    const bool ok = fits(std::snprintf(out, cap, "%04ld%02u%02u-%s", y, m, d, head), cap);
    if (!ok && cap)
        out[0] = '\0';
    return ok;
}

bool parseRunDir(const char *path, RunDir &out)
{
    out = RunDir{};
    static const char kTop[] = "OAC/NIGHTS/";
    const size_t dl          = std::strlen(kDarkRunsDir);
    if (path && std::strncmp(path, kDarkRunsDir, dl) == 0 && path[dl] == '/')  // OAC/DARKS/RUNS/<leaf>
    {
        out.group = Group::DarkRuns;
        out.leaf  = path + dl + 1;
        if (files::nameOk(out.leaf, std::strlen(out.leaf)))
            return true;
        out = RunDir{};
        return false;
    }
    if (path == nullptr || std::strncmp(path, kTop, sizeof(kTop) - 1) != 0)
        return false;
    const char *night = path + sizeof(kTop) - 1;
    const char *slash = std::strchr(night, '/');
    if (!slash || !nightOk(night, static_cast<size_t>(slash - night)))
        return false;
    const char *group = slash + 1;
    const char *leaf  = std::strchr(group, '/');
    if (!leaf)
        return false;
    const size_t gl = static_cast<size_t>(leaf - group);
    ++leaf;
    if (gl == 4 && std::strncmp(group, "RAWS", 4) == 0)
        out.group = Group::Sessions;
    else if (gl == 8 && std::strncmp(group, "DARKRUNS", 8) == 0)
        out.group = Group::DarkRuns;
    else
        return false;
    if (!files::nameOk(leaf, std::strlen(leaf)))
        return false;
    std::memcpy(out.night, night, static_cast<size_t>(slash - night));
    out.leaf = leaf;
    return true;
}
}  // namespace iris::nights
