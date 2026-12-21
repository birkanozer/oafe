#include "core/Solve.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "BridgeConfig.hpp"
#include "core/JsonLite.hpp"
#include "core/ReplyShape.hpp"
#include "core/Session.hpp"
#include "core/Stack.hpp"

namespace bridge
{
namespace
{
constexpr double kPi  = 3.14159265358979323846;
constexpr double kD2R = kPi / 180;
constexpr double kR2D = 180 / kPi;

double norm360(double d)
{
    d = std::fmod(d, 360.0);
    return d < 0 ? d + 360 : d;
}

struct V3
{
    double x, y, z;
};
V3 vecOf(RaDec p)
{
    const double a = p.ra * kD2R, d = p.dec * kD2R;
    return {std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d)};
}
RaDec raDecOf(V3 v)
{
    const double r = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {norm360(std::atan2(v.y, v.x) * kR2D), std::asin(std::fmax(-1.0, std::fmin(1.0, v.z / r))) * kR2D};
}
V3 rotZ(V3 v, double a)  // active rotation by a (deg) about z
{
    const double c = std::cos(a * kD2R), s = std::sin(a * kD2R);
    return {c * v.x - s * v.y, s * v.x + c * v.y, v.z};
}
V3 rotYneg(V3 v, double t)  // active rotation by -t about y (astro.js's theta step)
{
    const double c = std::cos(t * kD2R), s = std::sin(t * kD2R);
    return {c * v.x - s * v.z, v.y, s * v.x + c * v.z};
}
void precessAngles(double jd, double &zeta, double &z, double &th)
{
    const double t = (jd - 2451545) / 36525;
    zeta = (2306.2181 * t + 0.30188 * t * t + 0.017998 * t * t * t) / 3600;
    z    = (2306.2181 * t + 1.09468 * t * t + 0.018203 * t * t * t) / 3600;
    th   = (2004.3109 * t - 0.42665 * t * t - 0.041833 * t * t * t) / 3600;
}

long daysFromCivil(long y, long m, long d)  // days since 1970-01-01 (proleptic Gregorian)
{
    y -= m <= 2;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

bool digits(const char *p, int n, long &out)
{
    out = 0;
    for (int i = 0; i < n; ++i)
    {
        if (p[i] < '0' || p[i] > '9')
            return false;
        out = out * 10 + (p[i] - '0');
    }
    return true;
}

// Whole units, minutes and seconds of a non-negative value, rounded to the second (astro.js sexa).
void sexa(double v, long &u, long &m, long &s)
{
    long t = std::lround(v * 3600);
    u      = t / 3600;
    t -= u * 3600;
    m = t / 60;
    s = t % 60;
}
}  // namespace

// ---------------------------------------------------------------- sky math
bool solveJd(const char *c, double &jd)
{
    long y, mo, d, h, mi, s;
    if (!c || std::strlen(c) != 16 || c[8] != 'T' || c[15] != 'Z' || !digits(c, 4, y) || !digits(c + 4, 2, mo) ||
        !digits(c + 6, 2, d) || !digits(c + 9, 2, h) || !digits(c + 11, 2, mi) || !digits(c + 13, 2, s) || mo < 1 ||
        mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60)
        return false;
    jd = 2440587.5 + static_cast<double>(daysFromCivil(y, mo, d)) + (h * 3600 + mi * 60 + s) / 86400.0;
    return true;
}

RaDec precessFromJ2000(RaDec p, double jd)
{
    double zeta, z, th;
    precessAngles(jd, zeta, z, th);
    return raDecOf(rotZ(rotYneg(rotZ(vecOf(p), zeta), th), z));
}

RaDec precessToJ2000(RaDec p, double jd)
{
    double zeta, z, th;
    precessAngles(jd, zeta, z, th);
    return raDecOf(rotZ(rotYneg(rotZ(vecOf(p), -z), -th), -zeta));
}

double gmstDeg(double jd)
{
    const double d = jd - 2451545.0, t = d / 36525;
    return norm360(280.46061837 + 360.98564736629 * d + 0.000387933 * t * t - t * t * t / 38710000);
}

double skySeparation(RaDec a, RaDec b)
{
    const V3 u = vecOf(a), v = vecOf(b);
    const double cx = u.y * v.z - u.z * v.y, cy = u.z * v.x - u.x * v.z, cz = u.x * v.y - u.y * v.x;
    return std::atan2(std::sqrt(cx * cx + cy * cy + cz * cz), u.x * v.x + u.y * v.y + u.z * v.z) * kR2D;
}

// ---------------------------------------------------------------- LX200 text
namespace
{
// Unsigned integer of 1..maxDigits digits at p[i]; advances i.
bool uint(const char *p, size_t n, size_t &i, int maxDigits, long &out)
{
    const size_t s = i;
    out            = 0;
    while (i < n && p[i] >= '0' && p[i] <= '9' && static_cast<int>(i - s) < maxDigits)
        out = out * 10 + (p[i++] - '0');
    return i > s;
}
bool endOk(const char *p, size_t n, size_t i)
{
    return i == n || (i + 1 == n && p[i] == '#');
}
}  // namespace

bool lxParseRa(const char *p, size_t n, double &raDeg)
{
    size_t i = 0;
    long h, m, s = 0;
    if (!uint(p, n, i, 2, h) || i >= n || p[i++] != ':' || !uint(p, n, i, 2, m) || h > 23 || m > 59)
        return false;
    double sec = 0;
    if (i < n && p[i] == ':')
    {
        ++i;
        if (!uint(p, n, i, 2, s) || s > 59)
            return false;
        sec = static_cast<double>(s);
    }
    else if (i < n && p[i] == '.')
    {
        ++i;
        long t;
        if (!uint(p, n, i, 1, t))
            return false;
        sec = t * 6.0;
    }
    if (!endOk(p, n, i))
        return false;
    raDeg = (h + m / 60.0 + sec / 3600.0) * 15.0;
    return true;
}

bool lxParseDec(const char *p, size_t n, double &decDeg)
{
    size_t i  = 0;
    double sg = 1;
    if (i < n && (p[i] == '+' || p[i] == '-'))
        sg = p[i++] == '-' ? -1 : 1;
    long d, m, s = 0;
    if (!uint(p, n, i, 3, d) || i >= n)
        return false;
    const unsigned char sep = static_cast<unsigned char>(p[i++]);
    if (sep != '*' && sep != ':' && sep != 0xDF && sep != ' ')
        return false;
    if (!uint(p, n, i, 2, m) || m > 59)
        return false;
    if (i < n && (p[i] == '\'' || p[i] == ':'))
    {
        ++i;
        if (!uint(p, n, i, 2, s) || s > 59)
            return false;
    }
    const double v = d + m / 60.0 + s / 3600.0;
    if (!endOk(p, n, i) || v > 90)
        return false;
    decDeg = sg * v;
    return true;
}

void fmtRaText(double raDeg, char *out)
{
    long h, m, s;
    sexa(norm360(raDeg) / 15, h, m, s);
    char b[40];
    std::snprintf(b, sizeof(b), "%02d:%02d:%02d", static_cast<int>(h % 24), static_cast<int>(m), static_cast<int>(s));
    std::memcpy(out, b, 8);
    out[8] = 0;
}

void fmtDecText(double decDeg, char sep, char *out)
{
    long d, m, s;
    sexa(std::fmin(90.0, std::fabs(decDeg)), d, m, s);
    char b[40];
    std::snprintf(b, sizeof(b), "%c%02d%c%02d:%02d", decDeg < 0 ? '-' : '+', static_cast<int>(d), sep, static_cast<int>(m),
                  static_cast<int>(s));
    std::memcpy(out, b, 9);
    out[9] = 0;
}

size_t lxBuildSr(double raDeg, char *out, size_t cap)
{
    char t[9];
    fmtRaText(raDeg, t);
    const int n = std::snprintf(out, cap, ":Sr%s#", t);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t lxBuildSd(double decDeg, char *out, size_t cap)
{
    char t[10];
    fmtDecText(decDeg, '*', t);
    const int n = std::snprintf(out, cap, ":Sd%s#", t);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t lxBuildHomeFix(double raDeg, double decDeg, char *out, size_t cap)
{
    const long ra  = std::lround(raDeg * 240.0) % 86400;  // seconds of time
    const long dec = std::lround(std::fmax(-90.0, std::fmin(90.0, decDeg)) * 3600.0);
    const int n    = std::snprintf(out, cap, ":XHS%ld,%ld#", ra < 0 ? ra + 86400 : ra, dec);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

const char *homeFixVerdict(const char *reply, size_t n)
{
    if (n < 3 || reply[1] != ',' || reply[n - 1] != '#')
        return "nohome";
    switch (reply[0])
    {
    case '1': return nullptr;
    case '0': return "homerefused";
    case '2': return "homefar";
    case '3': return "homepole";
    case '4': return "homebig";
    case '5': return "homeside";
    case '6': return "hometrack";
    default: return "nohome";
    }
}

bool homeFixShifts(const char *reply, size_t n, double &raArcmin, double &decArcmin)
{
    char buf[32];
    if (n < 6 || n >= sizeof(buf) || homeFixVerdict(reply, n) != nullptr)
        return false;
    std::memcpy(buf, reply + 2, n - 3);  // between "1," and '#'
    buf[n - 3] = '\0';
    char *end   = nullptr;
    const long ra = std::strtol(buf, &end, 10);
    if (end == buf || *end != ',')
        return false;
    char *d        = end + 1;
    const long dec = std::strtol(d, &end, 10);
    if (end == d || *end != '\0')
        return false;
    raArcmin  = static_cast<double>(ra);
    decArcmin = static_cast<double>(dec);
    return true;
}

bool lxParseStepsPerDeg(const char *p, size_t n, double &spd)
{
    char buf[48];
    if (n == 0 || n >= sizeof(buf))
        return false;
    std::memcpy(buf, p, n);
    buf[n]    = '\0';
    char *a   = std::strchr(buf, ',');
    char *b   = a ? std::strchr(a + 1, ',') : nullptr;
    if (!b)
        return false;
    char *end = nullptr;
    spd       = std::strtod(b + 1, &end);
    return end != b + 1 && (*end == ',' || *end == '|' || *end == '#') && std::isfinite(spd) && std::fabs(spd) > 0.01;
}

bool lxParseUiState(const char *p, size_t n, int &state)
{
    if (n < 2 || p[0] < '0' || p[0] > '9' || p[1] != ',')
        return false;
    state = p[0] - '0';
    return true;
}

bool lxParseGx(const char *p, size_t n, long &raSteps, long &trkSteps)
{
    char buf[128];
    if (n == 0 || n >= sizeof(buf) || p[n - 1] != '#')
        return false;
    std::memcpy(buf, p, n);
    buf[n] = '\0';
    const char *f[5];
    int k  = 0;
    for (char *c = buf; *c && k < 5; ++c)
        if (*c == ',')
            f[k++] = c + 1;  // f[i]: the field after the i-th comma
    if (k < 5)
        return false;  // the 5th comma ends the tracking steps
    char *e1 = nullptr, *e2 = nullptr;
    raSteps  = std::strtol(f[1], &e1, 10);
    trkSteps = std::strtol(f[3], &e2, 10);
    return e1 != f[1] && *e1 == ',' && e2 != f[3] && *e2 == ',';
}

bool lxParseTrackingSpeed(const char *p, size_t n, double &v)
{
    char buf[32];
    if (n < 2 || n >= sizeof(buf) || p[n - 1] != '#')
        return false;
    std::memcpy(buf, p, n);
    buf[n]    = '\0';
    char *end = nullptr;
    v         = std::strtod(buf, &end);
    return end != buf && *end == '#' && std::isfinite(v) && v >= 0;
}

// One sign in both hemispheres, as the Drive's core::raRingEnds (m24); the latitude stays in the signature for the callers.
double raAxisHours(long raSteps, double stepsPerDeg, long trkSteps, double trkSpeed, double /*latDeg*/)
{
    const double trk = trkSpeed > 0 ? trkSteps / trkSpeed / 3600 : 0;
    return raSteps / (stepsPerDeg * 15) + trk;
}

bool polarTurnFits(double axisH, double angleDeg, double /*latDeg*/, double limitH, double &use)
{
    for (const double a : {angleDeg, -angleDeg})
        if (std::fabs(axisH + a / 15) <= limitH)
        {
            use = a;
            return std::isfinite(axisH);
        }
    return false;
}

bool syncMountMoved(RaDec atSolve, RaDec now, double elapsedS, double maxArcmin)
{
    const RaDec drifted{norm360(atSolve.ra + 360.98564736629 / 86400 * elapsedS), atSolve.dec};
    const double d = std::fmin(skySeparation(atSolve, now), skySeparation(drifted, now));
    return !(d * 60 <= maxArcmin);
}

const char *polarAltVerdict(bool polarKnown, uint32_t polarRun, bool done, long run, bool az)
{
    if (!polarKnown)
        return "nopolar";
    if (done || run != static_cast<long>(polarRun))
        return az ? "azused" : "altused";
    return nullptr;
}

size_t lxBuildMal(double polarAltArcmin, double maxArcmin, char *out, size_t cap)
{
    const double a = std::fmax(-maxArcmin, std::fmin(maxArcmin, -polarAltArcmin));
    const int w    = std::snprintf(out, cap, ":MAL%.1f#", a);
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}

size_t lxBuildMaz(double polarAzArcmin, double latDeg, double maxArcmin, char *out, size_t cap)
{
    const double c = std::cos(std::fabs(latDeg) * kD2R);
    if (!(c > std::cos(89 * kD2R)))
        return 0;
    const double a = std::fmax(-maxArcmin, std::fmin(maxArcmin, -kMazRightSign * polarAzArcmin / c));
    const int w    = std::snprintf(out, cap, ":MAZ%.1f#", a);
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}

namespace
{
// A 0..255 counter field (1-3 digits): its value, -1 when absent, malformed or over 255.
int count255(const char *f, size_t len)
{
    if (len < 1 || len > 3)
        return -1;
    int v = 0;
    for (size_t i = 0; i < len; ++i)
    {
        if (f[i] < '0' || f[i] > '9')
            return -1;
        v = v * 10 + (f[i] - '0');
    }
    return v <= 255 ? v : -1;
}
}  // namespace

bool lxParseXuMotors(const char *reply, size_t n, XuMotors &out)
{
    // Fields 1 (state), 8 (axisFaults), 9 (fitted), 14 (limit refusals), 16 (site set), 17 (setup lock), 18 (pmEpoch),
    // 19 (STOP count), 20 (the saved-network list held), 21 (an LCD move runs), 22 (the LCD-move starts); the 5-character
    // ones in axis-id order RA, DEC, AZ, Focus, ALT. Later fields are not read.
    const char *f[22];
    size_t len[22];
    size_t k = 0, start = 0;
    for (size_t i = 0; i <= n && k < 22; ++i)
        if (i == n || reply[i] == ',' || reply[i] == '#')
        {
            f[k]   = reply + start;
            len[k] = i - start;
            ++k;
            start = i + 1;
            if (i < n && reply[i] == '#')
                break;
        }
    if (k < 9 || len[0] != 1 || f[0][0] < '0' || f[0][0] > '9' || len[7] != 5 || len[8] != 5)
        return false;
    out.state   = f[0][0] - '0';
    out.azOk    = f[8][2] == '1' && f[7][2] == '0';
    out.altOk   = f[8][4] == '1' && f[7][4] == '0';
    out.clock   = len[1] == 1 && f[1][0] == '1' && len[2] == 1 && f[2][0] == '1';
    out.refused = k >= 14 && len[13] == 1 && f[13][0] >= '0' && f[13][0] <= '9' ? f[13][0] - '0' : -1;
    out.lock    = k >= 17 && len[16] == 1 ? f[16][0] : 0;
    out.pmEpoch = -1;
    if (k >= 18 && len[17] >= 1 && len[17] <= 5)
    {
        long e = 0;
        size_t i = 0;
        while (i < len[17] && f[17][i] >= '0' && f[17][i] <= '9')
            e = e * 10 + (f[17][i++] - '0');
        out.pmEpoch = i == len[17] && e <= 65535 ? e : -1;
    }
    out.stops   = k >= 19 ? count255(f[18], len[18]) : -1;
    out.lcdn    = k >= 22 ? count255(f[21], len[21]) : -1;
    out.siteSet = k >= 16 && len[15] == 1 && (f[15][0] == '0' || f[15][0] == '1') ? f[15][0] - '0' : -1;
    out.nets    = -2;
    if (k >= 20 && len[19] == 1 && f[19][0] == '-')
        out.nets = -1;
    else if (k >= 20 && len[19] == 3 && f[19][0] >= '0' && f[19][0] <= '9' && f[19][1] >= '0' && f[19][1] <= '9' && f[19][2] >= '0' &&
             f[19][2] <= '9')
        out.nets = (f[19][0] - '0') * 100 + (f[19][1] - '0') * 10 + (f[19][2] - '0');
    out.lcd = k >= 21 && len[20] == 1 && f[20][0] == '1';
    return true;
}

bool lxXuLcd(const char *reply, size_t n)
{
    XuMotors x{};
    return reply && lxParseXuMotors(reply, n, x) && x.lcd;
}

const char *lxRefusalReason(const char *why, bool taken)
{
    return taken ? "lcd" : why;
}

bool lxHaltOwed(const char *why)
{
    return std::strcmp(why, "lcd") != 0;
}

const char *lxLockVerdict(char lock)
{
    switch (lock)
    {
    case 'c': return "noclock";  // the existing token: the polar ALT/AZ gate says the same
    case 's': return "locksite";
    case 'h': return "lockhome";
    default: return nullptr;
    }
}

int lxLimitRefusals(int before, int after)
{
    return before < 0 || after < 0 ? -1 : (after - before + 10) % 10;
}

const char *altAzLimitVerdict(int refused)
{
    return refused > 0 ? "altazlimit" : nullptr;
}

bool lxParseCompactHms(const char *reply, size_t n, double &deg)
{
    if (n < 6 || (n > 6 && reply[6] != '#'))
        return false;
    for (int i = 0; i < 6; ++i)
        if (reply[i] < '0' || reply[i] > '9')
            return false;
    const int h = (reply[0] - '0') * 10 + reply[1] - '0', m = (reply[2] - '0') * 10 + reply[3] - '0',
              s = (reply[4] - '0') * 10 + reply[5] - '0';
    if (h > 23 || m > 59 || s > 59)
        return false;
    deg = (h + m / 60.0 + s / 3600.0) * 15;
    return true;
}

const char *altAzGate(const XuMotors &xu, const AltAzAsk &ask, bool moved)
{
    if (moved)
        return "moved";
    if (xu.lcd)
        return "lcd";
    if ((ask.alt && !xu.altOk) || (ask.az && !xu.azOk))
        return "nomotor";
    if (ask.clock && !xu.clock)
        return "noclock";
    if (ask.tracking && xu.state == 0)
        return ask.wasTracking ? "stopped" : "notracking";
    if (xu.state != 1 && !(xu.state == 0 && !ask.tracking))
        return "busy";
    return nullptr;
}

const char *alignMoveGate(bool read, int state, bool moved, bool lcd)
{
    if (moved)
        return "moved";
    if (!read)
        return "nomount";
    if (lcd)
        return "lcd";
    return state == 1 ? nullptr : state == 0 ? "trackoff" : "busy";
}

MoveWaitStep MoveWait::step(bool read, int state, uint32_t elapsedMs)
{
    if (elapsedMs > timeoutMs)
        return MoveWaitStep::Timeout;
    if (!read)
        return MoveWaitStep::Wait;
    off = before == 1 && state == 0 ? off + 1 : 0;
    if (off >= 2)  // twice: never one read in the instant a move hands back to tracking
        return MoveWaitStep::Stopped;
    const bool same = off == 0 && (before < 0 ? state == 0 || state == 1 : state == before);
    still           = same && elapsedMs > 1500 ? still + 1 : 0;
    return still >= 2 ? MoveWaitStep::Done : MoveWaitStep::Wait;
}

// ---------------------------------------------------------------- catalog file
namespace
{
uint32_t le32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
float lef(const uint8_t *p)
{
    const uint32_t u = le32(p);
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
}  // namespace

bool catParseHeader(const uint8_t *p, size_t n, CatFile &out)
{
    if (n < kCatHeaderBytes || std::memcmp(p, "OAESTAR1", 8) != 0 || le32(p + 8) != 1)
        return false;
    CatFile f{le32(p + 12), le32(p + 16), le32(p + 20), lef(p + 24), lef(p + 28)};
    if (f.stars == 0 || f.bands == 0 || f.bands > 3600 || f.tiles < f.bands || f.tiles > 1000000 ||
        !(f.bandDeg > 0) || std::fabs(f.bands * f.bandDeg - 180.0f) > 0.01f)
        return false;
    out = f;
    return true;
}

size_t catBandsOffset()
{
    return kCatHeaderBytes;
}
size_t catStartsOffset(const CatFile &f)
{
    return kCatHeaderBytes + 8u * f.bands;
}
size_t catStarsOffset(const CatFile &f)
{
    return catStartsOffset(f) + 4u * (f.tiles + 1);
}

int catConeTiles(const CatFile &f, const CatBand *bands, RaDec c, double r, CatTile *out, int max)
{
    int n = 0;
    const bool pole = c.dec + r >= 89.999 || c.dec - r <= -89.999;
    const double half = pole ? 180.0 : std::asin(std::fmin(1.0, std::sin(r * kD2R) / std::cos(c.dec * kD2R))) * kR2D;
    for (uint32_t b = 0; b < f.bands; ++b)
    {
        const double d0 = -90.0 + b * f.bandDeg, d1 = d0 + f.bandDeg;
        if (d1 < c.dec - r || d0 > c.dec + r)
            continue;
        const uint32_t cells = bands[b].cells;
        const double w       = 360.0 / cells;
        long lo = 0, hi = static_cast<long>(cells) - 1;
        if (half < 180.0)
        {
            lo = static_cast<long>(std::floor((c.ra - half) / w));
            hi = static_cast<long>(std::floor((c.ra + half) / w));
            if (hi - lo + 1 >= static_cast<long>(cells))
            {
                lo = 0;
                hi = static_cast<long>(cells) - 1;
            }
        }
        for (long k = lo; k <= hi; ++k)
        {
            const uint32_t cell = static_cast<uint32_t>(((k % static_cast<long>(cells)) + cells) % cells);
            if (n >= max)
                return -1;
            out[n++] = {bands[b].first + cell, static_cast<uint16_t>(b), static_cast<uint16_t>(cell)};
        }
    }
    return n;
}

CatStar catDecode(const CatFile &f, const CatBand *bands, const CatTile &t, const uint8_t *rec)
{
    const double w  = 360.0 / bands[t.band].cells;
    const double x  = (rec[0] | (rec[1] << 8)) / 65535.0;
    const double y  = (rec[2] | (rec[3] << 8)) / 65535.0;
    const int16_t m = static_cast<int16_t>(rec[4] | (rec[5] << 8));
    const int16_t c = static_cast<int16_t>(rec[6] | (rec[7] << 8));  // BT-VT, mmag; -32768 unknown
    return {static_cast<float>((t.cell + x) * w), static_cast<float>(-90.0 + (t.band + y) * f.bandDeg), m / 1000.0f,
            c == INT16_MIN ? NAN : c / 1000.0f};
}

const char *catWalk(const CatFile &cf, CatRead read, void *ctx, CatBand *bands, uint32_t maxBands, CatTile *tiles,
                    int maxTiles, int &nTiles, uint8_t *io, size_t ioBytes, RaDec c, double r, CatVisit &v)
{
    nTiles = 0;
    if (cf.bands > maxBands || ioBytes < kCatStarBytes)
        return "catalog";
    const uint32_t perRead = static_cast<uint32_t>(ioBytes / 8);  // band entries and star records are 8 bytes each
    for (uint32_t b = 0; b < cf.bands;)
    {
        const uint32_t k = cf.bands - b < perRead ? cf.bands - b : perRead;
        if (!read(ctx, catBandsOffset() + 8ULL * b, io, 8 * k))
            return "catalog";
        for (uint32_t i = 0; i < k; ++i, ++b)
        {
            bands[b] = {le32(io + 8 * i), le32(io + 8 * i + 4)};
            if (bands[b].cells == 0 || bands[b].first + bands[b].cells > cf.tiles)
                return "catalog";
        }
    }
    const int nt = catConeTiles(cf, bands, c, r, tiles, maxTiles);
    if (nt < 0)
        return "tiles";
    nTiles = nt;
    for (int t = 0; t < nt; ++t)
    {
        uint8_t se[8];
        if (!read(ctx, catStartsOffset(cf) + 4ULL * tiles[t].tile, se, 8))
            return "catalog";
        const uint32_t s0 = le32(se), s1 = le32(se + 4);
        if (s0 > s1 || s1 > cf.stars)
            return "catalog";
        const uint32_t cap = v.cap(tiles[t]);
        const uint32_t end = s1 - s0 > cap ? s0 + cap : s1;
        bool more          = true;
        for (uint32_t at = s0; more && at < end;)
        {
            const uint32_t k = end - at < perRead ? end - at : perRead;
            if (!read(ctx, catStarsOffset(cf) + static_cast<uint64_t>(kCatStarBytes) * at, io, kCatStarBytes * k))
                return "catalog";
            for (uint32_t i = 0; more && i < k; ++i)
            {
                const int go = v.star(tiles[t], catDecode(cf, bands, tiles[t], io + kCatStarBytes * i), at + i);
                if (go < 0)
                    return "stop";
                more = go > 0;
            }
            at += k;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------- solver
namespace
{
using cf = std::complex<float>;
using cd = std::complex<double>;

constexpr int kTriStars   = 12;     // image stars the triangles are made of
constexpr int kCatStars   = 16;     // catalog stars per patch
constexpr float kTriTol   = 0.012f; // side ratio tolerance
constexpr float kTriGap   = 0.03f;  // sides closer than this (relative) make the vertex order ambiguous: skipped
constexpr float kTriFlat  = 0.03f;  // |cross| / c^2 under this: too flat to tell the parity
constexpr float kTriMinC  = 0.3f;   // longest side at least this times the field radius
constexpr int kQuickNeed  = 4;      // matches in the patch before the full check
constexpr float kQuickTol = 0.03f;  // quick check radius, times the field radius
constexpr float kSpacing  = 0.65f;  // patch centre spacing, times the patch radius
constexpr double kMatchShare = 0.3; // accepted only with this share of the image stars matched (and minMatch)
constexpr double kRmsShare   = 0.45; // ... and the residuals' rms under this share of the final tolerance

// A frame on the sky: the tangent plane at c, xi to the east, eta to the north (degrees).
struct Frame
{
    V3 c, e, n;
};
Frame frameAt(RaDec p)
{
    const double a = p.ra * kD2R, d = p.dec * kD2R;
    return {{std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d)},
            {-std::sin(a), std::cos(a), 0},
            {-std::sin(d) * std::cos(a), -std::sin(d) * std::sin(a), std::cos(d)}};
}
RaDec deproject(const Frame &f, double xi, double eta)
{
    const double x = xi * kD2R, y = eta * kD2R;
    return raDecOf({f.c.x + x * f.e.x + y * f.n.x, f.c.y + x * f.e.y + y * f.n.y, f.c.z + x * f.e.z + y * f.n.z});
}
struct FrameF
{
    float c[3], e[3], n[3];
};
FrameF toF(const Frame &f)
{
    return {{(float)f.c.x, (float)f.c.y, (float)f.c.z}, {(float)f.e.x, (float)f.e.y, (float)f.e.z},
            {(float)f.n.x, (float)f.n.y, (float)f.n.z}};
}

struct Node
{
    float v[3];  // unit vector
    float gx, gy;  // global tangent plane at the hint, degrees
    float mag;
    int cat;  // index into the caller's catalog
};
bool projF(const FrameF &f, const float *v, float &xi, float &eta)
{
    const float d = v[0] * f.c[0] + v[1] * f.c[1] + v[2] * f.c[2];
    if (d < 0.2f)
        return false;
    xi  = (v[0] * f.e[0] + v[1] * f.e[1] + v[2] * f.e[2]) / d * static_cast<float>(kR2D);
    eta = (v[0] * f.n[0] + v[1] * f.n[1] + v[2] * f.n[2]) / d * static_cast<float>(kR2D);
    return true;
}
bool projD(const Frame &f, const float *v, double &xi, double &eta)
{
    const double x = v[0], y = v[1], z = v[2];
    const double d = x * f.c.x + y * f.c.y + z * f.c.z;
    if (d < 0.2)
        return false;
    xi  = (x * f.e.x + y * f.e.y + z * f.e.z) / d * kR2D;
    eta = (x * f.n.x + y * f.n.y + z * f.n.z) / d * kR2D;
    return true;
}

struct Tri
{
    float u, v;      // b/c, a/c
    float c;         // longest side
    uint8_t k[3];    // vertices opposite the shortest, middle, longest side
    int8_t orient;   // sign of the cross product (vertex order k0 k1 k2)
};
bool makeTri(const float *x, const float *y, int i, int j, int k, float minC, Tri &t)
{
    struct S
    {
        float len;
        int opp;
    } s[3] = {{std::hypot(x[j] - x[k], y[j] - y[k]), i},
              {std::hypot(x[i] - x[k], y[i] - y[k]), j},
              {std::hypot(x[i] - x[j], y[i] - y[j]), k}};
    std::sort(s, s + 3, [](const S &a, const S &b) { return a.len < b.len; });
    const float a = s[0].len, b = s[1].len, c = s[2].len;
    if (c < minC || (b - a) < kTriGap * c || (c - b) < kTriGap * c)
        return false;
    const int p0 = s[0].opp, p1 = s[1].opp, p2 = s[2].opp;
    const float cr = (x[p1] - x[p0]) * (y[p2] - y[p0]) - (y[p1] - y[p0]) * (x[p2] - x[p0]);
    if (std::fabs(cr) < kTriFlat * c * c)
        return false;
    t = {b / c, a / c, c, {static_cast<uint8_t>(p0), static_cast<uint8_t>(p1), static_cast<uint8_t>(p2)},
         static_cast<int8_t>(cr > 0 ? 1 : -1)};
    return true;
}

// makeTri with the side lengths from a table (patch stars: computed once per patch).
template <int N>
bool makeTriD(const float *x, const float *y, const float (&d)[N][N], int i, int j, int k, float minC, Tri &t)
{
    float a = d[j][k], b = d[i][k], c = d[i][j];
    int p0 = i, p1 = j, p2 = k;  // opposite a, b, c
    if (a > b)
    {
        std::swap(a, b);
        std::swap(p0, p1);
    }
    if (b > c)
    {
        std::swap(b, c);
        std::swap(p1, p2);
    }
    if (a > b)
    {
        std::swap(a, b);
        std::swap(p0, p1);
    }
    if (c < minC || (b - a) < kTriGap * c || (c - b) < kTriGap * c)
        return false;
    const float cr = (x[p1] - x[p0]) * (y[p2] - y[p0]) - (y[p1] - y[p0]) * (x[p2] - x[p0]);
    if (std::fabs(cr) < kTriFlat * c * c)
        return false;
    t = {b / c, a / c, c, {static_cast<uint8_t>(p0), static_cast<uint8_t>(p1), static_cast<uint8_t>(p2)},
         static_cast<int8_t>(cr > 0 ? 1 : -1)};
    return true;
}

struct Pair
{
    int img;
    int node;
};

class Solver
{
  public:
    Solver(const SolveStar *img, int nImg, const CatStar *cat, int nCat, RaDec hint, const SolveParams &p)
        : p_(p)
    {
        nI_ = std::min(nImg, kSolveMaxImg);
        for (int i = 0; i < nI_; ++i)
        {
            ix_[i] = img[i].x;
            iy_[i] = img[i].y;
        }
        G_  = frameAt(hint);
        Gf_ = toF(G_);
        const double fmax = p.fieldPx * p.scaleMax / 3600;
        const double cosLim = std::cos(std::fmin(80.0, p.radiusDeg + 1.3 * fmax + 0.2) * kD2R);
        nodes_.reserve(nCat);
        for (int i = 0; i < nCat; ++i)
        {
            const V3 v = vecOf({cat[i].ra, cat[i].dec});
            if (v.x * G_.c.x + v.y * G_.c.y + v.z * G_.c.z < cosLim)
                continue;
            Node nd{{(float)v.x, (float)v.y, (float)v.z}, 0, 0, cat[i].mag, i};
            if (projF(Gf_, nd.v, nd.gx, nd.gy))
                nodes_.push_back(nd);
        }
        std::stable_sort(nodes_.begin(), nodes_.end(), [](const Node &a, const Node &b) { return a.mag < b.mag; });
        // Grid over the global plane; cells keep the brightness order.
        extent_ = static_cast<float>(std::tan(std::fmin(80.0, p.radiusDeg + 1.3 * fmax + 0.2) * kD2R) * kR2D);
        cell_   = std::fmax(0.5f * static_cast<float>(p.fieldPx * p.scaleMin / 3600), 2 * extent_ / 200);
        K_      = static_cast<int>(std::ceil(2 * extent_ / cell_)) + 1;
        start_.assign(static_cast<size_t>(K_) * K_ + 1, 0);
        std::vector<int> cellOf(nodes_.size());
        for (size_t i = 0; i < nodes_.size(); ++i)
        {
            cellOf[i] = cellIndex(nodes_[i].gx, nodes_[i].gy);
            ++start_[cellOf[i] + 1];
        }
        for (size_t c = 1; c < start_.size(); ++c)
            start_[c] += start_[c - 1];
        order_.resize(nodes_.size());
        std::vector<int> fill(start_.begin(), start_.end() - 1);
        for (size_t i = 0; i < nodes_.size(); ++i)
            order_[fill[cellOf[i]]++] = static_cast<int>(i);
        // Image triangles, sorted by u.
        const int nt = std::min(nI_, kTriStars);
        const float minC = kTriMinC * static_cast<float>(p.fieldPx);
        for (int i = 0; i < nt; ++i)
            for (int j = i + 1; j < nt; ++j)
                for (int k = j + 1; k < nt; ++k)
                {
                    Tri t;
                    if (makeTri(ix_, iy_, i, j, k, minC, t))
                        tris_.push_back(t);
                }
        std::sort(tris_.begin(), tris_.end(), [](const Tri &a, const Tri &b) { return a.u < b.u; });
    }

    SolveResult run(bool (*cancel)(void *), void *ctx)
    {
        res_ = SolveResult{};
        if (nI_ < 3 || tris_.empty() || nodes_.size() < 3)
            return res_;
        // Image stars in a grid of quick-check cells.
        fieldF_ = static_cast<float>(p_.fieldPx);
        qCell_  = kQuickTol * fieldF_;
        qW_    = static_cast<int>(2 * p_.fieldPx / qCell_) + 3;
        qHead_.assign(static_cast<size_t>(qW_) * qW_, -1);
        for (int i = 0; i < nI_; ++i)
        {
            const int c = qIndex(ix_[i], iy_[i]);
            qNext_[i]   = qHead_[c];
            qHead_[c]   = i;
        }
        // Scale bands (ratio about 1.4), searched together outward from the hint.
        struct Band
        {
            double lo, hi;
            float rsel, d;
        };
        std::vector<Band> bands;
        double lo = p_.scaleMin;
        const int nb = std::max(1, static_cast<int>(std::ceil(std::log(p_.scaleMax / p_.scaleMin) / std::log(1.4))));
        const double step = std::pow(p_.scaleMax / p_.scaleMin, 1.0 / nb);
        for (int b = 0; b < nb; ++b, lo *= step)
        {
            const float rsel = static_cast<float>(p_.fieldPx * lo * std::sqrt(step) / 3600);  // patch radius, deg
            bands.push_back({lo, lo * step, rsel, kSpacing * rsel});
        }
        const float R = static_cast<float>(std::tan(p_.radiusDeg * kD2R) * kR2D);
        float dmin    = bands[0].d;
        for (const Band &b : bands)
            dmin = std::fmin(dmin, b.d);
        for (float shell = 0; shell <= R + dmin; shell += dmin)
            for (const Band &b : bands)
            {
                const int k0 = static_cast<int>(std::ceil(shell / b.d - 1e-4f));
                const int k1 = static_cast<int>(std::ceil((shell + dmin) / b.d - 1e-4f));
                for (int k = k0; k < k1; ++k)
                    if (ring(k, b.d, R, b.rsel, b.lo, b.hi, cancel, ctx))
                        return res_;
                if (cancelled_)
                    return res_;
            }
        return res_;
    }

  private:
    int cellIndex(float x, float y) const
    {
        int cx = static_cast<int>((x + extent_) / cell_), cy = static_cast<int>((y + extent_) / cell_);
        cx     = cx < 0 ? 0 : cx >= K_ ? K_ - 1 : cx;
        cy     = cy < 0 ? 0 : cy >= K_ ? K_ - 1 : cy;
        return cy * K_ + cx;
    }

    // The brightest `want` nodes within rad of (x, y) in the global plane, brightest first.
    void disc(float x, float y, float rad, int want, std::vector<int> &out) const
    {
        out.clear();
        const int c0 = cellIndex(x - rad, y - rad), c1 = cellIndex(x + rad, y + rad);
        const int x0 = c0 % K_, y0 = c0 / K_, x1 = c1 % K_, y1 = c1 / K_;
        const float r2 = rad * rad;
        for (int cy = y0; cy <= y1; ++cy)
            for (int cx = x0; cx <= x1; ++cx)
            {
                const int c = cy * K_ + cx;
                int took    = 0;
                for (int k = start_[c]; k < start_[c + 1] && took < want; ++k)
                {
                    const Node &nd = nodes_[order_[k]];
                    const float dx = nd.gx - x, dy = nd.gy - y;
                    if (dx * dx + dy * dy <= r2)
                    {
                        out.push_back(order_[k]);
                        ++took;
                    }
                }
            }
        if (static_cast<int>(out.size()) > want)
        {
            std::nth_element(out.begin(), out.begin() + want, out.end());
            out.resize(want);
        }
        std::sort(out.begin(), out.end());  // node index order = brightness order
    }

    int qIndex(float x, float y) const
    {
        int cx = static_cast<int>((x + fieldF_) / qCell_) + 1, cy = static_cast<int>((y + fieldF_) / qCell_) + 1;
        cx     = cx < 0 ? 0 : cx >= qW_ ? qW_ - 1 : cx;
        cy     = cy < 0 ? 0 : cy >= qW_ ? qW_ - 1 : cy;
        return cy * qW_ + cx;
    }

    // Square ring k of patch centres (spacing d) inside the search radius.
    bool ring(int k, float d, float R, float rsel, double lo, double hi, bool (*cancel)(void *), void *ctx)
    {
        const int side = k == 0 ? 1 : 8 * k;
        for (int s = 0; s < side; ++s)
        {
            int i, j;
            if (k == 0)
                i = j = 0;
            else if (s < 2 * k)
                i = -k + s, j = -k;
            else if (s < 4 * k)
                i = k, j = -k + (s - 2 * k);
            else if (s < 6 * k)
                i = k - (s - 4 * k), j = k;
            else
                i = -k, j = k - (s - 6 * k);
            const float tx = i * d, ty = j * d;
            if (tx * tx + ty * ty > R * R)
                continue;
            ++res_.tiles;
            if (cancel && cancel(ctx))
            {
                cancelled_ = true;
                return false;
            }
            if (patch(tx, ty, rsel, lo, hi))
                return true;
        }
        return false;
    }

    bool patch(float tx, float ty, float rsel, double lo, double hi)
    {
        const float off   = std::hypot(tx, ty) * static_cast<float>(kD2R);
        const float grow  = 1 + off * off;  // the gnomonic plane stretches away from the hint
        disc(tx, ty, rsel * grow, kCatStars, sel_);
        const int n = static_cast<int>(sel_.size());
        if (n < 3)
            return false;
        const Frame L   = frameAt(deproject(G_, tx, ty));
        const FrameF Lf = toF(L);
        float lx[kCatStars], ly[kCatStars], dist[kCatStars][kCatStars];
        for (int i = 0; i < n; ++i)
            if (!projF(Lf, nodes_[sel_[i]].v, lx[i], ly[i]))
                return false;
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                dist[i][j] = dist[j][i] = std::hypot(lx[i] - lx[j], ly[i] - ly[j]);
        const float minC = kTriMinC * static_cast<float>(p_.fieldPx * lo / 3600);
        const float maxC = 2.05f * static_cast<float>(p_.fieldPx * hi / 3600);
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
            {
                if (dist[i][j] > maxC)
                    continue;
                for (int k = j + 1; k < n; ++k)
                {
                    Tri ct;
                    if (!makeTriD(lx, ly, dist, i, j, k, minC, ct))
                        continue;
                    auto it = std::lower_bound(tris_.begin(), tris_.end(), ct.u - kTriTol,
                                               [](const Tri &t, float u) { return t.u < u; });
                    for (; it != tris_.end() && it->u <= ct.u + kTriTol; ++it)
                    {
                        if (std::fabs(it->v - ct.v) > kTriTol)
                            continue;
                        const double s = ct.c / it->c * 3600;
                        if (s < lo * 0.97 || s > hi * 1.03)
                            continue;
                        const int par = ct.orient * it->orient;
                        if (p_.parity && par != p_.parity)
                            continue;
                        ++res_.hypotheses;
                        if (hypothesis(*it, ct, par, lx, ly, n, L))
                            return true;
                    }
                }
            }
        return false;
    }

    cf zOf(int i, int par) const { return {ix_[i], par * iy_[i]}; }

    bool hypothesis(const Tri &it, const Tri &ct, int par, const float *lx, const float *ly, int n, const Frame &L)
    {
        // Similarity image -> patch plane from the three pairs.
        cf z[3], w[3], zm, wm;
        for (int q = 0; q < 3; ++q)
        {
            z[q] = zOf(it.k[q], par);
            w[q] = {lx[ct.k[q]], ly[ct.k[q]]};
            zm += z[q];
            wm += w[q];
        }
        zm /= 3.0f;
        wm /= 3.0f;
        cf num;
        float den = 0;
        for (int q = 0; q < 3; ++q)
        {
            num += (w[q] - wm) * std::conj(z[q] - zm);
            den += std::norm(z[q] - zm);
        }
        const cf a = num / den, b = wm - a * zm;
        const double scale = std::abs(a) * 3600.0;
        if (scale < p_.scaleMin * 0.97 || scale > p_.scaleMax * 1.03)
            return false;
        // Quick check: patch stars that land on an image star (the grid of image stars, kQuickTol cells).
        const cf ainv = 1.0f / a;
        const float tol2 = qCell_ * qCell_;
        int hits = 0;
        for (int c = 0; c < n && hits + (n - c) >= kQuickNeed; ++c)
        {
            const cf zc = (cf(lx[c], ly[c]) - b) * ainv;
            const float x = zc.real(), y = par * zc.imag();
            if (std::fabs(x) > fieldF_ * 1.05f || std::fabs(y) > fieldF_ * 1.05f)
                continue;
            const int q = qIndex(x, y), qx = q % qW_, qy = q / qW_;
            bool hit = false;
            for (int yy = qy - 1; yy <= qy + 1 && !hit; ++yy)
                for (int xx = qx - 1; xx <= qx + 1 && !hit; ++xx)
                {
                    if (xx < 0 || yy < 0 || xx >= qW_ || yy >= qW_)
                        continue;
                    for (int i = qHead_[yy * qW_ + xx]; i >= 0 && !hit; i = qNext_[i])
                        hit = (ix_[i] - x) * (ix_[i] - x) + (iy_[i] - y) * (iy_[i] - y) <= tol2;
                }
            hits += hit;
        }
        if (hits < kQuickNeed)
            return false;
        Pair seed[3];
        for (int q = 0; q < 3; ++q)
            seed[q] = {it.k[q], sel_[ct.k[q]]};
        return verify(seed, par, deproject(L, b.real(), b.imag()));
    }

    // Model: w = A zn + C zn |zn|^2 + B, zn = (x + i p y) / fieldPx, w on the tangent plane at the centre (deg).
    struct Model
    {
        cd A, C, B;
    };
    cd zn(int i, int par) const { return cd(ix_[i], par * iy_[i]) / p_.fieldPx; }
    static cd at(const Model &m, cd z) { return m.A * z + m.C * z * std::norm(z) + m.B; }

    // Least squares over pairs (zs, ws): similarity, plus the radial term when `radial`.
    static bool fit(const std::vector<cd> &zs, const std::vector<cd> &ws, bool radial, Model &m)
    {
        const size_t n = zs.size();
        if (n < 2)
            return false;
        const int k = radial ? 3 : 2;
        cd M[3][4] = {};
        for (size_t q = 0; q < n; ++q)
        {
            const cd f[3] = {zs[q], cd(1, 0), zs[q] * std::norm(zs[q])};
            for (int r = 0; r < k; ++r)
            {
                for (int c = 0; c < k; ++c)
                    M[r][c] += std::conj(f[r]) * f[c];
                M[r][k] += std::conj(f[r]) * ws[q];
            }
        }
        for (int c = 0; c < k; ++c)  // Gauss-Jordan with partial pivoting
        {
            int piv = c;
            for (int r = c + 1; r < k; ++r)
                if (std::abs(M[r][c]) > std::abs(M[piv][c]))
                    piv = r;
            if (std::abs(M[piv][c]) < 1e-18)
                return false;
            for (int q = 0; q <= k; ++q)
                std::swap(M[c][q], M[piv][q]);
            for (int r = 0; r < k; ++r)
                if (r != c)
                {
                    const cd f = M[r][c] / M[c][c];
                    for (int q = c; q <= k; ++q)
                        M[r][q] -= f * M[c][q];
                }
        }
        m.A = M[0][k] / M[0][0];
        m.B = M[1][k] / M[1][1];
        m.C = radial ? M[2][k] / M[2][2] : cd(0, 0);
        return true;
    }

    bool verify(const Pair *seed, int par, RaDec centre)
    {
        const double tolPx[3] = {0.03 * p_.fieldPx, 0.012 * p_.fieldPx, std::fmax(3.0, 0.006 * p_.fieldPx)};
        Model m{};
        std::vector<cd> zs, ws;
        std::vector<Pair> pairs(seed, seed + 3);
        const int want = std::min(static_cast<int>(2.5 * nI_) + 10, 120);
        double rms = 0;
        for (int pass = 0; pass < 4; ++pass)
        {
            const Frame F = frameAt(centre);
            // Refit the current pairs in this frame (the centre moved since they were found).
            zs.clear();
            ws.clear();
            for (const Pair &pr : pairs)
            {
                double xi, eta;
                if (!projD(F, nodes_[pr.node].v, xi, eta))
                    return false;
                zs.push_back(zn(pr.img, par));
                ws.push_back({xi, eta});
            }
            if (!fit(zs, ws, pass >= 2 && pairs.size() >= 8, m))
                return false;
            if (pass == 3)
                break;
            const double scaleDeg = std::abs(m.A) / p_.fieldPx;
            const double sc       = scaleDeg * 3600;
            if (sc < p_.scaleMin * 0.97 || sc > p_.scaleMax * 1.03)
                return false;
            // Catalog around the centre, brightest first.
            float gx, gy;
            const V3 cv = vecOf(centre);
            const float cvf[3] = {(float)cv.x, (float)cv.y, (float)cv.z};
            if (!projF(Gf_, cvf, gx, gy))
                return false;
            const float off = std::hypot(gx, gy) * static_cast<float>(kD2R);
            disc(gx, gy, static_cast<float>(1.25 * p_.fieldPx * scaleDeg) * (1 + off * off), want, near_);
            std::vector<cd> cw(near_.size());
            for (size_t j = 0; j < near_.size(); ++j)
            {
                double xi, eta;
                if (!projD(F, nodes_[near_[j]].v, xi, eta))
                    xi = eta = 1e9;
                cw[j] = {xi, eta};
            }
            // Greedy one-to-one matching within the pass's tolerance.
            const double tol = tolPx[pass] * scaleDeg;
            struct Cand
            {
                double d;
                int i, j;
            };
            std::vector<Cand> cands;
            for (int i = 0; i < nI_; ++i)
            {
                const cd w = at(m, zn(i, par));
                for (size_t j = 0; j < cw.size(); ++j)
                {
                    const double dd = std::norm(cw[j] - w);
                    if (dd <= tol * tol)
                        cands.push_back({dd, i, static_cast<int>(j)});
                }
            }
            std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.d < b.d; });
            std::vector<char> usedI(nI_, 0), usedJ(cw.size(), 0);
            pairs.clear();
            double ss = 0;
            for (const Cand &c : cands)
                if (!usedI[c.i] && !usedJ[c.j])
                {
                    usedI[c.i] = usedJ[c.j] = 1;
                    pairs.push_back({c.i, near_[c.j]});
                    ss += c.d;
                }
            // The last pass must match a good share of the image's stars, not just the minimum.
            const int need = pass == 2 ? std::max(p_.minMatch, static_cast<int>(std::ceil(kMatchShare * nI_))) : 4;
            if (static_cast<int>(pairs.size()) < need)
                return false;
            rms = std::sqrt(ss / pairs.size()) * 3600;  // vs the model of this pass
            centre = deproject(F, m.B.real(), m.B.imag());
        }
        // Final numbers from the last fit, in the frame at `centre`.
        double ss = 0;
        for (size_t q = 0; q < zs.size(); ++q)
            ss += std::norm(at(m, zs[q]) - ws[q]);
        rms = std::sqrt(ss / zs.size()) * 3600;
        // A true fit sits well inside the final tolerance; a chance one spreads across it.
        if (rms > kRmsShare * tolPx[2] * std::abs(m.A) / p_.fieldPx * 3600)
            return false;
        const Frame F    = frameAt(centre);
        res_.ok          = true;
        res_.centre      = deproject(F, m.B.real(), m.B.imag());
        res_.scale       = std::abs(m.A) / p_.fieldPx * 3600;
        const cd up      = m.A * cd(0, -par);
        res_.rotDeg      = norm360(std::atan2(up.real(), up.imag()) * kR2D);
        res_.parity      = par;
        res_.matched     = static_cast<int>(zs.size());
        res_.rmsArcsec   = rms;
        pairs_           = pairs;  // the last fit's (zs came from them)
        return true;
    }

  public:
    // The final fit's pairs: image x/y and the caller's catalog index; returns how many were written.
    int pairsOut(SolvePair *out, int cap) const
    {
        int n = 0;
        for (size_t q = 0; q < pairs_.size() && n < cap; ++q)
            out[n++] = {ix_[pairs_[q].img], iy_[pairs_[q].img], nodes_[pairs_[q].node].cat};
        return n;
    }

  private:

    SolveParams p_;
    int nI_ = 0;
    float ix_[kSolveMaxImg], iy_[kSolveMaxImg];
    Frame G_;
    FrameF Gf_;
    std::vector<Node> nodes_;
    float extent_ = 1, cell_ = 1;
    int K_        = 1;
    std::vector<int> start_, order_;
    std::vector<Tri> tris_;
    std::vector<int> sel_, near_;
    float qCell_ = 1, fieldF_ = 1;
    int qW_      = 1;
    std::vector<int> qHead_;
    int qNext_[kSolveMaxImg];
    SolveResult res_{};
    std::vector<Pair> pairs_;
    bool cancelled_ = false;
};
}  // namespace

int solveStarsFromBinned(const Star *in, int n, int w, int h, float maskPx, SolveStar *out)
{
    int k = 0;
    for (int i = 0; i < n; ++i)
    {
        const float x = in[i].x * kStackBin + (kStackBin - 1) / 2.0f - (w - 1) / 2.0f;
        const float y = in[i].y * kStackBin + (kStackBin - 1) / 2.0f - (h - 1) / 2.0f;
        if (x * x + y * y <= maskPx * maskPx)
            out[k++] = {x, y};
    }
    return k;
}

void solveBinnedOf(double x, double y, int w, int h, float &bx, float &by)
{
    bx = static_cast<float>((x + (w - 1) / 2.0 - (kStackBin - 1) / 2.0) / kStackBin);
    by = static_cast<float>((y + (h - 1) / 2.0 - (kStackBin - 1) / 2.0) / kStackBin);
}

SolveResult plateSolve(const SolveStar *img, int nImg, const CatStar *cat, int nCat, RaDec hint, const SolveParams &p,
                       bool (*cancel)(void *), void *ctx, SolvePair *pairs, int pairCap)
{
    if (!(p.scaleMin > 0) || p.scaleMax < p.scaleMin || !(p.fieldPx > 0) || !(p.radiusDeg > 0))
        return SolveResult{};
    Solver s(img, nImg, cat, nCat, hint, p);
    const SolveResult r = s.run(cancel, ctx);
    if (r.ok && pairs)
        s.pairsOut(pairs, pairCap);
    return r;
}

bool solvePixelOf(RaDec centre, double rotDeg, double scale, int parity, RaDec sky, double &x, double &y)
{
    if (!(scale > 0))
        return false;
    const Frame f = frameAt(centre);
    const V3 v    = vecOf(sky);
    const double d = v.x * f.c.x + v.y * f.c.y + v.z * f.c.z;
    if (d < 0.2)
        return false;
    const double xi  = (v.x * f.e.x + v.y * f.e.y + v.z * f.e.z) / d * kR2D;
    const double eta = (v.x * f.n.x + v.y * f.n.y + v.z * f.n.z) / d * kR2D;
    // The model w = A zn, zn = (x + i par y) / fieldPx; rotDeg is the angle of up (-y): A = |A| e^(i phi) with
    // phi = 90 - rot + par 90 (deg), |A| = scale / 3600 deg per px (fieldPx cancels).
    const int par    = parity < 0 ? -1 : 1;
    const double phi = (90 - rotDeg + par * 90) * kD2R;
    const std::complex<double> z = std::complex<double>(xi, eta) / std::polar(scale / 3600, phi);
    x = z.real();
    y = par * z.imag();
    return true;
}

double rotOfDate(RaDec centreJ2000, double rotJ2000, double jd)
{
    const double step = 0.05;  // deg along the up direction
    const Frame f0    = frameAt(centreJ2000);
    const RaDec upJ   = deproject(f0, step * std::sin(rotJ2000 * kD2R), step * std::cos(rotJ2000 * kD2R));
    const RaDec c     = precessFromJ2000(centreJ2000, jd);
    const RaDec u     = precessFromJ2000(upJ, jd);
    const Frame f     = frameAt(c);
    const V3 uv = vecOf(u);
    const double d = uv.x * f.c.x + uv.y * f.c.y + uv.z * f.c.z;
    const double xi = (uv.x * f.e.x + uv.y * f.e.y + uv.z * f.e.z) / d;
    const double eta = (uv.x * f.n.x + uv.y * f.n.y + uv.z * f.n.z) / d;
    return norm360(std::atan2(xi, eta) * kR2D);
}

// ---------------------------------------------------------------- the solver's LX200 commands
bool SolveLink::want(const char *cmd)
{
    const size_t n = std::strlen(cmd);
    if ((stopped_ && !isStop(cmd, n)) || n >= sizeof(cmd_))
        return false;
    std::memcpy(cmd_, cmd, n + 1);
    reply_[0] = '\0';
    state_    = State::Want;
    return true;
}

size_t SolveLink::take(char *out, size_t cap)
{
    const size_t n = std::strlen(cmd_);
    if (state_ != State::Want || n >= cap)
        return 0;
    if (stopped_ && !isStop(cmd_, n))
    {
        state_ = State::Lost;
        return 0;
    }
    std::memcpy(out, cmd_, n);
    state_ = State::Sent;
    return n;
}

void SolveLink::reply(const char *p, size_t n)
{
    if (state_ != State::Sent)
        return;
    n = n < sizeof(reply_) - 1 ? n : sizeof(reply_) - 1;
    std::memcpy(reply_, p, n);
    reply_[n] = '\0';
    state_    = State::Replied;
}

void SolveLink::lost()
{
    if (state_ == State::Sent)
        state_ = State::Lost;
}

void SolveLink::stop()
{
    stopped_ = true;
    if (state_ == State::Want && !isStop(cmd_, std::strlen(cmd_)))
        state_ = State::Lost;
    haltTurn();
}

void SolveLink::haltTurn()
{
    if (!turning_)
        return;
    turning_ = false;
    halt_    = true;
}

bool SolveLink::takeHalt()
{
    const bool h = halt_;
    halt_        = false;
    return h;
}

// ---------------------------------------------------------------- polar alignment
Orient solveOrient(RaDec centreNow, double rotDeg, double lstDeg)
{
    const Frame f   = frameAt(centreNow);
    const double r  = rotDeg * kD2R;
    const V3 u      = {std::cos(r) * f.n.x + std::sin(r) * f.e.x, std::cos(r) * f.n.y + std::sin(r) * f.e.y,
                       std::cos(r) * f.n.z + std::sin(r) * f.e.z};
    const V3 c      = f.c;
    const V3 w      = {c.y * u.z - c.z * u.y, c.z * u.x - c.x * u.z, c.x * u.y - c.y * u.x};
    // Earth-fixed: rotate by -LST about the pole (RA -> minus hour angle).
    const V3 cols[3] = {rotZ(c, -lstDeg), rotZ(u, -lstDeg), rotZ(w, -lstDeg)};
    Orient o{};
    for (int k = 0; k < 3; ++k)
    {
        o.m[0][k] = cols[k].x;
        o.m[1][k] = cols[k].y;
        o.m[2][k] = cols[k].z;
    }
    return o;
}

namespace
{
// r = b * a^T
void relRot(const Orient &a, const Orient &b, double r[3][3])
{
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            r[i][j] = 0;
            for (int k = 0; k < 3; ++k)
                r[i][j] += b.m[i][k] * a.m[j][k];
        }
}
}  // namespace

bool polarAxis(const Orient &a, const Orient &b, double latDeg, double axis[3], double &angleDeg)
{
    double r[3][3];
    relRot(a, b, r);
    double v[3] = {r[2][1] - r[1][2], r[0][2] - r[2][0], r[1][0] - r[0][1]};
    const double s = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);  // 2 sin(angle)
    const double c = r[0][0] + r[1][1] + r[2][2] - 1;                     // 2 cos(angle)
    angleDeg       = std::atan2(s, c) * kR2D;
    if (angleDeg < 5 || s < 1e-9)
        return false;
    const double sign = (v[2] >= 0) == (latDeg > 0) ? 1 : -1;  // the Drive counts latitude 0 as south
    for (int k = 0; k < 3; ++k)
        axis[k] = sign * v[k] / s;
    return true;
}

void polarFollow(const Orient &before, const Orient &after, double axis[3])
{
    double r[3][3];
    relRot(before, after, r);
    double v[3];
    for (int i = 0; i < 3; ++i)
        v[i] = r[i][0] * axis[0] + r[i][1] * axis[1] + r[i][2] * axis[2];
    const double s = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; ++i)
        axis[i] = v[i] / s;
}

PolarError polarError(const double axis[3], double latDeg)
{
    // Earth-fixed equatorial (x: meridian, y: east... as rotZ(-LST) gives: y = -cos(dec) sin(ha)) -> hour angle, dec.
    const double dec = std::asin(std::fmax(-1.0, std::fmin(1.0, axis[2])));
    const double ha  = std::atan2(-axis[1], axis[0]);
    const double lat = latDeg * kD2R;
    // astro.js altAz: az from north through east.
    const double y   = -std::cos(dec) * std::sin(ha);
    const double x   = std::sin(dec) * std::cos(lat) - std::cos(dec) * std::cos(ha) * std::sin(lat);
    const double alt = std::atan2(std::sin(dec) * std::sin(lat) + std::cos(dec) * std::cos(lat) * std::cos(ha),
                                  std::hypot(x, y)) * kR2D;
    const double az  = std::atan2(y, x) * kR2D;  // -180..180
    const double poleAz = latDeg > 0 ? 0.0 : 180.0;
    const double dAz    = norm360(az - poleAz + 180) - 180;
    // Facing the pole, azimuth grows to the right in both hemispheres. Azimuth offsets are scaled by cos(alt) to an
    // angle on the sky (what the AZ knob turns, near the pole's altitude).
    return {(alt - std::fabs(latDeg)) * 60, dAz * std::cos(alt * kD2R) * 60};
}

double refractionArcmin(double trueAltDeg)
{
    if (!(trueAltDeg >= -1))
        return 0;
    const double h = std::fmin(trueAltDeg, 90.0);
    return std::fmax(0.0, 1.02 / std::tan((h + 10.3 / (h + 5.11)) * kD2R));  // slightly negative near the zenith
}

Orient refractOrient(const Orient &o, double latDeg)
{
    // Earth-fixed axes: the zenith is (cos lat, 0, sin lat). Turn every column about k = c x zenith (horizontal, at
    // right angles to the centre's vertical) by the refraction at the centre's true altitude: the centre rises.
    const double lat = latDeg * kD2R;
    const double z[3] = {std::cos(lat), 0, std::sin(lat)};
    const double c[3] = {o.m[0][0], o.m[1][0], o.m[2][0]};
    double k[3]       = {c[1] * z[2] - c[2] * z[1], c[2] * z[0] - c[0] * z[2], c[0] * z[1] - c[1] * z[0]};
    const double kn   = std::sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2]);  // cos(alt)
    const double alt  = std::asin(std::fmax(-1.0, std::fmin(1.0, c[0] * z[0] + c[1] * z[1] + c[2] * z[2]))) * kR2D;
    const double t    = refractionArcmin(alt) / 60 * kD2R;
    if (kn < 1e-9 || t == 0)  // at the zenith nothing to lift
        return o;
    for (double &v : k)
        v /= kn;
    Orient out{};
    const double ct = std::cos(t), st = std::sin(t);
    for (int col = 0; col < 3; ++col)  // Rodrigues
    {
        const double v[3] = {o.m[0][col], o.m[1][col], o.m[2][col]};
        const double kv[3] = {k[1] * v[2] - k[2] * v[1], k[2] * v[0] - k[0] * v[2], k[0] * v[1] - k[1] * v[0]};
        const double kd = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
        for (int r = 0; r < 3; ++r)
            out.m[r][col] = v[r] * ct + kv[r] * st + k[r] * kd * (1 - ct);
    }
    return out;
}

