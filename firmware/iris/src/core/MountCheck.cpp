#include "core/MountCheck.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/JsonLite.hpp"
#include "core/MotusFw.hpp"
#include "core/Nights.hpp"

namespace iris
{
namespace
{
constexpr int kFirstBin = 3, kLastBin = 27;  // the load mean's bins (Motus's core/LoadCheck)

const char *const kKinds[]    = {"manual", "align", "lcd"};
const char *const kTensions[] = {"none", "ok", "tight", "loose", "lighter", "backlash", "stall", "belt"};

// The integer that is all of p[0..n), or "none" when it is empty; false when it is anything else or out of range.
bool intField(const char *p, size_t n, int lo, int hi, int none, int &out)
{
    if (n == 0)
    {
        out = none;
        return true;
    }
    char b[12];
    if (n >= sizeof(b))
        return false;
    std::memcpy(b, p, n);
    b[n]      = '\0';
    char *end = nullptr;
    const long v = std::strtol(b, &end, 10);
    if (*end || end == b || b[0] == ' ' || v < lo || v > hi)
        return false;
    out = static_cast<int>(v);
    return true;
}

bool hexOk(const char *p, size_t n)
{
    if (n != static_cast<size_t>(kLoadHex))
        return false;
    for (size_t i = 0; i < n; ++i)
        if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'A' && p[i] <= 'F') || (p[i] >= 'a' && p[i] <= 'f')))
            return false;
    return true;
}

int binOf(const char *bins, int i)  // SG counts, -1 = empty
{
    const char b[3] = {bins[2 * i], bins[2 * i + 1], '\0'};
    const long v    = std::strtol(b, nullptr, 16);
    return v == 0xFF ? -1 : static_cast<int>(v) * 2;
}

float median(float *v, int n)
{
    std::sort(v, v + n);
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

// printf into a bounded buffer; ok() false once something did not fit.
struct Out
{
    char *p;
    size_t cap;
    size_t n  = 0;
    bool good = true;
    template <class... A> void put(const char *fmt, A... a)
    {
        const int k = good ? std::snprintf(p + n, cap - n, fmt, a...) : -1;
        good        = k >= 0 && n + static_cast<size_t>(k) < cap;
        if (good)
            n += static_cast<size_t>(k);
    }
    void tenth(int v10, const char *none)  // 1234 -> 123.4
    {
        if (v10 == kLoadNone)
            put("%s", none);
        else
            put("%s%d.%d", v10 < 0 ? "-" : "", std::abs(v10) / 10, std::abs(v10) % 10);
    }
};
}  // namespace

const char *tensionName(Tension t) { return kTensions[static_cast<int>(t)]; }

bool lxParseXkr(const char *p, size_t n, LoadReply &out)
{
    if (n < 2 || p[n - 1] != '#')
        return false;
    LoadReply r;
    struct Want
    {
        int lo, hi, none;
        int *to;
    };
    const Want want[15] = {{0, 4, -1, &r.state},
                           {0, 65535, -1, &r.seq},
                           {0, 0, 0, nullptr},  // why
                           {0, 5110, kLoadNone, &r.sg[0]},
                           {0, 5110, kLoadNone, &r.sg[1]},
                           {0, 5110, kLoadNone, &r.sg[2]},
                           {0, 5110, kLoadNone, &r.sg[3]},
                           {0, 7, 0, &r.v[0]},
                           {0, 7, 0, &r.v[1]},
                           {0, 3, 0, &r.bal[0]},
                           {0, 3, 0, &r.bal[1]},
                           {-3600, 3600, kLoadNone, &r.pos[0]},
                           {-3600, 3600, kLoadNone, &r.pos[1]},
                           {1, 99999, kLoadNone, &r.fpd[0]},
                           {1, 99999, kLoadNone, &r.fpd[1]}};
    size_t at = 0;
    for (int i = 0; i < 15; ++i)
    {
        size_t e = at;
        while (e < n - 1 && p[e] != ',')
            ++e;
        if ((i < 14) != (p[e] == ','))  // 14 commas, then the '#'
            return false;
        if (i == 2)
        {
            if (e - at > 1 || (e - at == 1 && !(p[at] >= 'a' && p[at] <= 'z')))
                return false;
            r.why = e > at ? p[at] : '\0';
        }
        else if (!intField(p + at, e - at, want[i].lo, want[i].hi, want[i].none, *want[i].to))
            return false;
        at = e + 1;
    }
    if (r.state < 0 || r.seq < 0)  // never empty
        return false;
    out = r;
    return true;
}

