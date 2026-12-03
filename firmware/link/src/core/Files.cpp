#include "core/Files.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bridge::files
{
namespace
{
const char *const kRoots[] = {"OAFE/RAW", "OAFE/STACK", "OAFE/DARK", "DCIM", "OAFE/BACKUP", "OAFE/FIRMWARE"};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// path == dir or path is below dir, ASCII case folded: FAT finds "oafe/raw/m42..." as "OAFE/RAW/M42...", so the busy
// rule must too.
bool startsDir(const char *path, const char *dir)
{
    size_t n = 0;
    for (; dir[n]; ++n)
        if (lower(path[n]) != lower(dir[n]))
            return false;
    return path[n] == '\0' || path[n] == '/';
}

bool lowerEndsWith(const char *name, const char *ext)
{
    const size_t len = std::strlen(name), n = std::strlen(ext);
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

bool isRoot(const char *s, size_t n)
{
    for (const char *r : kRoots)
        if (std::strlen(r) == n && std::strncmp(r, s, n) == 0)
            return true;
    return false;
}

// JSON appender: false once it no longer fits.
struct Out
{
    char *p;
    size_t cap;
    size_t n = 0;
    bool ok  = true;
    void add(const char *fmt, ...) __attribute__((format(printf, 2, 3)))
    {
        if (!ok)
            return;
        va_list a;
        va_start(a, fmt);
        const int k = std::vsnprintf(p + n, cap - n, fmt, a);
        va_end(a);
        if (k < 0 || static_cast<size_t>(k) >= cap - n)
            ok = false;
        else
            n += static_cast<size_t>(k);
    }
};

bool digits(const char *s, size_t n)
{
    if (n == 0)
        return false;
    for (size_t i = 0; i < n; ++i)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}
}  // namespace

bool nameOk(const char *s, size_t n)
{
    if (s == nullptr || n < 1 || n > kNameMax || s[0] == '.' || s[n - 1] == '.')
        return false;
    for (size_t i = 0; i < n; ++i)
    {
        const char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == '-'))
            return false;
        if (c == '.' && i + 1 < n && s[i + 1] == '.')
            return false;
    }
    return true;
}

bool dirOk(const char *dir)
{
    if (dir == nullptr)
        return false;
    const size_t len = std::strlen(dir);
    if (isRoot(dir, len))
        return true;
    return sessionDirOk(dir);
}

bool sessionDirOk(const char *path)
{
    if (path == nullptr || std::strncmp(path, "OAFE/RAW/", 9) != 0)
        return false;
    return nameOk(path + 9, std::strlen(path + 9));
}

bool fileOk(const char *path)
{
    if (path == nullptr)
        return false;
    const char *slash = std::strrchr(path, '/');
    if (slash == nullptr)
        return false;
    const size_t dirLen = static_cast<size_t>(slash - path);
    if (dirLen >= kPathMax)
        return false;
    char dir[kPathMax];
    std::memcpy(dir, path, dirLen);
    dir[dirLen] = '\0';
    return dirOk(dir) && nameOk(slash + 1, std::strlen(slash + 1));
}

const char *baseName(const char *path)
{
    const char *s = std::strrchr(path, '/');
    return s ? s + 1 : path;
}

const char *contentType(const char *name)
{
    if (lowerEndsWith(name, ".jpg"))
        return "image/jpeg";
    if (isFits(name))
        return "application/fits";
    if (lowerEndsWith(name, ".txt"))
        return "text/plain";
    if (lowerEndsWith(name, ".json"))
        return "application/json";
    return "application/octet-stream";
}

bool disposition(const char *name, char *out, size_t cap)
{
    const int n = std::snprintf(out, cap, "attachment; filename=\"%s\"", name);
    return n > 0 && static_cast<size_t>(n) < cap;
}

bool isFits(const char *name) { return lowerEndsWith(name, ".fits"); }

bool beingWritten(const char *path, const Writers &w)
{
    if (w.formatting)
        return true;
    if (w.capture && startsDir(path, "DCIM"))
        return true;
    if (w.firmware && (startsDir(path, "OAFE/FIRMWARE") || startsDir(path, "OAFE/BACKUP")))
        return true;
    if (w.stacking && (startsDir(path, "OAFE/STACK") || startsDir(path, "OAFE/DARK")))
        return true;
    if ((w.exposing || w.stacking) && w.sessionId && w.sessionId[0])
    {
        char dir[kPathMax];
        const int n = std::snprintf(dir, sizeof(dir), "OAFE/RAW/%s", w.sessionId);
        if (n > 0 && static_cast<size_t>(n) < sizeof(dir) && startsDir(path, dir))
            return true;
    }
    return false;
}

uint32_t fatTime(uint16_t date, uint16_t time)
{
    const int y = 1980 + (date >> 9), m = (date >> 5) & 15, d = date & 31;
    if (y < 2020 || m < 1 || m > 12 || d < 1)
        return 0;
    // Days from 1970-01-01 (civil calendar, H. Hinnant's days_from_civil).
    const int yy = m <= 2 ? y - 1 : y;
    const int era = yy / 400, yoe = yy - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long days = static_cast<long>(era) * 146097 + doe - 719468;
    return static_cast<uint32_t>(days * 86400L + (time >> 11) * 3600L + ((time >> 5) & 63) * 60L + (time & 31) * 2L);
}

void Page::reset(int c, const char *a, bool dOnly)
{
    cap      = c < 1 ? 1 : c > kPageMax ? kPageMax : c;
    n        = 0;
    more     = false;
    dirsOnly = dOnly;
    std::snprintf(after, sizeof(after), "%s", a ? a : "");
}