PolarError polarErrorRefracted(const double axis[3], double latDeg)
{
    PolarError e = polarError(axis, latDeg);
    e.alt -= refractionArcmin(std::fabs(latDeg));
    return e;
}

PolarLoopStep polarLoopNext(PolarLoop &s, PolarError e, double targetArcmin, int maxRounds)
{
    const double total = std::hypot(e.alt, e.az);
    if (!std::isfinite(total))
        return PolarLoopStep::Diverging;
    if (std::fabs(e.alt) < targetArcmin && std::fabs(e.az) < targetArcmin)
        return PolarLoopStep::Done;
    s.grew = s.last >= 0 && total > s.last ? s.grew + 1 : 0;
    s.last = total;
    if (s.grew >= 2)
        return PolarLoopStep::Diverging;
    if (s.round >= maxRounds)
        return PolarLoopStep::Rounds;
    ++s.round;
    return PolarLoopStep::Correct;
}

// ---------------------------------------------------------------- API bodies
AutoExpStep autoExposureNext(AutoExposure &a, int stars, double satPct)
{
    ++a.tries;
    const double top = a.ceil > 0 ? std::fmin(a.ceil, cfg::kAutoExpMax) : cfg::kAutoExpMax;
    if (a.tries >= cfg::kAutoExpTries)
        return AutoExpStep::Use;
    if (satPct > cfg::kAutoExpSatPct)
    {
        if (a.autoExp && a.exp > cfg::kAutoExpMin)
        {
            a.ceil = a.exp / 2;
            a.exp  = std::fmax(cfg::kAutoExpMin, a.exp / 2);
            return AutoExpStep::Again;
        }
        if (a.autoGain && a.gain > 1)
        {
            a.gain = a.gain / 2 < 1 ? 1 : a.gain / 2;
            return AutoExpStep::Again;
        }
        return AutoExpStep::Use;
    }
    if (stars >= cfg::kAutoExpStars)
        return AutoExpStep::Use;
    if (a.autoExp && a.exp < top - 1e-9)
    {
        a.exp = std::fmin(top, a.exp * 2);
        return AutoExpStep::Again;
    }
    if (a.autoGain && a.gain < kSessionGainMax)
    {
        a.gain = a.gain * 2 > kSessionGainMax ? kSessionGainMax : a.gain * 2;
        return AutoExpStep::Again;
    }
    return AutoExpStep::Use;
}