bool loadSavable(const LoadReply &r)
{
    for (int v : r.v)
        if (v == 4 || v == 6)  // near stall hides "not at home": Motus ranks it first
            return false;
    return r.state == 3 && (r.v[0] || r.v[1]);
}

bool loadEnded(const LoadReply &r, int seqBefore)
{
    return r.state == 0 || (r.state >= 3 && r.seq != seqBefore);
}

bool lxParseXkp(const char *p, size_t n, LoadLeg &out)
{
    const char *end = p + n;
    const char *a   = static_cast<const char *>(std::memchr(p, ',', n));
    const char *b   = a ? static_cast<const char *>(std::memchr(a + 1, ',', static_cast<size_t>(end - a - 1))) : nullptr;
    LoadLeg l;
    if (!b || end[-1] != '#' || a == p || b == a + 1 || !intField(p, static_cast<size_t>(a - p), 0, 65535, 0, l.n) ||
        !intField(a + 1, static_cast<size_t>(b - a - 1), 0, 256, 0, l.slack) || !hexOk(b + 1, static_cast<size_t>(end - b - 2)))
        return false;
    std::memcpy(l.bins, b + 1, kLoadHex);
    out = l;
    return true;
}

bool loadBaseLoad(const void *blob, size_t n, LoadBase &out)
{
    out = LoadBase{};
    LoadBase b;
    if (n != sizeof(b))
        return false;
    std::memcpy(&b, blob, sizeof(b));
    if (b.magic != kLoadBaseMagic)
        return false;
    for (const char(&h)[kLoadHex + 1] : b.prof)
        if (h[kLoadHex] != '\0' || !hexOk(h, std::strlen(h)))
            return false;
    out = b;
    return true;
}

bool loadRowParse(const char *reply, size_t n, int leg, int &counts)
{
    static const char *const kKeys[4] = {"raloadf", "raloadr", "decloadf", "decloadr"};
    motusfw::Row r;
    if (!motusfw::parseRow(reply, n, r) || r.id != kLoadRowId + leg || r.key != kKeys[leg] || r.value < 0 || r.value > 510)
        return false;
    counts = static_cast<int>(r.value);
    return true;
}

bool loadBaseHolds(const LoadBase &base, const int rows[4])
{
    return base.magic == kLoadBaseMagic && std::equal(rows, rows + 4, base.rows);
}

void loadJudge(LoadRun &run, const LoadBase &base, const int rows[4], const Backlash &now)
{
    run.blMs         = now.ms;
    const bool grown = loadBaseHolds(base, rows) && base.blMs != kLoadNone && now.ms != kLoadNone && base.utc && now.utc >= base.utc &&
                       now.ms * 2 >= base.blMs * 3 && now.ms - base.blMs >= 500;
    for (int i = 0; i < 2; ++i)
    {
        Tension t = Tension::None;
        switch (run.ok ? run.r.v[i] : 0)
        {
            case 1: t = i && grown ? Tension::Backlash : Tension::Ok; break;
            case 2: t = Tension::Tight; break;
            case 3: t = i == 0 ? Tension::Belt : grown ? Tension::Loose : Tension::Lighter; break;
            case 4: t = Tension::Stall; break;
            default: break;  // not measured, not judged
        }
        run.tension[i] = t;
    }
}

void loadBaseTake(LoadBase &base, const LoadRun &run, const int rows[4], uint32_t utc, const Backlash &now)
{
    const bool had = base.magic == kLoadBaseMagic;
    base.magic     = kLoadBaseMagic;
    base.utc       = utc;
    base.blMs      = now.ms;
    for (int l = 0; l < 4; ++l)
    {
        if (run.r.v[l / 2])
            std::memcpy(base.prof[l], run.leg[l].bins, sizeof(base.prof[l]));
        else if (!had || base.rows[l] != rows[l])
            std::memcpy(base.prof[l], LoadLeg{}.bins, sizeof(base.prof[l]));
        base.rows[l] = rows[l];
    }
}

