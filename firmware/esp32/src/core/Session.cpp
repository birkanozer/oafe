#include "core/Session.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Fits.hpp"
#include "core/JsonLite.hpp"

namespace bridge
{
namespace
{
bool targetOk(const char *t)
{
    for (const char *p = t; *p; ++p)
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-'))
            return false;
    return true;
}
}  // namespace

SessionPost sessionPostVerdict(const char *body, size_t n, SessionStart &start, bool &stack)
{
    SessionStart s{};
    double exp = 0;
    long count = 0, gain = 1;
    bool stop = false, stk = true, dark = false;
    bool hasExp = false, hasCount = false, hasGain = false, hasTarget = false, hasTime = false, hasStop = false,
         hasStack = false, hasDark = false;
    if (!jsonFlatDecimal(body, n, "exp", exp, hasExp) || !jsonFlatInt(body, n, "count", count, hasCount) ||
        !jsonFlatInt(body, n, "gain", gain, hasGain) ||
        !jsonFlatString(body, n, "target", s.target, sizeof(s.target), hasTarget) ||
        !jsonFlatString(body, n, "time", s.time, sizeof(s.time), hasTime) ||
        !jsonFlatBool(body, n, "stop", stop, hasStop) || !jsonFlatBool(body, n, "stack", stk, hasStack) || !jsonFlatBool(body, n, "dark", dark, hasDark))
        return SessionPost::BadRequest;
    if (hasStop)
    {
        if (!stop || hasExp || hasCount || hasGain || hasTarget || hasTime || hasDark)
            return SessionPost::BadRequest;
        stack = !hasStack || stk;
        return SessionPost::Stop;
    }
    if (hasStack || !hasExp || !hasCount || exp < kSessionExpMin || exp > kSessionExpMax || count < 1 ||
        count > kSessionCountMax || gain < 0 || gain > kSessionGainMax || !targetOk(s.target))
        return SessionPost::BadRequest;
    char date[24];
    if (hasTime && s.time[0] && !fitsDate(s.time, date, sizeof(date)))
        return SessionPost::BadRequest;
    s.exp   = exp;
    s.count = static_cast<int>(count);
    s.gain  = gain < 1 ? 1 : static_cast<int>(gain);
    s.dark  = dark;
    if (dark && !s.target[0])
        std::snprintf(s.target, sizeof(s.target), "DARK");
    start   = s;
    return SessionPost::Start;
}

bool sessionExpText(double exp, char *out, size_t cap)
{
    if (!(exp > 0) || exp > 1e6)
        return false;
    const long milli = std::lround(exp * 1000);
    int n;
    if (milli % 1000 == 0)
        n = std::snprintf(out, cap, "%ld", milli / 1000);
    else
    {
        n = std::snprintf(out, cap, "%ld.%03ld", milli / 1000, milli % 1000);
        while (n > 0 && static_cast<size_t>(n) < cap && out[n - 1] == '0')
            out[--n] = '\0';
    }
    return n > 0 && static_cast<size_t>(n) < cap;
}

bool sessionId(const SessionStart &s, uint32_t seq, char *out, size_t cap)
{
    char exp[16];
    if (!sessionExpText(s.exp, exp, sizeof(exp)))
        return false;
    char head[20];
    if (s.time[0])
    {
        char date[24];
        if (!fitsDate(s.time, date, sizeof(date)))
            return false;
        std::snprintf(head, sizeof(head), "%.8s-%.6s", s.time, s.time + 9);
    }
    else
    {
        if (seq < 1 || seq > kSessionSeqMax)
            return false;
        std::snprintf(head, sizeof(head), "S%04lu", static_cast<unsigned long>(seq));
    }
    const int n = std::snprintf(out, cap, "%s%s%s_%ss_x%d", head, s.target[0] ? "_" : "", s.target, exp, s.count);
    return n > 0 && static_cast<size_t>(n) < cap;
}

uint32_t sessionSeqOf(const char *name)
{
    if (name == nullptr || (name[0] != 'S' && name[0] != 's'))
        return 0;
    uint32_t v = 0;
    for (int i = 1; i <= 4; ++i)
    {
        if (name[i] < '0' || name[i] > '9')
            return 0;
        v = v * 10 + static_cast<uint32_t>(name[i] - '0');
    }
    return name[5] == '_' && v >= 1 && v <= kSessionSeqMax ? v : 0;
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
    const int n = std::snprintf(out, cap,
                                "{\"state\":\"%s\",\"id\":\"%s\",\"exp\":%s,\"count\":%d,\"done\":%d,\"stacked\":%d%s,"
                                "\"stack\":\"%s\",\"fits\":\"%s\",\"sat\":%.2f,\"over\":%s}",
                                sessionStateName(s.state), s.id ? s.id : "", exp, s.count, s.done, s.stacked, error,
                                s.stack ? s.stack : "", s.fits ? s.fits : "", static_cast<double>(s.sat),
                                s.sat > kSessionOverPct ? "true" : "false");
    return n > 0 && static_cast<size_t>(n) < cap;
}

namespace
{
// Days since 1970-01-01 of a civil date, and back (H. Hinnant's algorithms).
long daysFromCivil(long y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const long era    = (y >= 0 ? y : y - 399) / 400;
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

int digits(const char *p, int n)
{
    int v = 0;
    for (int i = 0; i < n; ++i)
        v = v * 10 + (p[i] - '0');
    return v;
}
}  // namespace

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

bool darkName(double exposure, int gain, char *out, size_t cap)
{
    char exp[16];
    if (!sessionExpText(exposure, exp, sizeof(exp)) || gain < 1 || gain > kSessionGainMax)
        return false;
    const int n = std::snprintf(out, cap, "%ss_g%d_dark.fits", exp, gain);
    return n > 0 && static_cast<size_t>(n) < cap;
}

bool darkMatches(const char *hdr, size_t n, double exposure, int gain, int w, int h)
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
    if (!fitsCard(hdr, n, "IMAGETYP", v, sizeof(v)) || std::strcmp(v, "DARK") != 0)
        return false;
    const double tol = std::fmax(0.001, 0.005 * exposure);
    return bitpix == -32 && w1 == w && h1 == h && g == gain && std::fabs(e - exposure) <= tol;
}

namespace
{
// One path part: [A-Za-z0-9._-], 1..96 chars, no "..". `end` = the part's end ('/' or the string's end).
bool camFilePart(const char *p, const char *&end)
{
    end = p;
    while (*end && *end != '/')
    {
        const char c = *end;
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == '-'))
            return false;
        ++end;
    }
    const size_t len = static_cast<size_t>(end - p);
    if (len < 1 || len > 96)
        return false;
    for (const char *q = p; q + 1 < end; ++q)
        if (q[0] == '.' && q[1] == '.')
            return false;
    return true;
}