SolvePost solvePostVerdict(const char *body, size_t n, double defaultRadius, SolveRequest &out)
{
    SolveRequest q{};
    q.gain   = 1;
    q.radius = defaultRadius;
    q.angle  = 60;
    double exp = 0, radius = 0, ra = 0, dec = 0, angle = 0, lat = 0, lon = 0;
    long gain = 1, run = 0;
    bool stop = false, sync = false, polar = false, refresh = false, alt = false, az = false, aut = false, home = false;
    bool align = false, lease = false;
    long since = 0;
    bool hExp, hGain, hRad, hRa, hDec, hTime, hStop, hSync, hSrc, hPolar, hRefresh, hAngle, hLat, hLon, hAlt, hRun, hAz,
        hAuto, hHome, hAlign, hLease, hSince;
    char src[16] = "", pm[8] = "";
    bool hPm;
    if (!jsonFlatString(body, n, "pm", pm, sizeof(pm), hPm))
        return SolvePost::BadRequest;
    if (!jsonFlatDecimal(body, n, "exp", exp, hExp) || !jsonFlatInt(body, n, "gain", gain, hGain) ||
        !jsonFlatDecimal(body, n, "radius", radius, hRad) || !jsonFlatDecimal(body, n, "ra", ra, hRa) ||
        !jsonFlatDecimal(body, n, "dec", dec, hDec) ||
        !jsonFlatString(body, n, "time", q.time, sizeof(q.time), hTime) ||
        !jsonFlatBool(body, n, "stop", stop, hStop) || !jsonFlatBool(body, n, "sync", sync, hSync) ||
        !jsonFlatString(body, n, "source", src, sizeof(src), hSrc) || !jsonFlatBool(body, n, "polar", polar, hPolar) ||
        !jsonFlatBool(body, n, "refresh", refresh, hRefresh) || !jsonFlatDecimal(body, n, "angle", angle, hAngle) ||
        !jsonFlatDecimal(body, n, "lat", lat, hLat) || !jsonFlatDecimal(body, n, "lon", lon, hLon) ||
        !jsonFlatBool(body, n, "alt", alt, hAlt) || !jsonFlatInt(body, n, "run", run, hRun) ||
        !jsonFlatBool(body, n, "az", az, hAz) || !jsonFlatBool(body, n, "auto", aut, hAuto) ||
        !jsonFlatBool(body, n, "home", home, hHome) || !jsonFlatBool(body, n, "align", align, hAlign) ||
        !jsonFlatBool(body, n, "lease", lease, hLease) || !jsonFlatInt(body, n, "since", since, hSince))
        return SolvePost::BadRequest;
    if (hHome && (!home || !hSync))  // set home from the solve: a Sync variant only
        return SolvePost::BadRequest;
    const bool any = hExp || hGain || hRad || hRa || hDec || hTime || hSrc || hPolar || hRefresh || hAngle || hLat ||
                     hLon || hAuto || hAlign || hLease || hSince;
    if (hPm)
    {
        q.pm = !std::strcmp(pm, "on") ? 'n' : !std::strcmp(pm, "off") ? 'f' : !std::strcmp(pm, "clear") ? 'c' : 0;
        if (!q.pm || any || hAlt || hAz || hRun || hStop || hSync || hHome)
            return SolvePost::BadRequest;
        out = q;
        return SolvePost::Pm;
    }
    if (hAlt || hAz || hRun)
    {
        if (hAlt == hAz || (hAlt && !alt) || (hAz && !az) || !hRun || run < 0 || any || hStop || hSync)
            return SolvePost::BadRequest;
        q.run = run;
        out   = q;
        return hAlt ? SolvePost::Alt : SolvePost::Az;
    }
    if (hStop || hSync)
    {
        if ((hStop && hSync) || any || (hStop && !stop) || (hSync && !sync))
            return SolvePost::BadRequest;
        q.home = hHome;
        out    = q;
        return hStop ? SolvePost::Stop : SolvePost::Sync;
    }
    if (hRa != hDec || (hRa && (ra < 0 || ra >= 360 || dec < -90 || dec > 90)))
        return SolvePost::BadRequest;
    if (hRad && (radius < kSolveRadiusMin || radius > kSolveRadiusMax))
        return SolvePost::BadRequest;
    double jd;
    if (hTime && q.time[0] && !solveJd(q.time, jd))
        return SolvePost::BadRequest;
    q.hasHint = hRa;
    q.ra      = ra;
    q.dec     = dec;
    q.lease   = lease;
    if (hRad)
        q.radius = radius;
    if (hSrc)
    {
        if (std::strcmp(src, "session") != 0 || hExp || hGain || hPolar || hRefresh || hAngle || hLat || hLon || hAuto ||
            hAlign || hSince)
            return SolvePost::BadRequest;
        out = q;
        return SolvePost::Session;
    }
    // No "exp" / "gain" (or gain 0): Auto (core autoExposureNext); a typed one is used as it is.
    if ((hExp && (exp < 0.01 || exp > kSessionExpMax)) || (hGain && (gain < 0 || gain > kSessionGainMax)))
        return SolvePost::BadRequest;
    q.exp  = hExp ? exp : 0;
    q.gain = hGain ? static_cast<int>(gain) : 0;
    if (!hPolar)
    {
        if (hRefresh || hAngle || hLat || hLon || hAuto || hAlign || hSince)
            return SolvePost::BadRequest;
        out = q;
        return SolvePost::Start;
    }
    if (!polar || !hLat || !hLon || lat < -90 || lat > 90 || lon < -180 || lon > 180 || !q.time[0] ||
        (hRefresh && hAngle) || (hRefresh && !refresh) || (hAuto && (!aut || hRefresh)) ||
        (hAlign && (!align || !hAuto)) || (hSince && (!hAlign || since < 0)))
        return SolvePost::BadRequest;
    if (hAngle && (std::fabs(angle) < kPolarAngleMin || std::fabs(angle) > kPolarAngleMax))
        return SolvePost::BadRequest;
    if (hAngle)
        q.angle = angle;
    q.hasSince = hSince;
    q.since    = since;
    q.hasSite  = true;
    q.lat     = lat;
    q.lon     = lon;
    out       = q;
    return hRefresh ? SolvePost::PolarAgain : hAlign ? SolvePost::Align : hAuto ? SolvePost::PolarAuto : SolvePost::Polar;
}