int loadSpots(const LoadLeg &fwd, const LoadLeg &back, int fpd10, float out[kLoadSpots])
{
    if (fpd10 <= 0)
        return 0;
    bool at[kLoadBins] = {};
    for (const LoadLeg *l : {&fwd, &back})
    {
        float v[kLoadBins], d[kLoadBins], mean = 0;
        int n = 0;
        for (int i = kFirstBin; i <= kLastBin; ++i)
            if (const int sg = binOf(l->bins, i); sg >= 0)
            {
                v[n++] = static_cast<float>(sg);
                mean += static_cast<float>(sg);
            }
        if (n < 8)  // too little to call a bin unusual
            continue;
        mean /= static_cast<float>(n);
        const float med = median(v, n);
        for (int i = 0; i < n; ++i)
            d[i] = std::fabs(v[i] - med);
        const float under = std::max(3 * median(d, n), 0.1f * mean);
        for (int i = kFirstBin; i <= kLastBin; ++i)
            if (const int sg = binOf(l->bins, i); sg >= 0 && med - static_cast<float>(sg) > under)
                at[l == &fwd ? i : kLoadBins - 1 - i] = true;
    }
    int n = 0;
    for (int i = 0; i < kLoadBins && n < kLoadSpots; ++i)
        if (at[i])
        {
            const int from = i;
            while (i + 1 < kLoadBins && at[i + 1])
                ++i;
            out[n++] = static_cast<float>(from + i + 1) * 4 * 10 / static_cast<float>(fpd10);  // the middle: 8 steps a bin
        }
    return n;
}

size_t loadLine(const LoadRun &run, char *out, size_t cap)
{
    Out o{out, cap};
    char utc[24] = "";
    if (!nights::compactOf(run.utc, utc, sizeof(utc)))
        std::strcpy(utc, "-");
    const LoadReply &r = run.r;
    o.put("load: utc=%s kind=%s ok=%d why=%s sg=", utc, kKinds[static_cast<int>(run.kind)], run.ok ? 1 : 0, run.why[0] ? run.why : "-");
    for (int l = 0; l < 4; ++l)
    {
        o.put("%s", l ? "," : "");
        o.tenth(r.sg[l], "-");
    }
    o.put(" v=%d,%d bal=%d,%d pos=", r.v[0], r.v[1], r.bal[0], r.bal[1]);
    o.tenth(r.pos[0], "-");
    o.put("%s", ",");
    o.tenth(r.pos[1], "-");
    o.put("%s", " fpd=");
    o.tenth(r.fpd[0], "-");
    o.put("%s", ",");
    o.tenth(r.fpd[1], "-");
    o.put(" n=%d,%d,%d,%d slack=%d,%d,%d,%d tens=%s,%s bl=", run.leg[0].n, run.leg[1].n, run.leg[2].n, run.leg[3].n, run.leg[0].slack,
          run.leg[1].slack, run.leg[2].slack, run.leg[3].slack, tensionName(run.tension[0]), tensionName(run.tension[1]));
    if (run.blMs == kLoadNone)
        o.put("%s", "-");
    else
        o.put("%ld", static_cast<long>(run.blMs));
    o.put("%s", " temp=");
    o.tenth(run.temp10, "-");
    o.put(" prof=%s,%s,%s,%s\n", run.leg[0].bins, run.leg[1].bins, run.leg[2].bins, run.leg[3].bins);
    return o.good ? o.n : 0;
}

namespace
{
// Item k of " <key>=a,b,c" in a log line; false when it is not there or longer than cap.
bool item(const char *line, const char *key, int k, char *out, size_t cap)
{
    char pat[12];
    std::snprintf(pat, sizeof(pat), " %s=", key);
    const char *p = std::strstr(line, pat);
    if (!p)
        return false;
    p += std::strlen(pat);
    for (; k > 0; --k)
    {
        p += std::strcspn(p, ", \r\n");
        if (*p++ != ',')
            return false;
    }
    const size_t n = std::strcspn(p, ", \r\n");
    if (n == 0 || n >= cap)
        return false;
    std::memcpy(out, p, n);
    out[n] = '\0';
    return true;
}
// "-" none, else a number (with one decimal: x10) in lo..hi.
bool number(const char *line, const char *key, int k, bool tenth, int lo, int hi, int &out)
{
    char b[12];
    if (!item(line, key, k, b, sizeof(b)))
        return false;
    out = kLoadNone;
    if (std::strcmp(b, "-") == 0)
        return true;
    char *end      = nullptr;
    const double v = std::strtod(b, &end) * (tenth ? 10 : 1);
    if (*end || !(v >= lo && v <= hi))  // NaN too
        return false;
    out = static_cast<int>(std::lround(v));
    return true;
}
template <size_t N> bool word(const char *line, const char *key, int k, const char *const (&names)[N], int &out)
{
    char b[12];
    if (!item(line, key, k, b, sizeof(b)))
        return false;
    for (out = 0; out < static_cast<int>(N); ++out)
        if (std::strcmp(b, names[out]) == 0)
            return true;
    return false;
}
}  // namespace