void Page::add(const char *name, bool dir, uint32_t size, uint32_t time)
{
    if (!nameOk(name, std::strlen(name)) || (dirsOnly && !dir) || (after[0] && std::strcmp(name, after) >= 0))
        return;
    if (n == cap && std::strcmp(name, e[n - 1].name) < 0)
    {
        more = true;
        return;
    }
    int i = n < cap ? n : cap - 1;  // the slot freed at the end
    if (n == cap)
        more = true;  // the old last one drops out
    else
        ++n;
    while (i > 0 && std::strcmp(e[i - 1].name, name) < 0)
    {
        e[i] = e[i - 1];
        --i;
    }
    std::snprintf(e[i].name, sizeof(e[i].name), "%s", name);
    e[i].dir  = dir;
    e[i].size = dir ? 0 : size;
    e[i].time = time;
}

bool listJson(const char *dir, const Page &p, char *out, size_t cap)
{
    Out o{out, cap};
    o.add("{\"dir\":\"%s\",\"entries\":[", dir);
    for (int i = 0; i < p.n; ++i)
        o.add("%s{\"name\":\"%s\",\"dir\":%s,\"size\":%lu,\"time\":%lu}", i ? "," : "", p.e[i].name,
              p.e[i].dir ? "true" : "false", static_cast<unsigned long>(p.e[i].size),
              static_cast<unsigned long>(p.e[i].time));
    o.add("],\"more\":%s}", p.more ? "true" : "false");
    return o.ok;
}

bool parseSessionId(const char *id, SessionName &out)
{
    out = SessionName{};
    if (id == nullptr)
        return false;
    // Parts split at '_': head, [target], "<exp>s", "x<count>".
    const char *part[5];
    size_t len[5];
    int k = 0;
    for (const char *p = id;; ++k)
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
    if (k < 3 || k > 4)
        return false;
    const bool dated = len[0] == 15 && digits(part[0], 8) && part[0][8] == '-' && digits(part[0] + 9, 6);
    const bool numbered = len[0] == 5 && (part[0][0] == 'S' || part[0][0] == 's') && digits(part[0] + 1, 4);
    const char *ep = part[k - 2], *cp = part[k - 1];
    const size_t el = len[k - 2], cl = len[k - 1];
    if (!(dated || numbered) || el < 2 || el >= sizeof(out.exp) || ep[el - 1] != 's' || cl < 2 || cl > 4 ||
        cp[0] != 'x' || !digits(cp + 1, cl - 1))
        return false;
    // The exposure: digits, at most one '.', digits on both sides of it (a JSON number).
    size_t dot = 0, ndot = 0;
    for (size_t i = 0; i + 1 < el; ++i)
        if (ep[i] == '.')
            dot = i, ++ndot;
        else if (ep[i] < '0' || ep[i] > '9')
            return false;
    // No leading zero unless it is the only integer digit ("05" is not a number; "0", "0.5" are).
    const size_t intLen = ndot ? dot : el - 1;
    if (ndot > 1 || (ndot == 1 && (dot == 0 || dot + 2 == el)) || (intLen > 1 && ep[0] == '0'))
        return false;
    if (k == 4)
    {
        if (len[1] < 1 || len[1] >= sizeof(out.target))
            return false;
        for (size_t i = 0; i < len[1]; ++i)
        {
            const char c = part[1][i];
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
                return false;
        }
        std::memcpy(out.target, part[1], len[1]);
    }
    if (dated)
        std::memcpy(out.date, part[0], 15);
    std::memcpy(out.exp, ep, el - 1);
    out.expS = std::strtod(out.exp, nullptr);
    int c = 0;
    for (size_t i = 1; i < cl; ++i)
        c = c * 10 + (cp[i] - '0');
    out.count = c;
    return true;
}

int gainFromLog(const char *text, size_t n)
{
    static const char kKey[] = "gain: x";
    const size_t kl          = sizeof(kKey) - 1;
    for (size_t i = 0; i + kl < n; ++i)
        if (std::memcmp(text + i, kKey, kl) == 0)
        {
            int g = 0;
            size_t j = i + kl;
            for (; j < n && j < i + kl + 3 && text[j] >= '0' && text[j] <= '9'; ++j)
                g = g * 10 + (text[j] - '0');
            return j > i + kl ? g : 0;
        }
    return 0;
}

bool sessionsJson(const SessionRow *rows, int n, bool more, char *out, size_t cap)
{
    Out o{out, cap};
    o.add("{\"sessions\":[");
    for (int i = 0; i < n; ++i)
    {
        const SessionRow &r = rows[i];
        SessionName s;
        parseSessionId(r.id, s);
        o.add("%s{\"id\":\"%s\",\"date\":\"%s\",\"target\":\"%s\",\"exp\":%.6g,\"count\":%d,\"frames\":%d,\"gain\":%d,",
              i ? "," : "", r.id, s.date, s.target, s.expS, s.count, r.frames, r.gain);
        if (r.jpg)
            o.add("\"stack\":\"OAFE/STACK/%s_stack.jpg\",", r.id);
        else
            o.add("\"stack\":\"\",");
        if (r.fits)
            o.add("\"fits\":\"OAFE/STACK/%s_stack.fits\",", r.id);
        else
            o.add("\"fits\":\"\",");
        o.add("\"running\":%s}", r.running ? "true" : "false");
    }
    o.add("],\"more\":%s}", more ? "true" : "false");
    return o.ok;
}
}  // namespace bridge::files