const char *solveStateName(SolveState s)
{
    switch (s)
    {
    case SolveState::Idle: return "idle";
    case SolveState::Exposing: return "exposing";
    case SolveState::Solving: return "solving";
    case SolveState::Moving: return "moving";
    case SolveState::Done: return "done";
    case SolveState::Failed: return "failed";
    }
    return "idle";
}

namespace
{
const char *syncName(SyncState s)
{
    return s == SyncState::Busy ? "busy" : s == SyncState::Ok ? "ok" : s == SyncState::Failed ? "failed" : "idle";
}
const char *polarStepName(int s)
{
    static const char *k[] = {"none",    "first",      "moving",  "second",    "done",     "failed",
                              "refresh", "correcting", "homing",  "decturn",   "homesolve", "return"};
    return s >= 0 && s <= 11 ? k[s] : "none";
}
}  // namespace

bool solveStatusJson(const SolveStatus &s, char *out, size_t cap)
{
    size_t n  = 0;
    bool ok   = true;
    auto put  = [&](const char *fmt, auto... args) {
        const int w = std::snprintf(out + n, n < cap ? cap - n : 0, fmt, args...);
        if (w < 0 || n + static_cast<size_t>(w) >= cap)
            ok = false;
        else
            n += static_cast<size_t>(w);
    };
    put("{\"state\":\"%s\"", solveStateName(s.state));
    if (s.error)
        put(",\"error\":\"%s\"", s.error);
    put(",\"stars\":%d", s.stars);
    if (s.exp > 0)
        put(",\"exp\":%.2f,\"gain\":%d", s.exp, s.gain);
    if (s.solved)
    {
        char ra[9], dec[10];
        fmtRaText(s.now.ra, ra);
        fmtDecText(s.now.dec, ':', dec);
        put(",\"ra\":\"%s\",\"dec\":\"%s\",\"raDeg\":%.5f,\"decDeg\":%.5f,\"rot\":%.2f,\"scale\":%.4f,\"mirror\":%s,"
            "\"matched\":%d,\"rms\":%.2f,\"seconds\":%.1f",
            ra, dec, s.now.ra, s.now.dec, s.rot, s.scale, s.mirror ? "true" : "false", s.matched, s.rms, s.seconds);
        if (s.hasMount)
            put(",\"dRa\":%.2f,\"dDec\":%.2f", s.dRa, s.dDec);
    }
    put(",\"sync\":\"%s\"", syncName(s.sync));
    if (s.sync == SyncState::Failed && s.syncError)
        put(",\"syncError\":\"%s\"", s.syncError);
    if (s.polar)
    {
        put(",\"polar\":\"%s\"", polarStepName(s.polarStep));
        if (s.polarKnown)
            put(",\"polarAlt\":%.1f,\"polarAz\":%.1f,\"polarAngle\":%.1f,\"polarRun\":%lu,\"altDone\":%s,\"azDone\":%s",
                s.polarAlt, s.polarAz, s.polarAngle, static_cast<unsigned long>(s.polarRun), s.altDone ? "true" : "false",
                s.azDone ? "true" : "false");
        if (s.autoRounds > 0)
            put(",\"polarRound\":%d,\"polarRounds\":%d", s.autoRound, s.autoRounds);
        if (s.failStep > 0)
            put(",\"polarAt\":\"%s\"", polarStepName(s.failStep));
        if (s.homeFixed)
            put(",\"homeRa\":%.0f,\"homeDec\":%.0f", s.homeRa, s.homeDec);
    }
    if (s.iv)
        put(",\"iv\":%lu", static_cast<unsigned long>(s.iv));
    put("%s", "}");
    return ok;
}
bool solveStatusPmJson(const SolveStatus &s, const PmStatus *pm, char *out, size_t cap)
{
    if (!solveStatusJson(s, out, cap))
        return false;
    if (!pm)
        return true;
    const size_t n = std::strlen(out) - 1;  // the closing '}'
    static const char kKey[] = ",\"pm\":";
    if (n + sizeof(kKey) + 1 < cap)  // the key, at least one byte of pm, the '}' and the NUL
    {
        std::memcpy(out + n, kKey, sizeof(kKey));
        const size_t at = n + sizeof(kKey) - 1;
        if (pmBody(*pm, out + at, cap - at - 1))  // one byte kept for the '}'
            return std::strcat(out, "}") != nullptr;
    }
    out[n]     = '}';  // no room: the status without it (the card hides) rather than no status at all
    out[n + 1] = '\0';
    return true;
}