bool loadLineParse(const char *line, LoadRun &out)
{
    if (std::strncmp(line, "load: ", 6) != 0)
        return false;
    LoadRun u;
    LoadReply &r = u.r;
    char utc[24];
    int kind = 0, ok = 0, bl = 0;
    if (!item(line, "utc", 0, utc, sizeof(utc)) || !word(line, "kind", 0, kKinds, kind) || !number(line, "ok", 0, false, 0, 1, ok) ||
        !item(line, "why", 0, u.why, sizeof(u.why)) || !number(line, "bl", 0, false, 0, 100000, bl) ||
        !number(line, "temp", 0, true, -1000, 1000, u.temp10))
        return false;
    if (std::strcmp(u.why, "-") == 0)
        u.why[0] = '\0';
    for (const char *c = u.why; *c; ++c)
        if (*c < 'a' || *c > 'z')  // it goes into the JSON as it is
            return false;
    for (int i = 0; i < 2; ++i)
    {
        int t = 0;
        if (!number(line, "v", i, false, 0, 7, r.v[i]) || !number(line, "bal", i, false, 0, 3, r.bal[i]) ||
            !number(line, "pos", i, true, -3600, 3600, r.pos[i]) || !number(line, "fpd", i, true, 1, 99999, r.fpd[i]) ||
            !word(line, "tens", i, kTensions, t) || r.v[i] == kLoadNone || r.bal[i] == kLoadNone)
            return false;
        u.tension[i] = static_cast<Tension>(t);
    }
    for (int l = 0; l < 4; ++l)
        if (!number(line, "sg", l, true, 0, 5110, r.sg[l]) || !number(line, "n", l, false, 0, 65535, u.leg[l].n) ||
            !number(line, "slack", l, false, 0, 256, u.leg[l].slack) || u.leg[l].n == kLoadNone || u.leg[l].slack == kLoadNone ||
            !item(line, "prof", l, u.leg[l].bins, sizeof(u.leg[l].bins)) || !hexOk(u.leg[l].bins, std::strlen(u.leg[l].bins)))
            return false;
    u.utc   = nights::utcOfCompact(utc);
    u.kind  = static_cast<LoadKind>(kind);
    u.ok    = ok == 1;
    u.blMs  = bl;
    r.state = u.ok ? 3 : 4;
    out     = u;
    return true;
}

LoadPost loadPostParse(const char *body, size_t n, int &mask, bool &on, char *time, size_t timeCap)
{
    long start = 0;
    bool hasStart = false, base = false, hasBase = false, hasAuto = false, hasTime = false;
    time[0] = '\0';
    if (!jsonFlatInt(body, n, "start", start, hasStart) || !jsonFlatBool(body, n, "base", base, hasBase) ||
        !jsonFlatBool(body, n, "auto", on, hasAuto) || !jsonFlatString(body, n, "time", time, timeCap, hasTime) ||
        hasStart + hasBase + hasAuto != 1 || (hasStart && (start < 1 || start > 3)) || (hasBase && !base))
        return LoadPost::Bad;
    if (!hasTime || !nights::phoneUtc(time))  // a phone clock never set: as none
        time[0] = '\0';
    mask = static_cast<int>(start);
    return hasStart ? LoadPost::Start : hasBase ? LoadPost::Base : LoadPost::Auto;
}

const char *loadWhy(const char *token)
{
    for (const char *t : {"moved", "lcd", "busy", "nomount", "stopped", "lost"})
        if (std::strcmp(token, t) == 0)
            return t;
    return "refused";
}

const char *loadRefusal(bool busy, bool xu, int state, bool lcd)
{
    if (busy)
        return "busy";
    if (!xu)
        return "refused";
    if (lcd || (state >= 2 && state <= 5))
        return "moving";
    return state == 0 || state == 1 ? nullptr : "refused";
}

