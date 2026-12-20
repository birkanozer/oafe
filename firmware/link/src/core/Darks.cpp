#include "core/Darks.hpp"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/JsonLite.hpp"
#include "core/Nights.hpp"

namespace bridge
{
namespace
{
// Bench estimates (hw/Session logs: "frame N saved in .. ms", "stack done .. in .. s"); calibrate with a real run.
constexpr double kInitS  = 5;   // RAW init and setup
// A frame takes max(exposure, its save + calibration): ~3 s with no master, as a dark run's frames (m01 bench: 2.9 s at
// 0.2 s, calibration 1.2 s; a light session with a master takes ~4.7 s, app/ses.js).
constexpr double kFrameMinS = 3;
constexpr double kBiasS  = 8;    // 2 dropped + 10 bias frames at the 0.56 s minimum frame period, plus their statistics
constexpr double kStackS = 30;   // a dark stack's fixed part: no stack rule (bench t11: 10 darks 80 s; a light stack ~50 s)
constexpr double kStackFrameS = 5;  // per frame: its read, calibration and combine

const char kDefaultText[] = "10x2,10x4,20x2,20x4,25x2,25x4";

bool expOk(double exp)
{
    return exp >= kSessionExpMin - 1e-9 && exp <= kSessionExpMax + 1e-9;
}

bool pairOk(const DarkPair &p)
{
    char name[40];
    return expOk(p.exp) && p.gain >= 1 && p.gain <= kSessionGainMax && darkNameFor(p.exp, p.gain, name, sizeof(name));
}

// One token <exp>x<gain> without its spaces; [b, e) is trimmed by the caller. `over`: a well-formed pair above
// kSessionGainMax or exposure above kSessionExpMax (returned true, not a pair: the caller refuses or drops it).
bool pairFrom(const char *b, const char *e, DarkPair &out, bool &over)
{
    char buf[24];
    size_t n = 0;
    for (const char *p = b; p < e; ++p)
        if (*p != ' ' && *p != '\t' && *p != '\r')
        {
            if (n + 1 >= sizeof(buf))
                return false;
            buf[n++] = *p;
        }
    buf[n] = '\0';
    const char *x = std::strpbrk(buf, "xX");
    if (!x || x == buf || !x[1])
        return false;
    long milli = 0;
    int whole = 0, frac = -1;
    for (const char *p = buf; p < x; ++p)
    {
        if (*p == '.')
        {
            if (frac >= 0 || p == buf)
                return false;
            frac = 0;
        }
        else if (*p >= '0' && *p <= '9')
        {
            if (frac >= 0)
            {
                if (++frac > 3)
                    return false;
                milli = milli * 10 + (*p - '0');
            }
            else if (++whole > 3)
                return false;
            else
                milli = milli * 10 + (*p - '0');
        }
        else
            return false;
    }
    if (frac == 0)
        return false;  // "10." is not a number here
    for (int i = frac < 0 ? 0 : frac; i < 3; ++i)
        milli *= 10;
    long gain = 0;
    int gd    = 0;
    for (const char *p = x + 1; *p; ++p)
    {
        if (*p < '0' || *p > '9' || ++gd > 2)
            return false;
        gain = gain * 10 + (*p - '0');
    }
    out  = DarkPair{milli / 1000.0, static_cast<int>(gain)};
    over = out.gain > kSessionGainMax || out.exp > kSessionExpMax + 1e-9;
    return over ? out.exp >= kSessionExpMin - 1e-9 && out.gain >= 1 : pairOk(out);
}
}  // namespace

void darkPlanDefault(DarkPlan &p)
{
    p        = DarkPlan{};
    p.frames = kDarkFramesDefault;
    darkPairsParse(kDefaultText, p);
}

bool darkPairsParse(const char *text, DarkPlan &plan, bool dropOver)
{
    bool blank = true;
    for (const char *p = text; *p; ++p)
        blank = blank && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n');
    if (blank)
        text = kDefaultText;
    DarkPlan q{};
    const char *b = text;
    for (;;)
    {
        const char *e = b;
        while (*e && *e != ',' && *e != ';' && *e != '\n')
            ++e;
        DarkPair pr{};
        bool over = false;
        if (!pairFrom(b, e, pr, over) || (over && !dropOver))
            return false;
        char name[40] = "", other[40];
        darkNameFor(pr.exp, pr.gain, name, sizeof(name));
        bool dup = over;  // a stored pair from before the x8 or 26 s cap is dropped
        for (int i = 0; i < q.n && !dup; ++i)
            dup = darkNameFor(q.pair[i].exp, q.pair[i].gain, other, sizeof(other)) && std::strcmp(name, other) == 0;
        if (!dup)
        {
            if (q.n >= kDarkPairsMax)
                return false;
            q.pair[q.n++] = pr;
        }
        if (!*e)
            break;
        b = e + 1;
    }
    if (q.n == 0)
        return false;
    std::memcpy(plan.pair, q.pair, sizeof(plan.pair));
    plan.n = q.n;
    return true;
}

bool darkPairsText(const DarkPlan &plan, char *out, size_t cap)
{
    size_t n = 0;
    for (int i = 0; i < plan.n; ++i)
    {
        char exp[16];
        if (!sessionExpText(plan.pair[i].exp, exp, sizeof(exp)))
            return false;
        const int w = std::snprintf(out + n, cap - n, "%s%sx%d", i ? "," : "", exp, plan.pair[i].gain);
        if (w < 0 || n + static_cast<size_t>(w) >= cap)
            return false;
        n += static_cast<size_t>(w);
    }
    if (n == 0 && cap)
        out[0] = '\0';
    return cap > 0;
}

bool darkNameFor(double exp, int gain, char *out, size_t cap, const char *key)
{
    return exp > 0 && darkName(sessionTiming(exp).exposure, gain, key, out, cap);
}

int darkTodo(const DarkPlan &plan, const char *key, bool (*have)(void *, const char *), void *ctx, uint8_t *idx)
{
    int n = 0;
    for (int i = 0; i < plan.n; ++i)
    {
        char name[40];
        if (!darkNameFor(plan.pair[i].exp, plan.pair[i].gain, name, sizeof(name), key) || !have(ctx, name))
            idx[n++] = static_cast<uint8_t>(i);
    }
    return n;
}

bool masterReplaces(int oldCount, int newCount)
{
    return newCount >= oldCount;
}

bool masterSwapOk(const MasterSeen &m, bool noBias, int newCount)
{
    if (noBias)
        return false;
    if (m.statErr == ENOENT)
        return !m.partWaits;
    return !m.unreadable && masterReplaces(m.count, newCount);
}

bool restackMakesMaster(const char *leaf, int found, double bias, bool masterThere, uint32_t masterUtc)
{
    nights::Leaf l;
    if (!(bias >= 0 && leaf && nights::parseLeaf(leaf, l) && l.count >= 1 && found >= l.count))
        return false;
    if (!masterThere)
        return true;
    char c[17];  // the head "20261206023000" (a new-form name's full UTC start) as "20261206T023000Z"
    const bool timed = std::strlen(l.head) == 14 &&
                       std::snprintf(c, sizeof(c), "%.8sT%.6sZ", l.head, l.head + 8) == 16;
    const uint32_t run = timed ? nights::utcOfCompact(c) : 0;
    return run && masterUtc && run > masterUtc;
}

bool masterHave(int statErr, long size, bool current)
{
    if (statErr != 0)
        return statErr != ENOENT;
    return size > 0 && current;
}

uint32_t darkPairSeconds(double exp, int frames)
{
    const double frame = sessionTiming(exp).frame;
    int settle         = static_cast<int>(std::ceil(cfg::kSessionSettleMs / 1000.0 / frame));
    if (settle < 2)
        settle = 2;  // the two frames that may predate the setup
    const double s = kInitS + kBiasS + settle * frame + frames * std::fmax(frame, kFrameMinS) + kStackS + frames * kStackFrameS;
    return static_cast<uint32_t>(std::ceil(s));
}

uint32_t darkRunSeconds(const DarkPlan &plan, const uint8_t *idx, int n)
{
    uint32_t s = 0;
    for (int i = 0; i < n; ++i)
        s += darkPairSeconds(plan.pair[idx[i]].exp, plan.frames);
    return s;
}

SessionStart darkStart(const DarkPair &p, int frames)
{
    SessionStart s{};
    s.exp   = p.exp;
    s.count = frames;
    s.gain  = p.gain;
    s.dark  = true;
    std::snprintf(s.target, sizeof(s.target), "DARK");
    return s;
}

DarksPost darksPostVerdict(const char *body, size_t n, DarksReq &req)
{
    DarksReq r{};
    bool start = false, check = false, stop = false;
    bool hasStart = false, hasCheck = false, hasStop = false, hasExp = false, hasGain = false, hasPairs = false,
         hasFrames = false;
    double exp = 0;
    long gain = 0, frames = 0;
    if (!jsonFlatBool(body, n, "start", start, hasStart) || !jsonFlatBool(body, n, "check", check, hasCheck) ||
        !jsonFlatBool(body, n, "stop", stop, hasStop) || !jsonFlatDecimal(body, n, "exp", exp, hasExp) ||
        !jsonFlatInt(body, n, "gain", gain, hasGain) ||
        !jsonFlatString(body, n, "pairs", r.pairs, sizeof(r.pairs), hasPairs) ||
        !jsonFlatInt(body, n, "frames", frames, hasFrames))
        return DarksPost::BadRequest;
    bool hasTime = false;
    if (!jsonFlatString(body, n, "time", r.time, sizeof(r.time), hasTime) || (hasTime && (!hasStart || nights::phoneUtc(r.time) == 0)))
        return DarksPost::BadRequest;
    char bench[8] = "";
    long notText   = 0;
    bool other     = false;  // "bench" there but not a string (jsonFlatInt: false or found for any other value)
    if (!jsonFlatString(body, n, "bench", bench, sizeof(bench), r.hasBench) ||
        (!r.hasBench && (!jsonFlatInt(body, n, "bench", notText, other) || other)))
        return DarksPost::BadRequest;
    if (r.hasBench)  // the test's pairs: start or check only, never with one pair
    {
        if ((!hasStart && !hasCheck) || hasExp || hasGain || (std::strcmp(bench, "short") && std::strcmp(bench, "long")))
            return DarksPost::BadRequest;
        r.bench = std::strcmp(bench, "long") ? BenchTest::Short : BenchTest::Long;
    }
    if ((hasStart && !start) || (hasCheck && !check) || (hasStop && !stop) || hasExp != hasGain)
        return DarksPost::BadRequest;
    if (hasExp)
    {
        r.hasPair = true;
        r.pair    = DarkPair{exp, static_cast<int>(gain)};
        if (gain < 1 || gain > kSessionGainMax || !pairOk(r.pair))
            return DarksPost::BadRequest;
    }
    const int kinds = hasStart + hasCheck + hasStop + (hasPairs || hasFrames);
    if (kinds != 1)
        return DarksPost::BadRequest;
    if (hasStart || hasCheck)
    {
        if (hasPairs || hasFrames)
            return DarksPost::BadRequest;
        req = r;
        return hasStart ? DarksPost::Start : DarksPost::Check;
    }
    if (r.hasPair)
        return DarksPost::BadRequest;
    if (hasStop)
    {
        req = r;
        return DarksPost::Stop;
    }
    if (hasFrames)
    {
        if (frames < 1 || frames > kDarkFramesMax)
            return DarksPost::BadRequest;
        r.frames = static_cast<int>(frames);
    }
    if (hasPairs)
    {
        DarkPlan scratch{};
        if (!darkPairsParse(r.pairs, scratch))
            return DarksPost::BadRequest;
        r.hasPairs = true;
    }
    req = r;
    return DarksPost::Set;
}

bool darkPlanOf(const DarkPlan &list, bool hasPair, const DarkPair &pair, bool hasBench, BenchTest bench, DarkPlan &out)
{
    out = list;
    if (hasBench)
    {
        const BenchPair *bp = nullptr;
        out.n               = benchPairs(bench, bp);
        for (int i = 0; i < out.n; ++i)
            out.pair[i] = DarkPair{bp[i].exp, bp[i].gain};
        return false;
    }
    if (hasPair)
    {
        out.n       = 1;
        out.pair[0] = pair;
        return false;
    }
    return true;
}

int darkPlanIndex(const DarkPlan &plan, double exp, int gain)
{
    char want[40], have[40];
    if (!darkNameFor(exp, gain, want, sizeof(want)))
        return -1;
    for (int i = 0; i < plan.n; ++i)
        if (darkNameFor(plan.pair[i].exp, plan.pair[i].gain, have, sizeof(have)) && std::strcmp(want, have) == 0)
            return i;
    return -1;
}

bool darkPlanHas(const DarkPlan &plan, double exp, int gain) { return darkPlanIndex(plan, exp, gain) >= 0; }

bool darkHaveText(const DarkPlan &plan, const uint8_t *idx, int n, char *out, size_t cap)
{
    if (plan.n < 0 || static_cast<size_t>(plan.n) >= cap)
        return false;
    for (int i = 0; i < plan.n; ++i)
        out[i] = '1';
    for (int k = 0; k < n; ++k)
        if (idx[k] < plan.n)
            out[idx[k]] = '0';
    out[plan.n] = 0;
    return true;
}

uint32_t DarkChecks::add(bool hasPair, const DarkPair &pair, bool hasBench, BenchTest bench)
{
    if (n >= kSlots)
        return 0;
    if (++next == 0)  // 0 means "none": skipped after a wrap
        ++next;
    q[n++] = DarkCheckReq{next, hasPair, pair, hasBench, bench};
    return next;
}

bool DarkChecks::take(DarkCheckReq &out)
{
    if (n <= 0)
        return false;
    out = q[0];
    for (int i = 1; i < n; ++i)
        q[i - 1] = q[i];
    --n;
    return true;
}

void DarkChecks::drop(uint32_t seq)
{
    for (int i = 0; i < n; ++i)
        if (q[i].seq == seq)
        {
            for (int k = i + 1; k < n; ++k)
                q[k - 1] = q[k];
            --n;
            return;
        }
}

void DarkChecks::answer(const DarkCheckAns &ans)
{
    a[ans.seq % kSlots] = ans;
    last                = ans.seq;
}

const DarkCheckAns *DarkChecks::find(uint32_t seq) const
{
    const uint32_t want = seq ? seq : last;
    const DarkCheckAns &x = a[want % kSlots];
    return want && x.seq == want ? &x : nullptr;
}

bool darksStatusJson(const DarksStatus &s, char *out, size_t cap)
{
    char error[48] = "";
    if (s.error)
        std::snprintf(error, sizeof(error), ",\"error\":\"%s\"", s.error);
    const int n = std::snprintf(out, cap,
                                "{\"state\":\"%s\",\"pairs\":\"%s\",\"frames\":%d,\"todo\":%d,\"made\":%d,\"skipped\":%d%s,"
                                "\"chk\":{\"seq\":%lu,\"todo\":%d,\"skip\":%d,\"secs\":%lu,\"have\":\"%s\"}}",
                                s.state, s.pairs ? s.pairs : "", s.frames, s.todo, s.made, s.skipped, error,
                                static_cast<unsigned long>(s.chkSeq), s.chkTodo, s.chkSkip,
                                static_cast<unsigned long>(s.chkSecs), s.chkHave ? s.chkHave : "");
    return n > 0 && static_cast<size_t>(n) < cap;
}
}  // namespace bridge