// ---- The pointing model's wire ----
namespace
{
// A whole number of 1..max digits with an optional '-' up to `end` (',' or '#'): the next field after it, else nullptr.
const char *xpField(const char *p, const char *e, char end, bool sign, long lo, long hi, long &v)
{
    const bool neg = sign && p < e && *p == '-';
    p += neg ? 1 : 0;
    const char *d = p;
    long x        = 0;
    while (p < e && *p >= '0' && *p <= '9' && p - d < 8)
        x = x * 10 + (*p++ - '0');
    if (p == d || p >= e || *p != end)
        return nullptr;
    v = neg ? -x : x;
    return v >= lo && v <= hi ? p + 1 : nullptr;
}
double wrap180(double d)
{
    d = std::fmod(d + 180.0, 360.0);
    return (d < 0 ? d + 360 : d) - 180;
}
}  // namespace

bool lxParseXpr(const char *reply, size_t n, XprRead &out)
{
    const char *p = reply, *e = reply + n;
    long ra = 0, dec = 0, side = 0, epoch = 0, lst = 0;
    if (!reply || !(p = xpField(p, e, ',', false, 0, 1295999, ra)) || !(p = xpField(p, e, ',', true, -324000, 324000, dec)) ||
        !(p = xpField(p, e, ',', false, 0, 1, side)) || !(p = xpField(p, e, ',', false, 0, 65535, epoch)) ||
        !(p = xpField(p, e, '#', false, 0, 86399, lst)) || p != e)
        return false;
    out.raDeg  = ra / 3600.0;
    out.decDeg = dec / 3600.0;
    out.side   = side ? -1 : 1;  // the wire's 1 = flipped
    out.epoch  = static_cast<uint16_t>(epoch);
    out.lstDeg = lst / 240.0;
    return true;
}