namespace
{
void runJson(Out &o, const LoadRun &run, bool prof)
{
    const LoadReply &r = run.r;
    o.put("{\"utc\":%lu,\"kind\":\"%s\",\"ok\":%s,\"why\":\"%s\",\"sg\":[", static_cast<unsigned long>(run.utc),
          kKinds[static_cast<int>(run.kind)], run.ok ? "true" : "false", run.why);
    for (int l = 0; l < 4; ++l)
    {
        o.put("%s", l ? "," : "");
        o.tenth(r.sg[l], "null");
    }
    o.put("],\"v\":[%d,%d],\"bal\":[%d,%d],\"pos\":", r.v[0], r.v[1], r.bal[0], r.bal[1]);
    if (r.pos[0] == kLoadNone && r.pos[1] == kLoadNone)
        o.put("%s", "null");
    else
    {
        o.put("%s", "[");
        o.tenth(r.pos[0], "null");
        o.put("%s", ",");
        o.tenth(r.pos[1], "null");
        o.put("%s", "]");
    }
    o.put("%s", ",\"fpd\":[");
    o.tenth(r.fpd[0], "null");
    o.put("%s", ",");
    o.tenth(r.fpd[1], "null");
    o.put("],\"tension\":[\"%s\",\"%s\"],\"spots\":[", tensionName(run.tension[0]), tensionName(run.tension[1]));
    for (int a = 0; a < 2; ++a)
    {
        float s[kLoadSpots];
        const int n = loadSpots(run.leg[2 * a], run.leg[2 * a + 1], r.fpd[a], s);
        o.put("%s", a ? ",[" : "[");
        for (int i = 0; i < n; ++i)
            o.put("%s%.1f", i ? "," : "", static_cast<double>(s[i]));
        o.put("%s", "]");
    }
    o.put("%s", "],\"slack\":[");
    for (int l = 0; l < 4; ++l)
        if (run.leg[l].n)
            o.put("%s%d", l ? "," : "", run.leg[l].slack);
        else
            o.put("%s", l ? ",null" : "null");
    o.put("%s", "],\"blMs\":");
    if (run.blMs == kLoadNone)
        o.put("%s", "null");
    else
        o.put("%ld", static_cast<long>(run.blMs));
    o.put("%s", ",\"tempC\":");
    o.tenth(run.temp10, "null");
    if (prof)
        o.put(",\"prof\":[\"%s\",\"%s\",\"%s\",\"%s\"]", run.leg[0].bins, run.leg[1].bins, run.leg[2].bins, run.leg[3].bins);
    o.put("%s", "}");
}
}  // namespace

bool loadJson(const LoadView &v, bool withRuns, char *out, size_t cap)
{
    Out o{out, cap};
    o.put("{\"motus\":%s,\"state\":\"%s\",\"axis\":\"%s\",\"auto\":%s,\"last\":", v.motus < 0 ? "null" : v.motus ? "true" : "false", v.run ? "run" : "idle",
          v.run ? v.axis : "", v.autoOn ? "true" : "false");
    if (v.last)
        runJson(o, *v.last, true);
    else
        o.put("%s", "null");
    o.put("%s", ",\"base\":");
    if (std::any_of(v.rows, v.rows + 4, [](int r) { return r != 0; }))
    {
        const LoadBase *b = v.base && loadBaseHolds(*v.base, v.rows) ? v.base : nullptr;
        o.put("%s", "{\"utc\":");
        if (b)
            o.put("%lu", static_cast<unsigned long>(b->utc));
        else
            o.put("%s", "null");
        o.put("%s", ",\"sg\":[");
        for (int l = 0; l < 4; ++l)
            if (v.rows[l])
                o.put("%s%d", l ? "," : "", v.rows[l]);
            else
                o.put("%s", l ? ",null" : "null");
        o.put("%s", "],\"blMs\":");
        if (b && b->blMs != kLoadNone)
            o.put("%ld", static_cast<long>(b->blMs));
        else
            o.put("%s", "null");
        if (b)
            o.put(",\"prof\":[\"%s\",\"%s\",\"%s\",\"%s\"]}", b->prof[0], b->prof[1], b->prof[2], b->prof[3]);
        else
            o.put("%s", ",\"prof\":null}");
    }
    else
        o.put("%s", "null");
    if (v.baseErr)
        o.put("%s", ",\"baseErr\":\"refused\"");
    if (withRuns)
    {
        o.put("%s", ",\"runs\":[");
        for (int i = 0; i < v.nRuns; ++i)
        {
            o.put("%s", i ? "," : "");
            runJson(o, *v.runs[i], false);
        }
        o.put("%s", "]");
    }
    o.put("%s", "}");
    return o.good;
}
}  // namespace iris
