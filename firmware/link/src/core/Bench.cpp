#include "core/Bench.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Frame.hpp"
#include "core/JsonLite.hpp"
#include "core/Session.hpp"

namespace bridge
{
namespace
{
constexpr BenchPair kShort[] = {{10, 2}};
constexpr BenchPair kLong[]  = {{10, 2}, {10, 4}, {20, 2}, {20, 4}, {25, 2}, {25, 4}};
static_assert(sizeof(kLong) / sizeof(kLong[0]) == kBenchPairsMax, "kBenchPairsMax is the long test's");

const char *const kTestNames[] = {"short", "long"};
const char *const kEndNames[]  = {"run", "ok", "tracking", "cancel", "error", "retried"};

template <size_t N>
int nameIndex(const char *const (&names)[N], const char *s)
{
    for (size_t i = 0; i < N; ++i)
        if (!std::strcmp(names[i], s))
            return static_cast<int>(i);
    return -1;
}
}  // namespace

const char *benchTestName(BenchTest t) { return kTestNames[static_cast<unsigned>(t) & 1]; }
const char *benchEndName(BenchEnd e) { return kEndNames[static_cast<unsigned>(e) % 6]; }

int benchPairs(BenchTest t, const BenchPair *&p)
{
    p = t == BenchTest::Long ? kLong : kShort;
    return t == BenchTest::Long ? kBenchPairsMax : 1;
}

uint8_t benchLoc(uint8_t runLoc, uint8_t global)
{
    if (runLoc == kLocUnset)
        return global;
    if (runLoc > kLocExact || global > kLocExact || runLoc == kLocOff || global == kLocOff)
        return kLocOff;
    if (runLoc == global || global == kLocExact)
        return runLoc;
    if (runLoc == kLocExact)
        return global;
    return kLocOff;  // fuzzy and lat: neither lets out less than the other
}

bool benchLocOf(const char *name, uint8_t &loc)
{
    for (uint8_t m = kLocOff; m <= kLocExact; ++m)
        if (!std::strcmp(name, opticsLocName(m)))
        {
            loc = m;
            return true;
        }
    return false;
}

double benchAlt(bool bench, uint8_t effLoc, double altDeg)
{
    return bench && effLoc == kLocOff ? NAN : altDeg;
}

size_t benchLine(const BenchInfo &b, char *out, size_t cap)
{
    const unsigned t = static_cast<unsigned>(b.test), e = static_cast<unsigned>(b.end);
    if (t > 1 || e > 5 || b.tryN < 1 || b.tryN > 2 || b.n < 1 || b.n > kBenchPairsMax || b.pair < 1 || b.pair > b.n ||
        b.loc > kLocExact)
        return 0;
    char meth[24] = "";
    if (b.ver)
        std::snprintf(meth, sizeof(meth), " meth=oafe-bench %u", b.ver);
    const int n = std::snprintf(out, cap, "bench: test=%s try=%u pair=%u/%u loc=%s field=%s campos=%s end=%s%s\n",
                                kTestNames[t], b.tryN, b.pair, b.n, opticsLocName(b.loc), kBenchField,
                                b.finder ? "finder" : "eyepiece", kEndNames[e], meth);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

namespace
{
// One line (up to its "\n", "\r\n" or the end) that starts with "bench: ".
bool parseOne(const char *text, BenchInfo &out)
{
    char line[160];  // the line alone: sscanf's spaces would match a newline
    const size_t len = std::strcspn(text, "\n");
    if (len >= sizeof(line))
        return false;
    std::memcpy(line, text, len);
    line[len] = '\0';
    char test[8], loc[8], field[8], campos[12], end[12];
    unsigned tryN = 0, pair = 0, n = 0;
    int used = 0;
    if (std::sscanf(line, "bench: test=%7[a-z] try=%u pair=%u/%u loc=%7[a-z] field=%7[A-Z0-9] campos=%11[a-z] end=%11[a-z]%n",
                    test, &tryN, &pair, &n, loc, field, campos, end, &used) != 8 ||
        used == 0)
        return false;
    const char *rest = line + used;
    unsigned ver     = 0;
    if (!std::strncmp(rest, " meth=", 6))  // ours, or the line is refused (a later key may follow it)
    {
        int vused = 0;
        if (std::sscanf(rest, " meth=oafe-bench %u%n", &ver, &vused) != 1 || vused == 0 || ver < 1 || ver > 255)
            return false;
        rest += vused;
    }
    if (std::strcmp(rest, "\r") != 0 && *rest != '\0' && *rest != ' ')  // a later key may follow (versioning)
        return false;
    BenchInfo b;
    const int t = nameIndex(kTestNames, test), e = nameIndex(kEndNames, end);
    const bool finder = !std::strcmp(campos, "finder");
    if (t < 0 || e < 0 || !benchLocOf(loc, b.loc) || std::strcmp(field, kBenchField) ||
        (!finder && std::strcmp(campos, "eyepiece")) || tryN < 1 || tryN > 2 || n < 1 || n > kBenchPairsMax ||
        pair < 1 || pair > n)
        return false;
    b.test   = static_cast<BenchTest>(t);
    b.end    = static_cast<BenchEnd>(e);
    b.tryN   = static_cast<uint8_t>(tryN);
    b.pair   = static_cast<uint8_t>(pair);
    b.n      = static_cast<uint8_t>(n);
    b.finder = finder;
    b.ver    = static_cast<uint8_t>(ver);
    out      = b;
    return true;
}
}  // namespace

const char *benchVerText(uint8_t ver, char *buf, size_t cap)
{
    const int n = ver ? std::snprintf(buf, cap, "oafe-bench %u", ver) : -1;
    return n > 0 && static_cast<size_t>(n) < cap ? buf : nullptr;
}

bool parseBenchLine(const char *text, BenchInfo &out)
{
    bool found = false;
    for (const char *p = text; p && *p; p = std::strchr(p, '\n'), p = p ? p + 1 : nullptr)
        if (!std::strncmp(p, "bench: ", 7) && parseOne(p, out))
            found = true;
    return found;
}
}  // namespace bridge

// ---- The batch (t03) ----
namespace bridge
{
bool benchPointed(const LastFix &f)
{
    if (!f.have || f.moved || f.ageMs > kBenchFixMaxMs)
        return false;
    if (f.centreEnd && std::strcmp(f.centreEnd, "done") != 0 && std::strcmp(f.centreEnd, "rounds") != 0 &&
        std::strcmp(f.centreEnd, "diverging") != 0)
        return false;  // a Centre still running ("run") or one that ended any other way
    double off = NAN, pa = 0;
    centreOffset(f.centre, RaDec{kBenchRa, kBenchDec}, off, pa);
    return off <= kBenchFixMaxArcmin;  // NaN: false
}

bool benchTargetMoved(const LastFix &f, bool knownNow, RaDec now)
{
    if (!f.tgtKnown || !knownNow)
        return false;
    double off = NAN, pa = 0;
    centreOffset(f.tgt, now, off, pa);
    return !(off <= 1.0 / 60);  // NaN: moved
}

BenchEnd benchRunEnd(bool trackingLost, bool cancelled, bool done)
{
    return trackingLost ? BenchEnd::Tracking : cancelled ? BenchEnd::Cancel : done ? BenchEnd::Ok : BenchEnd::Error;
}

bool benchRepeat(BenchTest t, uint8_t tryN, BenchEnd end, const char *skyErr)
{
    return t == BenchTest::Short && tryN == 1 && end == BenchEnd::Ok && skyErr && !std::strcmp(skyErr, "fewstars");
}

namespace
{
struct MeasKey
{
    const char *key;
    double lo, hi;
};
// The ranges: generous bounds of what measure.js can give (left to the builder by the design).
constexpr MeasKey kMeas[kBenchMeasN] = {{"stars", 0, 1e6},  {"fwhm", 0, 3600}, {"fwhmpx", 0, 1000},
                                        {"bg", -1e6, 1e6}, {"noise", 0, 1e6}, {"snr", 0, 1e7},
                                        {"lim", 0, 1e9},   {"limmag", -10, 40}, {"sqm", 0, 40},
                                        {"limz", -10, 50}, {"sqmz", 0, 50},     {"am", 0.9, 40}};

struct Cur
{
    const char *p, *e;
    void ws()
    {
        while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
            ++p;
    }
    bool lit(char c)
    {
        ws();
        if (p < e && *p == c)
        {
            ++p;
            return true;
        }
        return false;
    }
    // A string with no escape and no control byte (no key or value here needs one).
    bool str(char *out, size_t cap)
    {
        if (!lit('"'))
            return false;
        size_t len = 0;
        for (; p < e && *p != '"'; ++p)
        {
            const auto ch = static_cast<unsigned char>(*p);
            if (ch < 0x20 || ch == '\\' || len + 1 >= cap)
                return false;
            out[len++] = static_cast<char>(ch);
        }
        if (p >= e)
            return false;
        ++p;
        out[len] = '\0';
        return true;
    }
    // The token's characters so far in t (bounded: a longer token is refused, never written past t).
    char t[40];
    size_t k = 0;
    bool take()
    {
        if (k + 1 >= sizeof(t))
            return false;
        t[k++] = *p++;
        return true;
    }
    bool digits()
    {
        const size_t k0 = k;
        while (p < e && *p >= '0' && *p <= '9')
            if (!take())
                return false;
        return k > k0;
    }
    // null (NaN), or a JSON number by its grammar (never strtod's nan, inf or hex), finite.
    bool num(double &v)
    {
        ws();
        if (e - p >= 4 && !std::memcmp(p, "null", 4))
        {
            p += 4;
            v = NAN;
            return true;
        }
        k = 0;
        if (p < e && *p == '-' && !take())
            return false;
        if (p < e && *p == '0')
        {
            if (!take())
                return false;
        }
        else if (!digits())
            return false;
        if (p < e && *p == '.' && (!take() || !digits()))
            return false;
        if (p < e && (*p == 'e' || *p == 'E'))
        {
            if (!take() || (p < e && (*p == '+' || *p == '-') && !take()) || !digits())
                return false;
        }
        t[k] = '\0';
        v    = std::strtod(t, nullptr);
        return std::isfinite(v);
    }
    // {"key":<value>,...}: f(key) reads each value; false ends it.
    template <class F>
    bool members(F f)
    {
        if (!lit('{'))
            return false;
        do
        {
            char key[12];
            if (!str(key, sizeof(key)) || !lit(':') || !f(key))
                return false;
        } while (lit(','));
        return lit('}');
    }
};

// A run folder name the result may name: our own characters only (one path part), a new-form leaf whose target is BENCH-.
bool benchIdOk(const char *id)
{
    for (const char *c = id; *c; ++c)
        if (!((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' ||
              *c == '_' || *c == '.'))
            return false;
    nights::Leaf lf{};
    return nights::parseLeaf(id, lf) && !lf.legacy && !std::strncmp(lf.target, "BENCH-", 6);
}

bool parseResult(const char *body, size_t n, BenchReq &r)
{
    Cur c{body, body + n, {}, 0};
    bool inner = false;
    const bool ok = c.members([&](const char *key) {
        if (inner || std::strcmp(key, "result") != 0)
            return false;
        inner         = true;
        unsigned seen = 0;
        const bool in = c.members([&](const char *k) {
            const unsigned bit = !std::strcmp(k, "night") ? 1u : !std::strcmp(k, "id") ? 2u : !std::strcmp(k, "meas") ? 4u : 0u;
            if (!bit || (seen & bit))
                return false;
            seen |= bit;
            if (bit == 1)
                return c.str(r.night, sizeof(r.night));
            if (bit == 2)
                return c.str(r.id, sizeof(r.id));
            unsigned got = 0;
            return c.members([&](const char *m) {
                       for (int i = 0; i < kBenchMeasN; ++i)
                           if (!std::strcmp(m, kMeas[i].key))
                           {
                               double v = 0;
                               if ((got & (1u << i)) || !c.num(v))
                                   return false;
                               got |= 1u << i;
                               r.meas[i] = v;
                               return std::isnan(v) || (v >= kMeas[i].lo && v <= kMeas[i].hi &&
                                                        (i != kMeasStars || v == std::floor(v)));
                           }
                       return false;
                   }) &&
                   got == (1u << kBenchMeasN) - 1;
        });
        return in && seen == 7;
    });
    c.ws();
    return ok && inner && c.p == c.e && nights::nightOk(r.night, std::strlen(r.night)) && benchIdOk(r.id);
}
}  // namespace

BenchPost benchPostVerdict(const char *body, size_t n, BenchReq &req)
{
    BenchReq r{};
    char test[8] = "", loc[8] = "";
    bool hasTest = false, hasLoc = false, hasTime = false, hasTz = false;
    long tz = 0;
    if (jsonFlatString(body, n, "test", test, sizeof(test), hasTest))  // a flat body: the start
    {
        if (!hasTest || !jsonFlatString(body, n, "loc", loc, sizeof(loc), hasLoc) || !hasLoc ||
            !jsonFlatString(body, n, "time", r.time, sizeof(r.time), hasTime) || (hasTime && nights::phoneUtc(r.time) == 0) ||
            !jsonFlatInt(body, n, "tz", tz, hasTz) || (hasTz && (tz < -kSessionTzMax || tz > kSessionTzMax)) ||
            !benchLocOf(loc, r.loc))
            return BenchPost::BadRequest;
        const int t = nameIndex(kTestNames, test);
        if (t < 0)
            return BenchPost::BadRequest;
        r.test  = static_cast<BenchTest>(t);
        r.tzMin = hasTz ? static_cast<int>(tz) : kSessionTzNone;
        req     = r;
        return BenchPost::Start;
    }
    if (!parseResult(body, n, r))
        return BenchPost::BadRequest;
    req = r;
    return BenchPost::Result;
}

size_t benchResultLine(const double *meas, char *out, size_t cap)
{
    size_t k = 0;
    auto put = [&](const char *fmt, const char *key, double v) {
        if (k >= cap)
            return;
        const int w = std::isnan(v) ? std::snprintf(out + k, cap - k, "%s%s=-", fmt, key)
                                    : std::snprintf(out + k, cap - k, "%s%s=%.6g", fmt, key, v);
        k = w < 0 ? cap : k + static_cast<size_t>(w);
    };
    for (int i = 0; i < kBenchMeasN; ++i)
        put(i ? " " : "bench result: ", kMeas[i].key, meas[i]);
    if (k < cap)
    {
        const int w = std::snprintf(out + k, cap - k, " meas=oafe-measure 1\n");
        k           = w < 0 ? cap : k + static_cast<size_t>(w);
    }
    return k < cap ? k : 0;
}

bool benchStatusJson(const BenchStatus &s, char *out, size_t cap)
{
    size_t k = 0;
    auto put = [&](const char *fmt, auto... a) {
        if (k >= cap)
            return;
        const int w = std::snprintf(out + k, cap - k, fmt, a...);
        k           = w < 0 ? cap : k + static_cast<size_t>(w);
    };
    put("{\"state\":\"%s\",\"test\":\"%s\",\"try\":%u,\"pair\":%u,\"n\":%u,\"sessions\":[", s.state,
        benchTestName(s.test), s.tryN, s.pair, s.n);
    for (int i = 0; i < s.nSessions; ++i)
        put("%s\"%s\"", i ? "," : "", s.sessions[i]);  // our own leaf names: nothing to escape
    put("],\"end\":\"%s\"", benchEndName(s.end));
    if (s.err)
        put(",\"err\":\"%s\"", s.err);
    if (s.missing && s.missing[0])
        put(",\"missing\":\"%s\"", s.missing);
    put("%s", "}");
    return k < cap;
}
}  // namespace bridge