PmPoint pmPointOf(const XprRead &raw, RaDec solved, uint32_t ms)
{
    return PmPoint{wrap180(raw.lstDeg - raw.raDeg), raw.decDeg, raw.side, wrap180(solved.ra - raw.raDeg),
                   solved.dec - raw.decDeg, raw.epoch, ms};
}

size_t lxBuildXpt(int k, double arcsec, char *out, size_t cap)
{
    const double r = std::round(arcsec);
    if (k < 0 || k >= oafe_pointing::kTerms || !(std::fabs(r) <= oafe_pointing::kMaxTermArcsec))
        return 0;
    const int w = std::snprintf(out, cap, ":XPT%d,%ld#", k, static_cast<long>(r));
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}

size_t lxBuildXpa(uint16_t epoch, int sides, char *out, size_t cap)
{
    if (sides < 1 || sides > 3)
        return 0;
    const int w = std::snprintf(out, cap, ":XPA%u,%d#", static_cast<unsigned>(epoch), sides);
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}

bool pmPushDue(const Pointing::Fit &f, bool off, bool held, const oafe_pointing::Terms &sent, int sentSides)
{
    if (!f.ok || off || f.sides < 1 || f.sides > 3)
        return false;
    if (!held || f.sides != sentSides)
        return true;
    for (int k = 0; k < oafe_pointing::kTerms; ++k)
        if (std::fabs(f.t.v[k] - sent.v[k]) > kPmPushArcsec)
            return true;
    return false;
}
}  // namespace bridge
