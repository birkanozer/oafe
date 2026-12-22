#include "core/Guide.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/JsonLite.hpp"
#include "core/Nights.hpp"
#include "core/Optics.hpp"
#include "core/ReplyShape.hpp"
#include "core/Session.hpp"
#include "core/XnPoller.hpp"

namespace iris
{
namespace
{
constexpr float kPi = 3.14159265f;

float len(float x, float y)
{
    return std::sqrt(x * x + y * y);
}

int clampMs(float v, int maxMs)
{
    long ms        = std::lround(v);
    const long cap = maxMs < kGuidePulseMax ? maxMs : kGuidePulseMax;
    if (ms > cap)
        ms = cap;
    if (ms < -cap)
        ms = -cap;
    return std::labs(ms) < cfg::kGuideMinPulseMs ? 0 : static_cast<int>(ms);
}

// Bounded appends for the GET body.
struct Out
{
    char *p;
    size_t cap;
    size_t n = 0;
    bool ok  = true;
    void f(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};
void Out::f(const char *fmt, ...)
{
    if (!ok)
        return;
    va_list ap;
    va_start(ap, fmt);
    const int k = std::vsnprintf(p + n, cap - n, fmt, ap);
    va_end(ap);
    if (k < 0 || static_cast<size_t>(k) >= cap - n)
        ok = false;
    else
        n += static_cast<size_t>(k);
}

// JSON has no NaN or infinity.
float fin(float v)
{
    return std::isfinite(v) ? v : 0;
}
}  // namespace

float guideAngle(const GuideCal &c)
{
    return std::atan2(c.raY, c.raX) * 180 / kPi;
}

float guideRateRa(const GuideCal &c)
{
    return len(c.raX, c.raY) * 1000;
}

float guideRateDec(const GuideCal &c)
{
    return len(c.decX, c.decY) * 1000;
}

float guideScale(const GuideCal &c)
{
    const float r = guideRateDec(c);
    return c.valid && r > 0 ? cfg::kGuideDecRate * kSiderealArcsecPerS / r : 0;
}

GuidePulse guideCalPulse(int step)
{
    const int t = cfg::kGuideCalMs;
    switch (step)
    {
        case 0:
            return {t, 0};
        case 1:
            return {-t, 0};
        case 2:
        case 3:
            return {0, t};
        case 4:
            return {0, -cfg::kGuideCalSouthMs};
        default:
            return {0, -t};
    }
}

const char *guideCalibrate(const float pos[kGuideCalSteps + 1][2], int ms, GuideCal &out, const uint32_t *tMs)
{
    out = GuideCal{};
    float s[kGuideCalSteps][2];
    for (int i = 0; i < kGuideCalSteps; ++i)
        for (int k = 0; k < 2; ++k)
            s[i][k] = pos[i + 1][k] - pos[i][k];
    const float t = 2.0f * ms;
    GuideCal c{};
    c.raX  = (s[0][0] - s[1][0]) / t;  // West minus East
    c.raY  = (s[0][1] - s[1][1]) / t;
    c.decX = (s[3][0] - s[5][0]) / t;  // second North minus second South
    c.decY = (s[3][1] - s[5][1]) / t;
    const float ra = len(c.raX, c.raY), dec = len(c.decX, c.decY);
    if (!(ra * ms >= cfg::kGuideCalMinPx))
        return "nora";
    if (!(dec * ms >= cfg::kGuideCalMinPx))
        return "nodec";
    if (std::fabs((c.raX * c.decX + c.raY * c.decY) / (ra * dec)) > 0.5f)
        return "axes";
    // The first South starts by taking up the backlash the Norths left: it falls short by that much. Tracking drift over
    // the second North and the second South comes off it first, by its share of their time (equal steps: half).
    float share = 0.5f;
    if (tMs)
    {
        const float d3 = static_cast<float>(tMs[4] - tMs[3]), d4 = static_cast<float>(tMs[5] - tMs[4]),
                    d5 = static_cast<float>(tMs[6] - tMs[5]);
        if (d3 + d5 > 0)
            share = d4 / (d3 + d5);
    }
    const float driftX = (s[3][0] + s[5][0]) * share, driftY = (s[3][1] + s[5][1]) * share;
    const float south  = -((s[4][0] - driftX) * c.decX + (s[4][1] - driftY) * c.decY) / dec;  // px moved South
    const float longMs = static_cast<float>(cfg::kGuideCalSouthMs);
    const float b      = longMs - south / dec;
    c.backlashMs       = b < 0 ? 0 : b > longMs ? longMs : b;
    c.valid           = true;
    out               = c;
    return nullptr;
}

bool guideAxes(const GuideCal &c, float dx, float dy, GuideAxes &out)
{
    const float det = c.raX * c.decY - c.decX * c.raY;
    if (!c.valid || !(std::fabs(det) > 1e-12f))
        return false;
    out.ra  = (dx * c.decY - dy * c.decX) / det;
    out.dec = (c.raX * dy - c.raY * dx) / det;
    return true;
}

GuidePulse guideCorrect(const GuideCal &c, const GuideSettings &s, const GuideAxes &a, float &raMemory)
{
    const float h       = cfg::kGuideHysteresis;
    const float blended = (1 - h) * a.ra + h * raMemory;
    raMemory            = blended;
    GuidePulse p{};
    if (std::fabs(a.ra) * len(c.raX, c.raY) >= s.minPx)
        p.raMs = clampMs(-s.aggrRa * blended, s.maxMs);
    if (std::fabs(a.dec) * len(c.decX, c.decY) >= s.minPx)
        p.decMs = clampMs(-s.aggrDec * a.dec, s.maxMs);
    if ((s.decMode == DecMode::North && p.decMs < 0) || (s.decMode == DecMode::South && p.decMs > 0))
        p.decMs = 0;
    return p;
}

int guideDecTakeUp(int decMs, int8_t &lastDir, float backlashMs, int capMs)
{
    if (decMs == 0)
        return 0;
    const int8_t dir = decMs > 0 ? 1 : -1;
    const bool reversal = lastDir != 0 && dir != lastDir;
    lastDir = dir;
    if (!reversal || !(backlashMs > 0) || capMs <= 0)
        return decMs;
    const float add = backlashMs < static_cast<float>(capMs) ? backlashMs : static_cast<float>(capMs);
    const int mag   = (decMs < 0 ? -decMs : decMs) + static_cast<int>(add + 0.5f);
    return dir * (mag > kGuidePulseMax ? kGuidePulseMax : mag);
}

size_t guidePulseCmd(bool ra, int ms, char *out, size_t cap)
{
    if (ms == 0)
        return 0;
    const char d = ra ? (ms > 0 ? 'w' : 'e') : (ms > 0 ? 'n' : 's');
    const int a  = ms < 0 ? -ms : ms;
    const int k  = std::snprintf(out, cap, ":Mg%c%04d#", d, a > kGuidePulseMax ? kGuidePulseMax : a);
    return k > 0 && static_cast<size_t>(k) < cap ? static_cast<size_t>(k) : 0;
}

GuideCmd guideCmdOf(const char *cmd, size_t len)
{
    if (len < 2 || cmd[0] != ':')
        return GuideCmd::None;
    const auto is = [&](const char *lit) { return len == std::strlen(lit) && std::memcmp(cmd, lit, len) == 0; };
    if (cmd[1] == 'Q')  // the directional stops end a jog and leave tracking on; :Q# and anything else: a STOP
        return is(":Qa#") || is(":Qe#") || is(":Qw#") || is(":Qn#") || is(":Qs#") ? GuideCmd::Pause : GuideCmd::Stop;
    if (is(":MT0#"))
        return GuideCmd::TrackOff;
    if (is(":MT1#"))
        return GuideCmd::TrackOn;
    if (is(":hP#"))
        return GuideCmd::Park;
    if (is(":hF#") || (len >= 4 && (std::memcmp(cmd, ":MHR", 4) == 0 || std::memcmp(cmd, ":MHD", 4) == 0)))
        return GuideCmd::Home;
    if (cmd[1] == 'F' || (len >= 6 && std::memcmp(cmd, ":XCM3,", 6) == 0))
        return GuideCmd::None;  // the focuser (:F..., the v0.20 move by micrometres)
    if (len >= 3 && cmd[1] == 'M' && (cmd[2] == 'g' || cmd[2] == 'G' || cmd[2] == 'T'))
        return GuideCmd::None;  // guide pulses (another guider's too), other :MT spellings (refused "0")
    return isMotion(cmd, len) ? GuideCmd::Pause : GuideCmd::None;
}

const char *guideCmdError(GuideCmd c)
{
    switch (c)
    {
        case GuideCmd::Stop:
            return "stopped";
        case GuideCmd::TrackOff:
            return "tracking";
        case GuideCmd::Pause:
        case GuideCmd::Park:
        case GuideCmd::Home:
            return "moved";
        default:
            return nullptr;
    }
}

bool guideMountTracking(const char *reply, size_t n)
{
    return n >= 2 && reply[0] == '1' && reply[1] == ',';
}

XuMount guideXuMount(const char *reply, size_t n)
{
    uint8_t st;
    if (!parseXuState(reply, n, st))
        return XuMount::Unknown;
    if (lxXuLcd(reply, n))
        return XuMount::Lcd;
    if (st == 1)
        return XuMount::Tracking;
    return st >= 2 && st <= 5 ? XuMount::Moving : XuMount::Idle;  // as MotusMotion
}

const char *guideStateName(GuideState s)
{
    switch (s)
    {
        case GuideState::Calibrating:
            return "calibrating";
        case GuideState::Guiding:
            return "guiding";
        case GuideState::Lost:
            return "lost";
        case GuideState::Failed:
            return "failed";
        default:
            return "idle";
    }
}

// ---- Polar correction from the DEC drift ----

PolarError driftPolarError(double decRateArcsecPerS, double haDeg, double latDeg)
{
    constexpr double kD2R = 3.14159265358979323846 / 180;
    const double s        = latDeg > 0 ? 1 : -1;  // the equator counts south, as Motus and polarError
    const double eu       = -decRateArcsecPerS / kSiderealRad / 60;  // arcsec/s over rad/s = arcsec of error along u; arcmin
    return {eu * s * std::sin(haDeg * kD2R), eu * std::cos(haDeg * kD2R)};
}

void DriftFit::add(double t, double y)
{
    ++n;
    ++m;
    st += t;
    sy += y;
    stt += t * t;
    sty += t * y;
    syy += y * y;
}

void DriftFit::cut()
{
    if (m == 0)
        return;
    cxx += stt - st * st / m;
    cxy += sty - st * sy / m;
    cyy += syy - sy * sy / m;
    ++segs;
    m  = 0;
    st = sy = stt = sty = syy = 0;
}

bool DriftFit::slope(double &b, double &sigma) const
{
    const double vt  = cxx + (m ? stt - st * st / m : 0), cty = cxy + (m ? sty - st * sy / m : 0),
                 vy  = cyy + (m ? syy - sy * sy / m : 0);
    const int offsets = segs + (m ? 1 : 0);
    if (n - offsets < 2 || !(vt > 1e-9))  // one slope and an offset per segment, one degree of freedom left
        return false;
    b              = cty / vt;
    const double r = (vy - b * cty) / (n - offsets - 1);  // residual variance
    sigma          = std::sqrt(r > 0 ? r / vt : 0);
    return std::isfinite(b);
}

PolarError driftNudgeCap(PolarError e, double perNudge, double left)
{
    const double len = std::hypot(e.alt, e.az);
    const double cap = std::fmax(0.0, std::fmin(perNudge, left));
    if (!(len > cap))
        return std::isfinite(len) ? e : PolarError{0, 0};
    return {e.alt * cap / len, e.az * cap / len};
}

PolarError driftNudge(const DriftNudge &n, double lstDeg, double raDeg, uint32_t nowMs, double latDeg, double &haMid)
{
    const double ha = lstDeg - raDeg - 360.98564736629 / 86400000.0 * static_cast<int32_t>(nowMs - n.midMs);
    haMid           = std::fmod(std::fmod(ha, 360.0) + 540.0, 360.0) - 180.0;
    return driftNudgeCap(driftPolarError(n.rate, haMid, latDeg), n.cap, n.cap);
}

// One counted frame of guiding: the star's DEC position without the corrections, arcsec, north positive. a.dec > 0 is an
// offset as a North pulse makes it (the telescope moved north: the star sits south of the reference), and each North
// pulse sent moved it that way by its length (the DEC take-up only took up slack). The window closes once it spans
// cfg::kGuideDriftWindowMs AND holds cfg::kGuideDriftMinSamples (long session frames: it keeps collecting).
void Guider::driftSample(const GuideFrame &f, float aDec)
{
    if (recentre_ && len(f.dx, f.dy) <= cfg::kGuideJumpPx / 2)
        recentre_ = false;  // back near the reference after a nudge: the re-centring pulses are over
    if (!polarFix || off_ || nudgeDue_ || recentre_)
        return;
    const uint32_t mid = f.startMs + (f.endMs - f.startMs) / 2;
    const double k     = len(cal.decX, cal.decY) * scale();  // arcsec per North ms
    if (fit_.n == 0)
        winMs_ = mid;
    lastMs_ = mid;
    fit_.add((mid - winMs_) / 1000.0, -(aDec - decSum_) * k);
    if (mid - winMs_ < cfg::kGuideDriftWindowMs || fit_.n < cfg::kGuideDriftMinSamples)
        return;
    double b = 0, sigma = 0;
    const DriftFit fit = fit_;
    fit_               = DriftFit{};  // the next window starts with the next frame
    const bool after   = check_;      // the first window after a nudge: did it work?
    check_             = false;
    if (!(k > 0) || !fit.slope(b, sigma))
        return;
    rate_           = b;
    const bool sure = std::fabs(b) >= cfg::kGuideDriftSigmas * sigma;
    // The error's component along u is -rate / w (driftPolarError); u hardly turns between two windows (1.25 deg of
    // hour angle per 5 min), so the same sign and a larger rate means the nudge made it worse: a wrong motor sign, ALT
    // direction or pier side. No more nudges this run.
    if (after && sure && (b > 0) == (checkRate_ > 0) && std::fabs(b) > std::fabs(checkRate_))
    {
        off_ = "diverging";
        return;
    }
    const double err = std::fabs(b) / kSiderealRad / 60;  // arcmin: |e.u|, the same at any hour angle
    if (!sure || !(err >= cfg::kGuideDriftMinArcmin))
        return;
    // At most 2', within what is left of the night, and a field shift (cap * 60 / scale px) well inside kGuideMaxPx so
    // the guider still finds the star after the move.
    const double cap = std::fmin(std::fmin(cfg::kGuideNudgeMaxArcmin, cfg::kGuideNudgeNightArcmin - used_),
                                 0.5 * cfg::kGuideMaxPx * scale() / 60);
    if (!(cap >= 0.05))
        return;  // the night's total is spent
    due_      = DriftNudge{b, cap, winMs_ + (mid - winMs_) / 2};
    charge_   = std::fmin(err, cap);
    nudgeDue_ = true;
}

bool Guider::takeNudge(uint32_t nowMs, DriftNudge &out)
{
    if (!nudgeDue_ || !polarFix || st_ != GuideState::Guiding || pending_ ||
        (everSent_ && static_cast<int32_t>(nowMs - pulseEnd_) < 0))
        return false;
    nudgeDue_ = false;
    nudging_  = true;
    out       = due_;
    used_ += charge_;  // the length driftNudge will move: |e.u| capped, the same at any hour angle
    return true;
}

void Guider::nudgeEnd(const char *error, bool moved, PolarError applied, double haDeg)
{
    if (!nudging_)
        return;
    nudging_  = false;
    fit_      = DriftFit{};
    recentre_  = moved;  // the star jumped with the axis: the next window starts once it is back (see onFrame)
    recFirst_  = moved;
    recFrames_ = 0;
    predX_ = predY_ = 0;
    const bool turnsOff = error && (std::strcmp(error, "nomotor") == 0 || std::strcmp(error, "noclock") == 0 ||
                                    std::strcmp(error, "nosite") == 0 || std::strcmp(error, "altazlimit") == 0);
    if (!moved)
        used_ -= charge_;  // nothing moved: refunded
    if (moved)
    {
        lastNudge_ = applied;
        rateHa_    = haDeg;
    }
    if (turnsOff)
        off_ = error;  // this run goes on guiding without the correction
    else if (error && running() && std::strcmp(error, "lcd") != 0)
        stop(error);  // not over an earlier stop's error (a nudge timeout's "nudge" stays); "lcd": the pause ends the run
    else if (!error && moved)
    {
        ++nudges_;
        check_     = true;
        checkRate_ = due_.rate;
    }
}

const char *Guider::driftState() const
{
    if (!polarFix)
        return "off";
    if (nudging_)
        return "nudging";
    if (!running() || st_ == GuideState::Calibrating)
        return "idle";
    if (off_)
        return off_;
    if (nudgeDue_)
        return "due";
    return cfg::kGuideNudgeNightArcmin - used_ < 0.05 ? "budget" : "collecting";
}

// ---- Guider ----

bool Guider::calibrate()
{
    if (running())
        return false;
    st_    = GuideState::Calibrating;
    src_   = GuideSource::Loop;
    err_   = nullptr;
    step_  = 0;
    fails_ = 0;
    ++epoch_;
    pending_ = asked_ = everSent_ = false;
    hasLast_ = false;
    return true;
}

bool Guider::start(GuideSource src, uint32_t nowMs)
{
    if (running() || !cal.valid)
        return false;
    dither_ = Dither::None;
    reref_  = false;
    curX_ = curY_ = 0;
    st_    = GuideState::Guiding;
    src_   = src;
    startMs_   = nowMs;
    originSet_ = false;
    ox_ = oy_ = 0;
    err_   = nullptr;
    fails_ = 0;
    raMem_ = 0;
    decDir_ = 0;
    decSum_   = 0;
    fit_      = DriftFit{};
    nudgeDue_ = false;
    off_      = nullptr;
    recentre_ = false;
    recFirst_ = false;
    check_    = false;
    predX_ = predY_ = 0;
    haveOk_ = false;
    ++epoch_;
    pending_ = asked_ = everSent_ = false;
    hasLast_ = false;
    histN_ = histHead_ = 0;
    return true;
}

void Guider::stop(const char *error)
{
    if (!running() && error)
        return;  // nothing to end: keep what the last run left
    st_      = error ? GuideState::Failed : GuideState::Idle;
    err_     = error;
    pending_ = asked_ = false;
    nudgeDue_ = false;  // a nudge already going ends with nudgeEnd
    dither_   = Dither::None;
    reref_    = false;
}

bool Guider::ditherNext(int n)
{
    if (n <= 0 || st_ != GuideState::Guiding || src_ != GuideSource::Session || nudgeDue_ || nudging_ || recentre_)
        return false;
    dither_  = Dither::Asked;
    ditherN_ = n;
    return true;
}

bool Guider::dithering(uint32_t nowMs) const
{
    if (!running() || dither_ == Dither::None)
        return false;
    if (dither_ == Dither::Asked || pending_)
        return true;
    return static_cast<int32_t>(nowMs - (pulseEnd_ + cfg::kGuideDitherSettleMs)) < 0;
}

bool Guider::takeNewCal()
{
    const bool n = newCal_;
    newCal_      = false;
    return n;
}

void Guider::request(const GuidePulse &p)
{
    pending_ = true;
    asked_   = false;
    ++id_;
    pulse_ = p;
}

bool Guider::ask(GuidePulse &p, uint32_t &id)
{
    if (!pending_ || asked_)
        return false;
    asked_ = true;
    p      = pulse_;
    id     = id_;
    return true;
}

void Guider::sent(uint32_t id, uint32_t nowMs)
{
    if (!pending_ || id != id_)
        return;
    pending_ = asked_ = false;
    everSent_         = true;
    if (st_ != GuideState::Calibrating)
    {
        decSum_ += decEff_;
        // where the star should go (the take-up moves nothing; a dither's move is left out: the first settled frame after
        // it becomes the reference as measured)
        predX_ += raEff_ * cal.raX + decEff_ * cal.decX;
        predY_ += raEff_ * cal.raY + decEff_ * cal.decY;
    }
    const int ra      = pulse_.raMs < 0 ? -pulse_.raMs : pulse_.raMs;
    const int dec     = pulse_.decMs < 0 ? -pulse_.decMs : pulse_.decMs;
    pulseStart_       = nowMs;
    pulseEnd_         = nowMs + static_cast<uint32_t>(ra > dec ? ra : dec) + cfg::kGuideSettleMs;
}

void Guider::refused(uint32_t id, const char *error)
{
    if (pending_ && id == id_)
        stop(error);
}

// A frame counts once the pulse before it went out and it ended after the pulse began, and the pulse (settle included)
// covered at most maxOverlap of it (0: none at all).
bool Guider::settled(const GuideFrame &f, float maxOverlap) const
{
    if (pending_)
        return false;
    if (!everSent_)
        return true;
    const int32_t ps = static_cast<int32_t>(pulseStart_ - f.startMs);
    const int32_t pe = static_cast<int32_t>(pulseEnd_ - f.startMs);
    const int32_t fe = static_cast<int32_t>(f.endMs - f.startMs);
    if (fe <= ps)
        return false;  // over before the pulse: it does not show it
    const int32_t lo = ps > 0 ? ps : 0;
    const int32_t hi = pe < fe ? pe : fe;
    const int32_t ov = hi - lo;
    if (ov <= 0)
        return true;
    return maxOverlap > 0 && static_cast<float>(ov) <= maxOverlap * static_cast<float>(fe > 0 ? fe : 1);
}

void Guider::onFrame(const GuideFrame &in)
{
    if (!running() || nudging_)  // frames during a nudge show the move: none counts
        return;
    const bool ditherAsked = dither_ == Dither::Asked;  // this frame carries the dither or drops it
    if (ditherAsked)
        dither_ = Dither::None;
    if (st_ != GuideState::Calibrating && startMs_ && static_cast<int32_t>(in.startMs - startMs_) < 0)
        return;  // began before this run (exposed during the move or settle before it)
    GuideFrame f = in;
    if (st_ != GuideState::Calibrating && src_ == GuideSource::Session)
    {
        if (!originSet_ && f.ok)
        {
            originSet_ = true;
            ox_        = f.dx;
            oy_        = f.dy;
        }
        f.dx -= ox_;  // 0 until an origin is taken (a frame with no match carries no offset)
        f.dy -= oy_;
    }
    if (st_ == GuideState::Calibrating)
    {
        if (!settled(f, 0))
            return;
        lastStars_ = f.stars;
        if (!f.ok)
        {
            if (++fails_ >= cfg::kGuideMaxFails)
                fail("nostar");
            return;
        }
        fails_          = 0;
        hasLast_        = true;
        lastDx_         = f.dx;
        lastDy_         = f.dy;
        pos_[step_][0] = f.dx;
        pos_[step_][1] = f.dy;
        posMs_[step_]  = f.startMs + (f.endMs - f.startMs) / 2;
        if (step_ == kGuideCalSteps)
        {
            GuideCal c{};
            if (const char *e = guideCalibrate(pos_, cfg::kGuideCalMs, c, posMs_))
                return fail(e);
            cal     = c;
            newCal_ = true;
            st_     = GuideState::Idle;
            err_    = nullptr;
            lastPulse_ = GuidePulse{};
            return;
        }
        lastPulse_ = guideCalPulse(step_);
        request(lastPulse_);
        ++step_;
        return;
    }
    if (!settled(f, cfg::kGuideMaxOverlap))
        return;
    // The first settled frame after a dither becomes the reference, but only near the planned step (as the jump rule): a
    // detection farther off (a sparse field's false match) is not ok, and the next frame is tried.
    if (reref_ && f.ok && !(len(f.dx, f.dy) <= ditherPx_ + cfg::kGuideJumpPx))
        f.ok = false;
    if (reref_ && f.ok)
    {
        reref_ = false;
        okX_ = okY_ = 0;  // the last accepted offset, in the new reference's terms
        ox_ += f.dx;  // the step as measured
        oy_ += f.dy;
        curX_ += f.dx;
        curY_ += f.dy;
        f.dx = f.dy = 0;
        fit_.cut();  // the drift series goes on with a new offset
    }
    lastStars_ = f.stars;
    if (recentre_ && ++recFrames_ > cfg::kGuideRecentreFrames)
        return fail("lost");  // never back near the reference after the nudge: not the star (or not following)
    const float jx = f.dx - (haveOk_ ? okX_ : 0), jy = f.dy - (haveOk_ ? okY_ : 0);
    // After a nudge the field jumped by an unknown amount and the re-centring pulses move it by more than kGuideJumpPx a
    // frame: the first frame after the nudge is taken as it is, each later one only where the calibration puts the star
    // after the pulses sent since the last counted frame. A detection that does not move with the mount (a hot cluster,
    // glow) is refused and ends "lost"; a sparse field (fewer than 3 matches) still re-centres.
    const float mx = jx - predX_, my = jy - predY_;
    const bool predicted =
        recFirst_ || len(mx, my) <= cfg::kGuideRecentreTolPx + cfg::kGuideRecentreTolShare * len(predX_, predY_);
    const bool ok = f.ok && len(f.dx, f.dy) <= cfg::kGuideMaxPx &&
                    (f.matches >= 3 || (recentre_ ? predicted : len(jx, jy) <= cfg::kGuideJumpPx));
    if (!ok)
    {
        st_ = GuideState::Lost;
        if (++fails_ >= cfg::kGuideMaxFails)
            fail("lost");
        return;
    }
    GuideAxes a{};
    if (!guideAxes(cal, f.dx, f.dy, a))
        return fail("uncalibrated");
    fails_    = 0;
    st_       = GuideState::Guiding;
    haveOk_   = true;
    okX_      = f.dx;
    okY_      = f.dy;
    recFirst_ = false;
    predX_ = predY_ = 0;
    if (!polarFix)
        nudgeDue_ = false;  // switched off meanwhile: never hold the pulses back for it
    driftSample(f, a.dec);
    GuidePulse p = guideCorrect(cal, set, a, raMem_);
    if (nudgeDue_)
        p = GuidePulse{};  // held back: the camera takes the nudge at the next frame boundary, with no pulse going
    const int eff = p.decMs, effRa = p.raMs;
    GuideAxes d{};
    float tx = 0, ty = 0;
    guideDitherOffset(ditherN_, tx, ty);
    // A dither: this pulse also carries the move to the next point (one pulse per axis: :Mg's 9999 ms). The first
    // settled frame after it becomes the new reference as measured (onFrame), so a move that fell short (DEC backlash
    // beyond the take-up) never reads as an error, a jump or drift.
    if (ditherAsked && !nudgeDue_ && guideAxes(cal, tx - curX_, ty - curY_, d))
    {
        const auto add = [](int corr, float v) {
            const int sum = clampMs(static_cast<float>(corr) + v, kGuidePulseMax);
            return sum - corr;
        };
        const int ra  = add(p.raMs, d.ra);
        const int dec = set.decMode == DecMode::Auto ? add(p.decMs, d.dec) : 0;  // one-way DEC: RA alone
        p.raMs += ra;
        p.decMs += dec;
        if (ra || dec)
        {
            ditherPx_ = len(ra * cal.raX + dec * cal.decX, ra * cal.raY + dec * cal.decY) + (reref_ ? ditherPx_ : 0);
            dither_   = Dither::Moving;
            reref_    = true;
            ++dithers_;
        }
    }
    p.decMs       = guideDecTakeUp(p.decMs, decDir_, cal.backlashMs, set.maxMs);  // capped by the longest correction
    hasLast_   = true;
    lastDx_    = f.dx;
    lastDy_    = f.dy;
    lastPulse_ = p;
    const float k = scale();
    float *h      = hist_[histHead_];
    h[0]          = a.ra * len(cal.raX, cal.raY) * k;
    h[1]          = a.dec * len(cal.decX, cal.decY) * k;
    histMs_[histHead_] = f.endMs;
    histHead_     = (histHead_ + 1) % cfg::kGuideHistory;
    if (histN_ < cfg::kGuideHistory)
        ++histN_;
    if (p.raMs || p.decMs)
    {
        request(p);
        decEff_ = eff;
        raEff_  = effRa;
    }
}

void Guider::history(int i, float &ra, float &dec) const
{
    const int n     = cfg::kGuideHistory;
    const float *h  = hist_[(histHead_ - histN_ + i + n) % n];
    ra              = h[0];
    dec             = h[1];
}

float Guider::historyPeriodS() const
{
    if (histN_ < 2)
        return 0;
    const int n           = cfg::kGuideHistory;
    const uint32_t oldest = histMs_[(histHead_ - histN_ + n) % n], newest = histMs_[(histHead_ - 1 + n) % n];
    return static_cast<float>(newest - oldest) / 1000.0f / static_cast<float>(histN_ - 1);
}

void Guider::rms(float &ra, float &dec, float &total) const
{
    double a = 0, d = 0;
    for (int i = 0; i < histN_; ++i)
    {
        float r, e;
        history(i, r, e);
        a += static_cast<double>(r) * r;
        d += static_cast<double>(e) * e;
    }
    const double n = histN_ > 0 ? histN_ : 1;
    ra             = static_cast<float>(std::sqrt(a / n));
    dec            = static_cast<float>(std::sqrt(d / n));
    total          = static_cast<float>(std::sqrt((a + d) / n));
}

double guideRotation(const GuideCal &c, RaDec centre, double rotDeg, double scale, int parity)
{
    double x0, y0, x1, y1;
    const double step = 0.05 / std::fmax(std::cos(centre.dec * 3.14159265358979323846 / 180), 0.05);  // 3' east
    // Near the pole an RA pulse turns the star about the mount's axis, not the sky's: the angle would carry the polar
    // error over sin(distance to the pole), so solves there say nothing (Align's run near the pole).
    if (std::fabs(centre.dec) > cfg::kGuideDecCompMaxDeg)
        return kGuideAngleNone;
    if (!c.valid || !(len(c.raX, c.raY) > 0) || !solvePixelOf(centre, rotDeg, scale, parity, centre, x0, y0) ||
        !solvePixelOf(centre, rotDeg, scale, parity, {centre.ra + step, centre.dec}, x1, y1))
        return kGuideAngleNone;
    const double d = guideAngle(c) - std::atan2(y1 - y0, x1 - x0) * 180 / 3.14159265358979323846;
    return std::fmod(std::fmod(d, 360.0) + 540.0, 360.0) - 180.0;
}

bool guideRotated(double d, float &base)
{
    if (!guideAngleKnown(d))
        return false;
    if (!guideAngleKnown(base))
    {
        const double off = std::fabs(std::fmod(std::fmod(d, 180.0) + 270.0, 180.0) - 90.0);  // to the axis, either way
        if (off > cfg::kGuideRotateDeg)
            return true;
        base = static_cast<float>(d);
        return false;
    }
    const double off = std::fabs(std::fmod(std::fmod(d - base, 360.0) + 540.0, 360.0) - 180.0);
    return off > cfg::kGuideRotateDeg;
}

void guideDitherOffset(int n, float &dx, float &dy)
{
    const auto halton = [](int i, int b) {
        double f = 1, r = 0;
        for (; i > 0; i /= b)
        {
            f /= b;
            r += f * (i % b);
        }
        return r;
    };
    dx = dy = 0;
    if (n <= 0)
        return;
    dx = static_cast<float>((2 * halton(n, 2) - 1) * cfg::kGuideDitherPx);
    dy = static_cast<float>((2 * halton(n, 3) - 1) * cfg::kGuideDitherPx);
}

// ---- One calibration per camera position ----

GuideCal guideCalAt(const GuidePosCal &p, double scaleNow, double decMade, double decNow)
{
    GuideCal c = p.cal;
    if (!c.valid)
        return c;
    if (p.scale > 0 && scaleNow > 0)  // else a scale not known: as stored
    {
        if (!opticsScaleNear(p.scale, scaleNow))
            return GuideCal{};  // too far: a new calibration is needed
        const float k = static_cast<float>(p.scale / scaleNow);  // px/ms = (arcsec/ms) / (arcsec/px)
        c.raX *= k;
        c.raY *= k;
        c.decX *= k;
        c.decY *= k;
    }
    if (guideAngleKnown(decMade) && guideAngleKnown(decNow))
    {
        // shortcut: |DEC| past cfg::kGuideDecCompMaxDeg (60) counts as 60 for both the calibration's and the run's DEC,
        // so near the pole the RA pulses come out short (under-corrected, never wild); upgrade once guiding there is
        // measured on the sky (PHD2 caps the same way).
        const auto cosDec = [](double d) {
            return std::cos(std::fmin(std::fabs(d), cfg::kGuideDecCompMaxDeg) * 3.14159265358979323846 / 180);
        };
        const float k = static_cast<float>(cosDec(decNow) / cosDec(decMade));
        c.raX *= k;
        c.raY *= k;
    }
    return c;
}

bool guidePrefsValid(const GuidePrefs &p)
{
    return p.loopExp >= cfg::kGuideExpMin && p.loopExp <= cfg::kGuideExpMax && p.loopGain >= 1 &&
           p.loopGain <= kSessionGainMax && p.settleS >= cfg::kGuideAutoSettleMinS &&
           p.settleS <= cfg::kGuideAutoSettleMaxS;
}

GuideLoad guideStoreLoad(const void *blob, size_t len, double scaleNow, GuideStore &out)
{
    out = GuideStore{};
    uint32_t magic = 0;
    if (!blob || len < sizeof(magic))
        return GuideLoad::None;
    std::memcpy(&magic, blob, sizeof(magic));
    if (magic == kGuideStoreV2 && len == sizeof(GuideStore))
    {
        std::memcpy(&out, blob, sizeof(out));
        if (out.prefs.loopGain > kSessionGainMax)  // stored before the sensor's x8 cap (bench 2026-12-08): the cap, not a reset
            out.prefs.loopGain = kSessionGainMax;
        if (!guidePrefsValid(out.prefs))
            out.prefs = GuidePrefs{};
        return GuideLoad::Current;
    }
    if (magic == kGuideStoreV1 && len == sizeof(GuideStoreV1))
    {
        GuideStoreV1 v;
        std::memcpy(&v, blob, sizeof(v));
        out.set                    = v.set;
        out.pos[kGuidePosEyepiece] = GuidePosCal{v.cal, v.cal.valid && scaleNow > 0 ? static_cast<float>(scaleNow) : 0, 0};
        return GuideLoad::Migrated;
    }
    return GuideLoad::None;
}

GuidePosMeta guideMetaOf(const GuidePosCal &p, double decMade)
{
    GuidePosMeta m{};
    m.dec = guideAngleKnown(decMade) ? static_cast<float>(decMade) : kGuideAngleNone;
    m.utc = p.utc;
    m.raX = p.cal.raX;
    return m;
}

GuideMeta guideMetaLoad(const void *blob, size_t len, const GuideStore &store)
{
    GuideMeta m{};
    if (blob && len == sizeof(m))
        std::memcpy(&m, blob, sizeof(m));
    if (m.magic != kGuideMetaMagic)
        m = GuideMeta{};
    for (int i = 0; i < 2; ++i)
    {
        const GuidePosCal &p = store.pos[i];
        // NaN never matches either (a == compare): unknown
        if (!p.cal.valid || m.pos[i].utc != p.utc || !(m.pos[i].raX == p.cal.raX))
            m.pos[i] = guideMetaOf(p, kGuideAngleNone);
        else
        {
            if (!guideAngleKnown(m.pos[i].dec))
                m.pos[i].dec = kGuideAngleNone;
            if (!guideAngleKnown(m.pos[i].rot))
                m.pos[i].rot = kGuideAngleNone;
        }
    }
    return m;
}

// ---- Automatic guiding ----

const char *guideAutoName(GuideAutoState s)
{
    switch (s)
    {
        case GuideAutoState::Off:
            return "off";
        case GuideAutoState::Calibrating:
            return "calibrating";
        case GuideAutoState::NoCamera:
            return "nocamera";
        case GuideAutoState::NoCal:
            return "nocal";
        case GuideAutoState::Waiting:
            return "waiting";
        case GuideAutoState::Paused:
            return "paused";
        case GuideAutoState::NoSession:
            return "nosession";
        case GuideAutoState::Live:
            return "live";
        case GuideAutoState::Busy:
            return "paused";  // reason "busy"
        case GuideAutoState::Failed:
            return "failed";
        default:
            return "guiding";
    }
}

void GuideAuto::command(GuideCmd c, uint32_t nowMs)
{
    switch (c)
    {
        case GuideCmd::None:
            return;
        case GuideCmd::TrackOn:  // ends a stop wait at the next Tracking reply (its poll after this)
            if (hold_ == Hold::Stop)
            {
                offSeen_ = true;
                eventMs_ = nowMs;
            }
            return;
        case GuideCmd::Pause:
            if (hold_ != Hold::Stop)
                hold_ = Hold::Pause;  // a move while waiting for tracking leaves the wait as it is
            eventMs_  = nowMs;
            settling_ = false;
            return;
        default:
            hold_     = Hold::Stop;
            why_      = c == GuideCmd::Park       ? "park"
                        : c == GuideCmd::Home     ? "home"
                        : c == GuideCmd::TrackOff ? "tracking-off"
                                                  : "stop";
            eventMs_  = nowMs;
            offSeen_  = false;
            settling_ = false;
            return;
    }
}

void GuideAuto::mount(XuMount m, uint32_t sentMs, uint32_t nowMs, bool nudging)
{
    const bool fresh = static_cast<int32_t>(sentMs - eventMs_) > 0;  // its poll went out after the hold's last event
    switch (m)
    {
        case XuMount::Unknown:  // no reply: nothing is known of the mount (pulses are refused too)
            if (hold_ != Hold::Stop)
            {
                hold_    = Hold::Stop;
                why_     = "nomount";
                eventMs_ = nowMs;
                offSeen_ = true;  // a reply that shows Tracking ends it
            }
            settling_ = false;
            return;
        case XuMount::Lcd:  // as Moving: guiding pauses and comes back after the settle time, also during a nudge
        case XuMount::Moving:
            if (nudging && m == XuMount::Moving)
                return;  // the guider's own ALT/AZ nudge (the LCD's move is never ours)
            if (hold_ == Hold::Stop)
                offSeen_ = offSeen_ || fresh;  // homing, a GoTo after the STOP: not tracking meanwhile
            else
            {
                if (hold_ == Hold::None)
                    eventMs_ = sentMs;
                hold_ = Hold::Pause;
            }
            settling_ = false;
            return;
        case XuMount::Idle:
            if (hold_ != Hold::Stop)  // tracking went off without a client command: the LCD's STOP
            {
                hold_    = Hold::Stop;
                why_     = "tracking-off";
                eventMs_ = sentMs;
                offSeen_ = true;
            }
            else if (fresh)
                offSeen_ = true;
            settling_ = false;
            return;
        case XuMount::Tracking:
            if (hold_ == Hold::None || !fresh || (hold_ == Hold::Stop && !offSeen_))
                return;
            hold_       = Hold::None;
            settling_   = true;
            settleFrom_ = nowMs;
            return;
    }
}

void GuideAuto::failed(const char *error)
{
    fail_ = error;
}

bool GuideAuto::decide(const GuideAutoIn &in, uint32_t nowMs, uint32_t settleMs)
{
    if (settling_ && nowMs - settleFrom_ >= settleMs)
        settling_ = false;
    const bool busy = in.busy || in.bench;  // a sky test is shot unguided: held as another job's run
    const bool held = busy || (in.finder && in.live);
    if (held_ && !held)
    {
        settling_   = true;  // the job or Live ended: settle before the run comes back (the holds still need tracking)
        settleFrom_ = nowMs;
    }
    held_     = held;
    calStale_ = !in.cal && in.calStale;
    GuideAutoState s;
    if (!in.on)
        s = GuideAutoState::Off;
    else if (in.calibrating)
        s = GuideAutoState::Calibrating;
    else if (!in.camera)
        s = GuideAutoState::NoCamera;
    else if (!in.cal)
        s = GuideAutoState::NoCal;
    else if (hold_ == Hold::Stop)
        s = GuideAutoState::Waiting;
    else if (hold_ == Hold::Pause || settling_)
        s = GuideAutoState::Paused;
    else if (!in.finder && !in.session && !in.keep)
        s = GuideAutoState::NoSession;
    else if (in.finder && in.live)
        s = GuideAutoState::Live;
    else if (busy)
        s = GuideAutoState::Busy;
    else if (fail_)
        s = GuideAutoState::Failed;
    else
        s = GuideAutoState::Guiding;
    if (s != GuideAutoState::Failed)
        fail_ = nullptr;  // interrupted: the next chance starts a new run
    st_ = s;
    return s == GuideAutoState::Guiding;
}

bool guideKeepLoop(bool loopOn, bool finder, bool busy, bool live, GuideAutoState st)
{
    return loopOn && finder && !busy && !live && (st == GuideAutoState::Paused || st == GuideAutoState::Guiding);
}

const char *GuideAuto::reason() const
{
    switch (st_)
    {
        case GuideAutoState::Waiting:
            return why_;
        case GuideAutoState::Paused:
            return hold_ == Hold::Pause ? "moving" : "settling";
        case GuideAutoState::Busy:
            return "busy";
        case GuideAutoState::Failed:
            return fail_ ? fail_ : "";
        case GuideAutoState::NoCal:
            return calStale_ ? "scale" : "";
        default:
            return "";
    }
}

// ---- API ----

GuideRequest parseGuidePost(const char *body, size_t n)
{
    GuideRequest r{};
    const GuideRequest bad{};
    bool cal = false, calF = false, start = false, startF = false, stop = false, stopF = false, timeF = false;
    char source[12] = "", mode[8] = "", time[20] = "";
    bool srcF = false, modeF = false, expF = false, gainF = false;
    double exp = 0, aRa = 0, aDec = 0, minPx = 0;
    long gain = 0, maxMs = 0, settle = 0;
    if (!jsonFlatBool(body, n, "calibrate", cal, calF) || !jsonFlatBool(body, n, "start", start, startF) ||
        !jsonFlatBool(body, n, "stop", stop, stopF) || !jsonFlatString(body, n, "source", source, sizeof(source), srcF) ||
        !jsonFlatString(body, n, "decMode", mode, sizeof(mode), modeF) ||
        !jsonFlatDecimal(body, n, "exp", exp, expF) || !jsonFlatInt(body, n, "gain", gain, gainF) ||
        !jsonFlatDecimal(body, n, "aggrRa", aRa, r.hasAggrRa) || !jsonFlatDecimal(body, n, "aggrDec", aDec, r.hasAggrDec) ||
        !jsonFlatDecimal(body, n, "minPx", minPx, r.hasMinPx) || !jsonFlatInt(body, n, "maxMs", maxMs, r.hasMaxMs) ||
        !jsonFlatBool(body, n, "polarFix", r.polarFix, r.hasPolarFix) ||
        !jsonFlatBool(body, n, "auto", r.autoOn, r.hasAuto) || !jsonFlatInt(body, n, "settle", settle, r.hasSettle) ||
        !jsonFlatBool(body, n, "centreGoto", r.centreGoto, r.hasCentre) ||
        !jsonFlatString(body, n, "time", time, sizeof(time), timeF))
        return bad;
    r.hasDecMode = modeF;
    if ((calF && !cal) || (startF && !start) || (stopF && !stop))
        return bad;
    const int ops  = calF + startF + stopF;
    const int prefs = r.hasAuto + r.hasSettle + r.hasCentre;
    const int sets  = r.hasAggrRa + r.hasAggrDec + r.hasMinPx + r.hasMaxMs + r.hasDecMode + r.hasPolarFix + prefs;
    if (ops > 1 || (ops == 1 && sets > 0) || (ops == 0 && sets + expF + gainF == 0))
        return bad;
    if ((expF && !(exp >= cfg::kGuideExpMin && exp <= cfg::kGuideExpMax)) ||
        (gainF && !(gain >= 1 && gain <= kSessionGainMax)))
        return bad;
    if (timeF)  // the calibration's date: the phone's UTC, refused when its clock was never set
    {
        r.utc = nights::phoneUtc(time);
        if (!calF || r.utc == 0)
            return bad;
    }
    r.hasExp  = expF;  // alone: the guide loop's exposure and gain (GuidePrefs); with calibrate: that run's
    r.hasGain = gainF;
    if (ops == 0)
    {
        if (srcF || (r.hasSettle && !(settle >= cfg::kGuideAutoSettleMinS && settle <= cfg::kGuideAutoSettleMaxS)))
            return bad;
        r.exp     = expF ? exp : r.exp;
        r.gain    = gainF ? static_cast<int>(gain) : r.gain;
        r.settleS = static_cast<int>(settle);
        if ((r.hasAggrRa && !(aRa >= 0 && aRa <= 1)) || (r.hasAggrDec && !(aDec >= 0 && aDec <= 1)) ||
            (r.hasMinPx && !(minPx >= 0 && minPx <= 10)) ||
            (r.hasMaxMs && !(maxMs >= cfg::kGuideMinPulseMs && maxMs <= kGuidePulseMax)))
            return bad;
        r.set.aggrRa  = static_cast<float>(aRa);
        r.set.aggrDec = static_cast<float>(aDec);
        r.set.minPx   = static_cast<float>(minPx);
        r.set.maxMs   = static_cast<int>(maxMs);
        if (modeF)
        {
            if (std::strcmp(mode, "auto") == 0)
                r.set.decMode = DecMode::Auto;
            else if (std::strcmp(mode, "north") == 0)
                r.set.decMode = DecMode::North;
            else if (std::strcmp(mode, "south") == 0)
                r.set.decMode = DecMode::South;
            else
                return bad;
        }
        r.op = GuideOp::Set;
        return r;
    }
    if (stopF)
    {
        if (srcF || expF || gainF)
            return bad;
        r.op = GuideOp::Stop;
        return r;
    }
    if (srcF)
    {
        if (calF)
            return bad;  // calibration always uses Iris's own exposures
        if (std::strcmp(source, "loop") == 0)
            r.source = GuideSource::Loop;
        else if (std::strcmp(source, "session") == 0)
            r.source = GuideSource::Session;
        else
            return bad;
    }
    if (expF)
        r.exp = exp;
    if (gainF)
        r.gain = static_cast<int>(gain);
    r.op = calF ? GuideOp::Calibrate : GuideOp::Start;
    return r;
}

void guideApply(const GuideRequest &r, GuideSettings &s)
{
    if (r.hasAggrRa)
        s.aggrRa = r.set.aggrRa;
    if (r.hasAggrDec)
        s.aggrDec = r.set.aggrDec;
    if (r.hasMinPx)
        s.minPx = r.set.minPx;
    if (r.hasMaxMs)
        s.maxMs = r.set.maxMs;
    if (r.hasDecMode)
        s.decMode = r.set.decMode;
}

void guideApplyPrefs(const GuideRequest &r, GuidePrefs &p)
{
    if (r.hasExp)
        p.loopExp = static_cast<float>(r.exp);
    if (r.hasGain)
        p.loopGain = static_cast<uint8_t>(r.gain);
    if (r.hasSettle)
        p.settleS = static_cast<uint8_t>(r.settleS);
    if (r.hasAuto)
        p.autoOn = r.autoOn;
    if (r.hasCentre)
        p.centreGoto = r.centreGoto;
}

bool guideStatusJson(const Guider &g, char *out, size_t cap, const GuideInfo *info)
{
    if (cap == 0)
        return false;
    Out o{out, cap};
    const GuideCal &c = g.cal;
    o.f("{\"state\":\"%s\",\"source\":\"%s\",\"calibrated\":%s,\"angle\":%.1f,\"rateRa\":%.2f,\"rateDec\":%.2f,"
        "\"backlash\":%.0f,\"scale\":%.2f,\"calScale\":%.2f,\"step\":%d,\"last\":",
        guideStateName(g.state()), g.source() == GuideSource::Session ? "session" : "loop", c.valid ? "true" : "false",
        fin(c.valid ? guideAngle(c) : 0), fin(c.valid ? guideRateRa(c) : 0), fin(c.valid ? guideRateDec(c) : 0),
        fin(c.backlashMs), fin(g.scale()), fin(guideScale(c)), g.calStep());
    if (g.hasLast())
        o.f("{\"dx\":%.2f,\"dy\":%.2f,\"raMs\":%d,\"decMs\":%d,\"stars\":%d}", fin(g.lastDx()), fin(g.lastDy()),
            g.lastPulse().raMs, g.lastPulse().decMs, g.lastStars());
    else
        o.f("null");
    float ra, dec, total;
    g.rms(ra, dec, total);
    o.f(",\"rms\":{\"ra\":%.2f,\"dec\":%.2f,\"total\":%.2f},\"history\":[", fin(ra), fin(dec), fin(total));
    for (int i = 0; i < g.historyCount(); ++i)
    {
        float r, d;
        g.history(i, r, d);
        o.f("%s[%.2f,%.2f]", i ? "," : "", fin(r), fin(d));
    }
    const GuideSettings &s = g.set;
    o.f("],\"period\":%.1f,\"set\":{\"aggrRa\":%.2f,\"aggrDec\":%.2f,\"minPx\":%.2f,\"maxMs\":%d,\"decMode\":\"%s\",\"polarFix\":%s",
        fin(g.historyPeriodS()), fin(s.aggrRa), fin(s.aggrDec), fin(s.minPx), s.maxMs,
        s.decMode == DecMode::North ? "north" : s.decMode == DecMode::South ? "south" : "auto",
        g.polarFix ? "true" : "false");
    if (info)
    {
        const GuidePrefs &p = info->prefs;
        o.f(",\"exp\":%.1f,\"gain\":%d,\"auto\":%s,\"settle\":%d,\"centreGoto\":%s", fin(p.loopExp), p.loopGain,
            p.autoOn ? "true" : "false", p.settleS, p.centreGoto ? "true" : "false");
    }
    o.f("}");
    const PolarError ln = g.lastNudge();
    o.f(",\"drift\":{\"state\":\"%s\",\"samples\":%d,\"windowS\":%lu,\"rate\":%.3f,\"ha\":%.1f,\"nudges\":%d,"
        "\"used\":%.1f,\"lastAlt\":%.2f,\"lastAz\":%.2f}",
        g.driftState(), g.fit().n, static_cast<unsigned long>(g.windowMs() / 1000), fin(g.lastRate() * 60),
        fin(g.lastHa()), g.nudges(), fin(g.nightUsed()), fin(ln.alt), fin(ln.az));
    if (info)
    {
        o.f(",\"mountHint\":\"%s\",\"auto\":{\"state\":\"%s\",\"reason\":\"%s\"},\"position\":\"%s\",\"cals\":{",
            info->mountHint, guideAutoName(info->state), info->reason ? info->reason : "",
            info->finder ? "finder" : "eyepiece");
        for (int i = 0; i < 2; ++i)
        {
            const GuidePosCal &pc = info->cal[i];
            char date[24]         = "";
            if (pc.cal.valid && !nights::isoOf(pc.utc, date, sizeof(date)))
                date[0] = '\0';  // not known (a migrated calibration, no clock)
            o.f("%s\"%s\":{\"present\":%s,\"date\":\"%s\",\"scale\":%.3f,\"dec\":", i ? "," : "",
                i ? "finder" : "eyepiece", pc.cal.valid ? "true" : "false", date, fin(pc.cal.valid ? pc.scale : 0));
            if (pc.cal.valid && guideAngleKnown(info->meta[i].dec))
                o.f("%.1f", info->meta[i].dec);
            else
                o.f("null");
            o.f(",\"rotated\":%s}", pc.cal.valid && info->rotated[i] ? "true" : "false");
        }
        o.f("}");
    }
    if (g.error())
        o.f(",\"error\":\"%s\"", g.error());
    o.f("}");
    return o.ok;
}
}  // namespace iris