bool extIs(const char *name, size_t len, const char *ext)
{
    const size_t n = std::strlen(ext);
    if (len <= n)
        return false;
    for (size_t i = 0; i < n; ++i)
    {
        char c = name[len - n + i];
        c      = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        if (c != ext[i])
            return false;
    }
    return true;
}
}  // namespace

CamFileType camFileType(const char *path)
{
    if (path == nullptr)
        return CamFileType::None;
    const char *name = nullptr;
    bool jpg = false, fits = false, txt = false;
    const char *end  = nullptr;
    if (std::strncmp(path, "DCIM/", 5) == 0)
        name = path + 5, jpg = true;
    else if (std::strncmp(path, "OAFE/STACK/", 11) == 0)
        name = path + 11, jpg = fits = true;
    else if (std::strncmp(path, "OAFE/DARK/", 10) == 0)
        name = path + 10, fits = true;
    else if (std::strncmp(path, "OAFE/RAW/", 9) == 0)
    {
        if (!camFilePart(path + 9, end) || *end != '/')
            return CamFileType::None;
        name = end + 1, fits = txt = true;
    }
    else
        return CamFileType::None;
    if (!camFilePart(name, end) || *end != '\0')
        return CamFileType::None;
    const size_t len = static_cast<size_t>(end - name);
    if (jpg && extIs(name, len, ".jpg"))
        return CamFileType::Jpeg;
    if (fits && extIs(name, len, ".fits"))
        return CamFileType::Fits;
    if (txt && extIs(name, len, ".txt"))
        return CamFileType::Text;
    return CamFileType::None;
}
}  // namespace bridge
