#include "core/Frame.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/JsonLite.hpp"
#include "core/Nights.hpp"
#include "core/Session.hpp"

namespace bridge
{
namespace
{
constexpr double kPi  = 3.14159265358979323846;
constexpr double kD2R = kPi / 180;
constexpr double kR2D = 180 / kPi;

double wrap180(double d)
{
    d = std::fmod(d + 180.0, 360.0);
    return d < 0 ? d + 180.0 : d - 180.0;
}
}  // namespace

// ---- Preview ----

FrameLevels frameLevels(const uint16_t *bin, size_t n, uint32_t *scratch)
{
    std::memset(scratch, 0, sizeof(uint32_t) * (kFrameBinMax + 1));
    for (size_t i = 0; i < n; ++i)
        ++scratch[bin[i] > kFrameBinMax ? kFrameBinMax : bin[i]];
    FrameLevels lv{};
    lv.stretch = stackStretchHist(scratch, n);  // index = (binned * 16) >> 4: the stack's luminance bins exactly
    lv.black   = lv.stretch.lo / 256.0f;
    lv.white   = lv.stretch.hi / 256.0f;
    uint32_t h[kFrameHistBins] = {};
    constexpr int kPer = (kFrameBinMax + 1) / kFrameHistBins;  // 64 binned values = 4 ADU per bin
    uint32_t top = 0;
    for (int b = 0; b < kFrameHistBins; ++b)
    {
        for (int k = 0; k < kPer; ++k)
            h[b] += scratch[b * kPer + k];
        top = h[b] > top ? h[b] : top;
    }
    for (int b = 0; b < kFrameHistBins; ++b)
        lv.hist[b] = static_cast<uint16_t>(top ? (static_cast<uint64_t>(h[b]) * 1000 + top / 2) / top : 0);
    return lv;
}

void frameStretchLut(const Stretch &s, uint8_t *lut)
{
    for (int b = 0; b <= kFrameBinMax; ++b)
    {
        const uint16_t v      = static_cast<uint16_t>(b * 16 > 65535 ? 65535 : b * 16);
        const uint16_t one[3] = {v, v, v};
        uint8_t out[3];
        stackApplyStretch(one, 1, s, out);
        lut[b] = out[0];
    }
}

namespace
{
struct JpegOut
{
    uint8_t *out;
    size_t cap;
    size_t len;
};
bool jpegOut(void *ctx, const uint8_t *data, size_t n)
{
    auto *o = static_cast<JpegOut *>(ctx);
    if (o->len + n > o->cap)
        return false;  // too big: the encode stops, the frame is skipped
    std::memcpy(o->out + o->len, data, n);
    o->len += n;
    return true;
}
}  // namespace

size_t frameJpeg(const uint16_t *bin, int w, int h, const uint8_t *lut, int quality, uint8_t *strip, uint8_t *stage,
                 size_t stageCap, JpegWriter &jw, uint8_t *out, size_t cap)
{
    JpegOut o{out, cap, 0};
    if (!jw.begin(w, h, quality, stage, stageCap, jpegOut, &o))
        return 0;
    for (int y = 0; y < h; y += 8)
    {
        const int rows = h - y < 8 ? h - y : 8;
        for (int r = 0; r < rows; ++r)
        {
            const uint16_t *src = bin + static_cast<size_t>(y + r) * w;
            uint8_t *dst        = strip + static_cast<size_t>(r) * w * 3;
            for (int x = 0; x < w; ++x)
            {
                const uint8_t g = lut[src[x] > kFrameBinMax ? kFrameBinMax : src[x]];
                dst[3 * x] = dst[3 * x + 1] = dst[3 * x + 2] = g;
            }
        }
        if (!jw.addRows(strip, static_cast<size_t>(w) * 3, rows))
            return 0;
    }
    return jw.end() ? o.len : 0;
}

// ---- Guide view ----

float frameStarSnr(const uint16_t *bin, int w, int h, float x, float y)
{
    const int cx = static_cast<int>(std::lround(x)), cy = static_cast<int>(std::lround(y));
    if (!bin || cx < 5 || cy < 5 || cx + 5 >= w || cy + 5 >= h)
        return 0;
    uint16_t ring[72];  // 11x11 minus 7x7
    int k = 0;
    long sum = 0;
    for (int dy = -5; dy <= 5; ++dy)
        for (int dx = -5; dx <= 5; ++dx)
        {
            const uint16_t v = bin[static_cast<size_t>(cy + dy) * w + cx + dx];
            if (std::abs(dx) <= 2 && std::abs(dy) <= 2)
                sum += v;
            else if (std::abs(dx) > 3 || std::abs(dy) > 3)
                ring[k++] = v;
        }
    std::nth_element(ring, ring + k / 2, ring + k);
    const float med = ring[k / 2];
    for (int i = 0; i < k; ++i)
        ring[i] = static_cast<uint16_t>(std::fabs(ring[i] - med));
    std::nth_element(ring, ring + k / 2, ring + k);
    const float sigma = std::fmax(1.0f, 1.4826f * ring[k / 2]);
    return (static_cast<float>(sum) - 25 * med) / (5 * sigma);
}

// ---- The target's distance from centre ----

bool frameAimDist(const FrameAim &a, const Star *cur, int n, double &arcmin)
{
    if (!a.on || !(a.scale > 0) || a.n <= 0 || n <= 0)
        return false;
    float dx = 0, dy = 0;
    int m = 0;
    if (!stackOffset(a.ref, a.n, cur, n, 1.5f, dx, dy, m) || m < 3 || 2 * m < (a.n < n ? a.n : n))
        return false;
    arcmin = std::hypot(a.x + dx * kStackBin, a.y + dy * kStackBin) * a.scale / 60;
    return true;
}

// ---- Centre on target ----

CentreStep centreNext(CentreLoop &s, double offArcmin, double tolArcmin, int maxRounds, double maxArcmin)
{
    if (!std::isfinite(offArcmin) || offArcmin > maxArcmin)
        return CentreStep::Far;
    if (offArcmin <= tolArcmin)
        return CentreStep::Done;
    if (s.last >= 0 && offArcmin > s.last + kCentreGrowArcmin)
        return CentreStep::Diverging;
    if (s.round >= maxRounds)
        return CentreStep::Rounds;
    ++s.round;
    s.last = offArcmin;
    return CentreStep::Move;
}

const char *centreStepError(CentreStep s)
{
    switch (s)
    {
        case CentreStep::Rounds: return "rounds";
        case CentreStep::Diverging: return "diverging";
        case CentreStep::Far: return "far";
        default: return nullptr;
    }
}

void centreOffset(RaDec centre, RaDec target, double &arcmin, double &paDeg)
{
    arcmin           = skySeparation(centre, target) * 60;
    const double d1  = centre.dec * kD2R, d2 = target.dec * kD2R, da = (target.ra - centre.ra) * kD2R;
    const double y   = std::sin(da) * std::cos(d2);
    const double x   = std::cos(d1) * std::sin(d2) - std::sin(d1) * std::cos(d2) * std::cos(da);
    const double pa  = std::atan2(y, x) * kR2D;
    paDeg            = pa < 0 ? pa + 360 : pa;
}

RaDec centreAim(RaDec mount, RaDec solved, RaDec target)
{
    double ra        = std::fmod(mount.ra + wrap180(target.ra - solved.ra) + 360.0, 360.0);
    const double dec = mount.dec + (target.dec - solved.dec);
    return RaDec{ra >= 360 ? ra - 360 : ra, dec > 90 ? 90 : dec < -90 ? -90 : dec};
}

RaDec centreTargetOf(RaDec read, const CentreMemo &m)
{
    return m.on && skySeparation(read, m.sent) * 3600 < 20 ? m.target : read;
}

const char *centreRun(CentrePort &p, RaDec target, int maxRounds, CentreStatus &st)
{
    CentreLoop loop;
    st.rounds = maxRounds;
    for (;;)
    {
        if (p.stopped())
            return "stopped";
        st.state = "solving";
        p.status(st);
        RaDec c{}, m{};
        double rot = 0;
        if (const char *e = p.solve(c, m, rot))
            return e;
        centreOffset(c, target, st.off, st.pa);
        st.hasOff = true;
        st.rot    = rot;
        const CentreStep step = centreNext(loop, st.off, cfg::kCentreTolArcmin, maxRounds, cfg::kCentreMaxDeg * 60);
        if (step == CentreStep::Done)
            return nullptr;
        if (const char *e = centreStepError(step))
            return e;
        if (p.stopped())
            return "stopped";
        if (const char *e = p.gate())
            return e;
        st.round = loop.round;
        st.state = "moving";
        p.status(st);
        if (const char *e = p.move(centreAim(m, c, target)))
            return e;
    }
}

// ---- Nudges ----

bool frameNudgeParse(const char *s, int &axis, int &sign)
{
    static const struct
    {
        const char *name;
        int axis, sign;
    } kAll[] = {{"ra+", 0, 1}, {"ra-", 0, -1}, {"dec+", 1, 1}, {"dec-", 1, -1}};
    for (const auto &k : kAll)
        if (std::strcmp(s, k.name) == 0)
        {
            axis = k.axis;
            sign = k.sign;
            return true;
        }
    return false;
}

size_t frameNudgeCmd(int axis, int sign, int arcsec, char *out, size_t cap)
{
    if ((axis != 0 && axis != 1) || (sign != 1 && sign != -1) || arcsec < 1 || arcsec > 999999)
        return 0;
    const int n = std::snprintf(out, cap, ":XCM%d,%d,0#", axis, sign * arcsec);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

const char *frameNudgeGate(bool read, int state, bool lcd)
{
    if (!read)
        return "nomount";
    if (lcd)
        return "lcd";
    return state == 0 || state == 1 ? nullptr : "busy";
}

const char *frameNudgeVerdict(const char *reply)
{
    if (std::strcmp(reply, "1#") == 0)
        return nullptr;
    return std::strcmp(reply, "0#") == 0 ? "refused" : "nodrive";
}

// ---- Automatic Centre ----

bool xuTarget(const char *p, size_t n, RaDec &t)
{
    // Fields 10 (target), 11 (tgtRa, s of time), 12 (tgtDec, arcsec); later ones are not read.
    const char *f[12];
    size_t len[12];
    size_t k = 0, start = 0;
    for (size_t i = 0; p && i <= n && k < 12; ++i)
        if (i == n || p[i] == ',' || p[i] == '#')
        {
            f[k]   = p + start;
            len[k] = i - start;
            ++k;
            start = i + 1;
            if (i < n && p[i] == '#')
                break;
        }
    if (k < 12 || len[9] != 1 || f[9][0] != '1')
        return false;
    long v[2];
    for (int j = 0; j < 2; ++j)
    {
        const char *s = f[10 + j];
        size_t m = len[10 + j], i = s[0] == '-' ? 1 : 0;
        if (m <= i || m - i > 6)
            return false;
        long a = 0;
        for (; i < m; ++i)
        {
            if (s[i] < '0' || s[i] > '9')
                return false;
            a = a * 10 + (s[i] - '0');
        }
        v[j] = s[0] == '-' ? -a : a;
    }
    if (v[0] < 0 || v[0] > 86399 || v[1] < -324000 || v[1] > 324000)
        return false;
    t = RaDec{v[0] / 240.0, v[1] / 3600.0};
    return true;
}

bool GotoWatch::onState(int state, uint32_t iv, const RaDec *tgt, uint32_t gotos)
{
    if (state < 0)
        return false;  // no reply: nothing known, the GoTo may still be going
    const bool changed = tgt && (!lastTgt_ || tgt->ra != tgt_.ra || tgt->dec != tgt_.dec);
    const bool quick   = !slewing_ && changed && lastState_ == 1 && state == 1 && iv - lastIv_ == 1 &&
                       gotos - lastGotos_ == 1;
    lastState_ = state;
    lastIv_    = iv;
    lastGotos_ = gotos;
    lastTgt_   = tgt != nullptr;
    if (tgt)
        tgt_ = *tgt;
    if (state == 2)
    {
        if (!slewing_)
            iv_ = iv;  // the GoTo's own :MS# went before its Slewing showed
        slewing_ = true;
        return false;
    }
    const bool arrived = slewing_ && state == 1 && iv == iv_;
    slewing_           = false;
    return arrived || quick;
}

bool centreOwnArrival(bool centring, const CentreMemo &m, const RaDec *tgt)
{
    if (!centring)
        return false;
    return !tgt || (m.on && skySeparation(*tgt, m.sent) * 3600 < 20);
}

ArrivalWait::Step ArrivalWait::tick(bool busy, uint32_t nowMs, uint32_t maxMs)
{
    if (!on)
        return Step::None;
    if (!busy)
    {
        on = false;
        return Step::Go;
    }
    if (nowMs - from > maxMs)
    {
        on = false;
        return Step::Skip;
    }
    return Step::None;
}

const char *autoCentreSkip(const AutoCentreIn &in)
{
    if (!in.on)
        return "off";
    if (in.finder)
        return "finder";
    if (!in.camera)
        return "nocam";
    if (in.session)
        return "session";
    return in.busy ? "busy" : nullptr;
}

const char *markSkip(const FrameMark &m, RaDec target, uint32_t nowMs, double tolArcmin, uint32_t maxMs)
{
    if ((m.kind != TargetMark::Solar && m.kind != TargetMark::Typed) || nowMs - m.ms > maxMs ||
        skySeparation(m.at, target) * 60 > tolArcmin)
        return nullptr;
    return m.kind == TargetMark::Solar ? "solar" : "typed";
}

// ---- Keep centred ----

bool KeepTimer::due(bool active, uint32_t nowMs, uint32_t periodMs)
{
    if (!active)
    {
        on = false;
        return false;
    }
    if (!on)
    {
        on   = true;
        from = nowMs;
        return false;
    }
    if (nowMs - from < periodMs)
        return false;
    from = nowMs;
    return true;
}

void keepStatus(bool on, bool loop, bool session, GuideAutoState st, const char *reason, const char *&state,
                const char *&why)
{
    state = "off";
    why   = "";
    if (!on || !loop)
        return;
    if (session)
    {
        why = "session";
        return;
    }
    switch (st)
    {
        case GuideAutoState::Guiding: state = "on"; return;
        case GuideAutoState::NoCal: why = "nocal"; return;
        case GuideAutoState::NoCamera: why = "nocam"; return;
        case GuideAutoState::Calibrating: why = "calibrating"; return;
        case GuideAutoState::Paused:
        case GuideAutoState::Busy:
            state = "paused";
            why   = reason ? reason : "";
            return;
        case GuideAutoState::Waiting:
            state = "waiting";
            why   = reason ? reason : "";
            return;
        case GuideAutoState::Failed:
            state = "failed";
            why   = reason ? reason : "";
            return;
        default: why = guideAutoName(st); return;
    }
}

// ---- API ----

FrameRequest parseFramePost(const char *body, size_t n)
{
    FrameRequest r{};
    const FrameRequest bad{};
    bool start = false, stop = false, keep = false, centre = false, lease = false;
    bool hStart, hStop, hKeep, hNudge, hCentre, hMark, hExp, hGain, hTime, hRa, hDec, hLease;
    double exp = 0, ra = 0, dec = 0;
    long gain  = 0;
    char nudge[8] = "", mark[8] = "";
    if (n == 0 || body[0] != '{' || !jsonFlatBool(body, n, "start", start, hStart) ||
        !jsonFlatBool(body, n, "stop", stop, hStop) || !jsonFlatBool(body, n, "keep", keep, hKeep) ||
        !jsonFlatString(body, n, "nudge", nudge, sizeof(nudge), hNudge) ||
        !jsonFlatBool(body, n, "centre", centre, hCentre) || !jsonFlatString(body, n, "mark", mark, sizeof(mark), hMark) ||
        !jsonFlatDecimal(body, n, "exp", exp, hExp) || !jsonFlatInt(body, n, "gain", gain, hGain) ||
        !jsonFlatString(body, n, "time", r.time, sizeof(r.time), hTime) || !jsonFlatDecimal(body, n, "ra", ra, hRa) ||
        !jsonFlatDecimal(body, n, "dec", dec, hDec) || !jsonFlatBool(body, n, "lease", lease, hLease))
        return bad;
    const int ops = hStart + hStop + hNudge + hCentre + hMark + (hKeep && !hStart);
    if (ops != 1)
        return bad;
    if (hRa != hDec || (hRa && (ra < 0 || ra >= 360 || dec < -90 || dec > 90)))
        return bad;
    if (hTime && r.time[0] && nights::phoneUtc(r.time) == 0)
        return bad;
    const bool camera = hExp || hGain;
    if (hStart)
    {
        if (!start || hTime || hRa || hLease || (hExp && (exp < cfg::kFrameExpMin || exp > cfg::kFrameExpMax)) ||
            (hGain && (gain < 1 || gain > kSessionGainMax)))
            return bad;
        r.op      = FrameOp::Start;
        r.hasExp  = hExp;
        r.hasGain = hGain;
        r.exp     = hExp ? exp : cfg::kFrameExpDefault;
        r.gain    = hGain ? static_cast<int>(gain) : cfg::kFrameGainDefault;
        r.hasKeep = hKeep;
        r.keep    = hKeep ? keep : true;  // Keep centred is on by default while the loop runs
        return r;
    }
    if (camera)
        return bad;
    if (hStop || hKeep)
    {
        if ((hStop && !stop) || hTime || hRa || hLease)
            return bad;
        r.op      = hStop ? FrameOp::Stop : FrameOp::Keep;
        r.hasKeep = hKeep;
        r.keep    = keep;
        return r;
    }
    if (hNudge)
    {
        if (hTime || hRa || hLease || !frameNudgeParse(nudge, r.axis, r.sign))
            return bad;
        r.op = FrameOp::Nudge;
        return r;
    }
    if (hMark)
    {
        if (hTime || !hRa || hLease)
            return bad;
        r.mark = std::strcmp(mark, "object") == 0  ? TargetMark::Object
                 : std::strcmp(mark, "solar") == 0 ? TargetMark::Solar
                 : std::strcmp(mark, "typed") == 0 ? TargetMark::Typed
                                                   : TargetMark::None;
        if (r.mark == TargetMark::None)
            return bad;
        r.op  = FrameOp::Mark;
        r.ra  = ra;
        r.dec = dec;
        return r;
    }
    // centre
    if (!centre)
    {
        if (hTime || hRa || hLease)
            return bad;
        r.op = FrameOp::CentreStop;
        return r;
    }
    r.op        = FrameOp::Centre;
    r.hasTarget = hRa;
    r.ra        = ra;
    r.dec       = dec;
    r.lease     = lease;
    return r;
}

const char *frameLoopName(FrameLoopState s)
{
    switch (s)
    {
        case FrameLoopState::Starting: return "starting";
        case FrameLoopState::Running: return "running";
        case FrameLoopState::Failed: return "failed";
        default: return "off";
    }
}

bool frameStatusJson(const FrameStatus &s, char *out, size_t cap)
{
    size_t n = 0;
    bool ok  = true;
    auto put = [&](const char *fmt, auto... args) {
        const int w = std::snprintf(out + n, n < cap ? cap - n : 0, fmt, args...);
        if (w < 0 || n + static_cast<size_t>(w) >= cap)
            ok = false;
        else
            n += static_cast<size_t>(w);
    };
    put("{\"loop\":\"%s\"", frameLoopName(s.loop));
    if (s.error)
        put(",\"error\":\"%s\"", s.error);
    put(",\"run\":%lu,\"frame\":%lu,\"exp\":%.3f,\"gain\":%d,\"w\":%d,\"h\":%d", static_cast<unsigned long>(s.run),
        static_cast<unsigned long>(s.frame), s.exp, s.gain, kFrameW, kFrameH);
    if (s.levels)
    {
        put(",\"black\":%.1f,\"white\":%.1f,\"hist\":[", s.lv.black, s.lv.white);
        for (int b = 0; b < kFrameHistBins; ++b)
            put(b ? ",%u" : "%u", static_cast<unsigned>(s.lv.hist[b]));
        put("%s", "]");
    }
    put(",\"preview\":\"%s\"", s.tooBig ? "big" : "ok");
    put(",\"keep\":{\"on\":%s,\"state\":\"%s\",\"reason\":\"%s\"}", s.keepOn ? "true" : "false",
        s.keepState ? s.keepState : "off", s.keepWhy ? s.keepWhy : "");
    const CentreStatus &c = s.centre;
    put(",\"centre\":{\"state\":\"%s\"", c.state ? c.state : "idle");
    if (c.error)
        put(",\"error\":\"%s\"", c.error);
    put(",\"source\":\"%s\",\"round\":%d,\"rounds\":%d,\"seq\":%lu", c.source ? c.source : "page", c.round, c.rounds,
        static_cast<unsigned long>(c.seq));
    if (s.centreRun)
        put(",\"run\":%lu", static_cast<unsigned long>(s.centreRun));
    if (c.hasOff)
        put(",\"off\":%.2f,\"pa\":%.1f,\"rot\":%.1f", c.off, c.pa, c.rot);
    put("%s", "}");
    put(",\"nudge\":{\"error\":\"%s\"}", s.nudgeError ? s.nudgeError : "");
    if (s.hasStar)
        put(",\"star\":{\"x\":%.1f,\"y\":%.1f,\"snr\":%.1f}", s.starX, s.starY, s.starSnr);
    if (s.hasDist)
        put(",\"dist\":%.2f", s.dist);
    put("%s", "}");
    return ok;
}
}  // namespace bridge
