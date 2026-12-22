#include "core/Files.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace iris::files
{
namespace
{
const char *const kRoots[]  = {"OAC/NIGHTS", "OAC/DARKS", "OAC/BACKUP", "OAC/FIRMWARE", "OAC/LOGS"};
const char *const kGroups[] = {"RAWS", "STACKED", "DARKRUNS"};  // the folders of a night

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// path == dir or path is below dir, ASCII case folded: FAT finds "oac/nights/..." as "OAC/NIGHTS/...", so the busy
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
        if (lower(name[len - n + i]) != ext[i])
            return false;
    return true;
}

bool isOneOf(const char *s, size_t n, const char *const *list, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (std::strlen(list[i]) == n && std::strncmp(list[i], s, n) == 0)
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
    if (isOneOf(dir, std::strlen(dir), kRoots, sizeof(kRoots) / sizeof(kRoots[0])) ||
        std::strcmp(dir, nights::kDarkRunsDir) == 0)
        return true;
    if (std::strncmp(dir, "OAC/DARKS/", 10) == 0)  // a dark run's folder in OAC/DARKS/RUNS, nothing else below
        return sessionDirOk(dir);
    static const char kTop[] = "OAC/NIGHTS/";
    if (std::strncmp(dir, kTop, sizeof(kTop) - 1) != 0)
        return false;
    const char *night = dir + sizeof(kTop) - 1;
    const char *slash = std::strchr(night, '/');
    if (!slash)
        return nights::nightOk(night, std::strlen(night));
    const char *group = slash + 1;
    if (!nights::nightOk(night, static_cast<size_t>(slash - night)))
        return false;
    if (!std::strchr(group, '/'))
        return isOneOf(group, std::strlen(group), kGroups, sizeof(kGroups) / sizeof(kGroups[0]));
    return sessionDirOk(dir);
}

bool sessionDirOk(const char *path)
{
    nights::RunDir r;
    return nights::parseRunDir(path, r);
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
    // OAC/NIGHTS and a night folder hold only folders, but for a night's logs: SKY.txt (m27), MOUNT.txt (m20).
    const bool holder = std::strncmp(dir, "OAC/NIGHTS", 10) == 0 && !std::strchr(dir + (dir[10] ? 11 : 10), '/');
    const bool nightLog =
        holder && dir[10] == '/' && (std::strcmp(slash + 1, "SKY.txt") == 0 || std::strcmp(slash + 1, "MOUNT.txt") == 0);
    return (!holder || nightLog) && dirOk(dir) && nameOk(slash + 1, std::strlen(slash + 1));
}

const char *baseName(const char *path)
{
    const char *s = std::strrchr(path, '/');
    return s ? s + 1 : path;
}

bool masterSidecar(const char *path, char *out, size_t cap)
{
    static const char kDarks[] = "OAC/DARKS/";
    if (!path || !fileOk(path) || std::strncmp(path, kDarks, sizeof(kDarks) - 1) != 0 ||
        std::strchr(path + sizeof(kDarks) - 1, '/') || !lowerEndsWith(path, ".fits"))  // a master, not a dark run's file
        return false;
    const size_t n = std::strlen(path) - 5;  // without ".fits"
    if (n + 5 > cap)
        return false;
    std::memcpy(out, path, n);
    std::memcpy(out + n, ".txt", 5);
    return true;
}

const char *contentType(const char *name)
{
    if (lowerEndsWith(name, ".jpg"))
        return "image/jpeg";
    if (isFits(name))
        return "application/fits";
    if (lowerEndsWith(name, ".txt"))
        return "text/plain";
    if (lowerEndsWith(name, ".csv"))
        return "text/csv";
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
    if (w.firmware && (startsDir(path, "OAC/FIRMWARE") || startsDir(path, "OAC/BACKUP")))
        return true;
    if (w.stacking && startsDir(path, "OAC/DARKS") && !startsDir(path, nights::kDarkRunsDir))  // a master may be written
        return true;
    if (w.darkFile && w.darkFile[0] && startsDir(path, w.darkFile))  // case folded, as FAT finds it
        return true;
    if (!(w.exposing || w.stacking) || !w.runDir || !w.runDir[0])
        return false;
    char jpg[kPathMax];  // its stacked JPEG in STACKED (nights stackJpg)
    return startsDir(path, w.runDir) || (nights::stackJpg(w.runDir, jpg, sizeof(jpg)) && startsDir(path, jpg));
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

namespace
{
// a before b in list order: larger key first, then the larger name.
bool before(const Ranked &a, const Ranked &b) { return a.key != b.key ? a.key > b.key : std::strcmp(a.name, b.name) > 0; }
}  // namespace

void Window::reset(Ranked *store, int w)
{
    e     = store;
    want  = w < 0 ? 0 : w;
    n     = 0;
    total = 0;
    low   = -1;
}

void Window::add(uint32_t key, const char *name, bool dir, uint32_t size, uint32_t time)
{
    ++total;
    if (want == 0)
        return;
    Ranked r{key, dir ? 0 : size, time, dir, {}};
    std::snprintf(r.name, sizeof(r.name), "%s", name);
    int slot = n;
    if (n == want)
    {
        if (low < 0)  // the last one in list order: the one a better entry replaces
        {
            low = 0;
            for (int i = 1; i < n; ++i)
                if (before(e[low], e[i]))
                    low = i;
        }
        if (!before(r, e[low]))
            return;
        slot = low;
        low  = -1;
    }
    else
        ++n;
    e[slot] = r;
}

void Window::sort() { std::sort(e, e + n, before); }

namespace
{
// "<exp>s_x<gain>[_<mode>_<temp>].fits" of ours (a master before the keys has no suffixes): shortest exposure first, then the lowest gain (a larger key lists first); 0 else.
uint32_t darkKey(const char *name)
{
    char *end        = nullptr;
    const double exp = std::strtod(name, &end);
    if (end == name || !(exp > 0) || exp > 1000 || end[0] != 's' || end[1] != '_' || end[2] != 'x')
        return 0;
    const char *g = end + 3;
    int gain      = 0, k = 0;
    for (; k < 3 && g[k] >= '0' && g[k] <= '9'; ++k)
        gain = gain * 10 + (g[k] - '0');
    if (k == 0 || gain < 1)
        return 0;
    const char *t = g + k;
    if (*t == '_')  // two key tokens, mode and temperature: letters, digits and '-'
        for (int tok = 0; tok < 2; ++tok)
        {
            const char *b = ++t;
            while (std::isalnum(static_cast<unsigned char>(*t)) || *t == '-')
                ++t;
            if (t == b || (tok == 0 && *t != '_'))
                return 0;
        }
    if (std::strcmp(t, ".fits") != 0)
        return 0;
    const uint32_t ms = static_cast<uint32_t>(exp * 1000 + 0.5);
    return 0xFFFFFFFFu - (ms * 128u + static_cast<uint32_t>(gain));
}
}  // namespace

bool listItem(nights::Group g, const char *name, bool dir, uint32_t &key)
{
    key = 0;
    if (!nameOk(name, std::strlen(name)))
        return false;
    switch (g)
    {
    case nights::Group::Sessions:
    case nights::Group::DarkRuns:
        if (!dir)
            return false;
        key = nights::orderKey(name);
        return true;
    case nights::Group::Darks:
        if (dir || !isFits(name))
            return false;
        key = darkKey(name);
        return true;
    case nights::Group::Bench:
    {
        nights::Leaf l;  // a test run: a run folder named BENCH-... (its text must still say bench:, the card task checks)
        if (!dir || !nights::parseLeaf(name, l) || std::strncmp(l.target, "BENCH-", 6) != 0)
            return false;
        key = nights::orderKey(name);
        return true;
    }
    case nights::Group::Stacked:
    {
        const size_t n = std::strlen(name);
        if (dir || n <= 4 || std::strcmp(name + n - 4, ".jpg") != 0)
            return false;
        char base[kNameMax + 1];
        std::snprintf(base, sizeof(base), "%.*s", static_cast<int>(n - 4), name);
        key = nights::orderKey(base);
        return true;
    }
    }
    return false;
}

namespace
{
// The raw query, key by key: only the keys in `keys` (each once), values of [A-Za-z0-9-], 1..15 characters.
constexpr int kQueryKeys = 5;
struct Query
{
    const char *keys[kQueryKeys];
    int count;
    char val[kQueryKeys][16];
    bool has[kQueryKeys];
    bool parse(const char *q)
    {
        for (int i = 0; i < count; ++i)
            has[i] = false, val[i][0] = '\0';
        if (q == nullptr || !q[0])
            return true;
        for (const char *p = q;;)
        {
            const char *amp = std::strchr(p, '&');
            const size_t len = amp ? static_cast<size_t>(amp - p) : std::strlen(p);
            const char *eq   = static_cast<const char *>(std::memchr(p, '=', len));
            if (!eq || eq == p)
                return false;
            const size_t kl = static_cast<size_t>(eq - p), vl = len - kl - 1;
            int k = 0;
            while (k < count && !(std::strlen(keys[k]) == kl && std::strncmp(keys[k], p, kl) == 0))
                ++k;
            if (k == count || has[k] || vl < 1 || vl >= sizeof(val[k]))
                return false;
            for (size_t i = 0; i < vl; ++i)
            {
                const char c = eq[1 + i];
                if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
                    return false;
            }
            std::memcpy(val[k], eq + 1, vl);
            val[k][vl] = '\0';
            has[k]     = true;
            if (!amp)
                return true;
            p = amp + 1;
        }
    }
    // The number of key k (default when absent): digits only, lo..hi.
    bool number(int k, int def, int lo, int hi, int &out) const
    {
        if (!has[k])
        {
            out = def;
            return true;
        }
        const size_t n = std::strlen(val[k]);
        if (n > 4)
            return false;
        int v = 0;
        for (size_t i = 0; i < n; ++i)
        {
            if (val[k][i] < '0' || val[k][i] > '9')
                return false;
            v = v * 10 + (val[k][i] - '0');
        }
        out = v;
        return v >= lo && v <= hi;
    }
};
}  // namespace

bool imagesQuery(const char *query, ImagesQuery &q)
{
    q = ImagesQuery{};
    enum
    {
        kOffset,
        kLimit,
        kPer,
        kNight,
        kGroup
    };
    Query p{{"offset", "limit", "per", "night", "group"}, 5, {}, {}};
    if (!p.parse(query) || !p.number(kOffset, 0, 0, kWindowMax, q.offset))
        return false;
    if (!p.has[kGroup])
    {
        q.nights = true;
        return !p.has[kNight] && p.number(kLimit, kNightsDefault, 1, kNightsMax, q.limit) &&
               p.number(kPer, kPerDefault, 1, kPerMax, q.per) && q.offset + q.limit <= kWindowMax;
    }
    const char *g = p.val[kGroup];
    if (std::strcmp(g, "darks") == 0)
        q.group = nights::Group::Darks;
    else if (std::strcmp(g, "sessions") == 0)
        q.group = nights::Group::Sessions;
    else if (std::strcmp(g, "darkruns") == 0)
        q.group = nights::Group::DarkRuns;
    else if (std::strcmp(g, "bench") == 0)
        q.group = nights::Group::Bench;
    else
        return false;
    const bool darks = q.group == nights::Group::Darks, runs = q.group == nights::Group::DarkRuns;
    const bool noNight = darks || q.group == nights::Group::Bench;  // the darks and the test runs span the card
    if (p.has[kPer] || (noNight && p.has[kNight]) || (!noNight && !runs && !p.has[kNight]) ||
        (p.has[kNight] && !nights::nightOk(p.val[kNight], std::strlen(p.val[kNight]))) ||
        !p.number(kLimit, darks ? kDarksDefault : kGroupDefault, 1, kGroupMax, q.limit) ||
        q.offset + q.limit > kWindowMax)
        return false;
    if (p.has[kNight])  // darkruns without a night: OAC/DARKS/RUNS
        std::memcpy(q.night, p.val[kNight], sizeof(q.night));
    return true;
}

namespace
{
void runJson(Out &o, const char *night, const Item &it, bool comma, bool dark)
{
    nights::Leaf l;
    nights::parseLeaf(it.name, l);
    char date[16];
    nights::runDate(night, l.head, date, sizeof(date));
    o.add("%s{\"name\":\"%s\",\"date\":\"%s\",\"target\":\"%s\",\"exp\":%.6g,%s\"gain\":%d,\"count\":%d,"
          "\"stack\":%s,\"fits\":%s,\"raws\":%s,\"txt\":%s,%s\"running\":%s}",
          comma ? "," : "", it.name, date, l.target, l.expS, l.autoExp ? "\"auto\":true," : "", l.gain, l.count,
          it.jpg ? "true" : "false", it.fits ? "true" : "false", it.raws ? "true" : "false", it.txt ? "true" : "false",
          !dark ? "" : it.master ? "\"master\":true," : "\"master\":false,", it.running ? "true" : "false");
}

void fileJson(Out &o, const Item &it, bool comma)
{
    o.add("%s{\"name\":\"%s\",\"size\":%lu,\"time\":%lu}", comma ? "," : "", it.name,
          static_cast<unsigned long>(it.size), static_cast<unsigned long>(it.time));
}

void itemsJson(Out &o, nights::Group g, const char *night, const GroupPage &p)
{
    o.add("\"items\":[");
    for (int i = 0; i < p.n; ++i)
    {
        if (g == nights::Group::Sessions || g == nights::Group::DarkRuns)
            runJson(o, night, p.items[i], i > 0, g == nights::Group::DarkRuns);
        else
            fileJson(o, p.items[i], i > 0);
    }
    o.add("]");
}

const char *groupKey(nights::Group g)
{
    switch (g)
    {
    case nights::Group::Sessions: return "sessions";
    case nights::Group::DarkRuns: return "darkruns";
    case nights::Group::Darks: return "darks";
    case nights::Group::Bench: return "bench";
    case nights::Group::Stacked: return "sessions";  // never asked for: the sessions group lists them
    }
    return "sessions";
}
}  // namespace

const char *const kBenchKeyNames[kBenchKeys] = {"stars", "fwhm", "fwhmpx", "bg", "noise", "snr", "lim", "limmag",
                                              "sqm",   "limz", "sqmz",   "am"};

bool benchEntry(const char *night, const char *leaf, char *out, size_t cap)
{
    const int n = std::snprintf(out, cap, "%s/%s", night, leaf);
    return n > 0 && static_cast<size_t>(n) < cap;
}

bool benchEntrySplit(const char *entry, char *night, char *leaf)
{
    const char *slash = std::strchr(entry, '/');
    const size_t nl   = slash ? static_cast<size_t>(slash - entry) : 0, ll = slash ? std::strlen(slash + 1) : 0;
    if (nl == 0 || nl >= nights::kNightMax || ll == 0 || ll > kNameMax)
        return false;
    std::memcpy(night, entry, nl);
    night[nl] = '\0';
    std::memcpy(leaf, slash + 1, ll + 1);
    return true;
}

namespace
{
// A number as the line writes it, or `-`: false for anything else (NaN, inf, a trailing letter).
bool resultValue(const char *tok, size_t n, bool &has, double &v)
{
    char b[32];
    if (n == 0 || n >= sizeof(b))
        return false;
    std::memcpy(b, tok, n);
    b[n] = '\0';
    has  = !(n == 1 && b[0] == '-');
    if (!has)
        return true;
    char *end = nullptr;
    v         = std::strtod(b, &end);
    return end == b + n && std::isfinite(v);
}

bool resultLine(const char *line, size_t len, BenchResult &out)
{
    static const char kHead[] = "bench result: ";
    if (len < sizeof(kHead) || std::strncmp(line, kHead, sizeof(kHead) - 1) != 0)
        return false;
    BenchResult r{};
    bool seen[kBenchKeys] = {};
    const char *end       = line + len;
    for (const char *p = line + sizeof(kHead) - 1; p < end;)
    {
        const char *sp = static_cast<const char *>(std::memchr(p, ' ', static_cast<size_t>(end - p)));
        const char *te = sp ? sp : end;
        const char *eq = static_cast<const char *>(std::memchr(p, '=', static_cast<size_t>(te - p)));
        for (int k = 0; eq && k < kBenchKeys; ++k)
            if (std::strlen(kBenchKeyNames[k]) == static_cast<size_t>(eq - p) &&
                std::strncmp(kBenchKeyNames[k], p, static_cast<size_t>(eq - p)) == 0)
            {
                if (seen[k] || !resultValue(eq + 1, static_cast<size_t>(te - eq - 1), r.has[k], r.v[k]))
                    return false;
                seen[k] = true;
            }
        p = te + 1;  // other tokens (meas=oac-measure 1) are not ours
    }
    for (int k = 0; k < kBenchKeys; ++k)
        if (!seen[k])
            return false;
    out = r;
    return true;
}
}  // namespace

bool parseBenchResult(const char *text, BenchResult &out)
{
    bool found = false;
    for (const char *p = text; p && *p; p = std::strchr(p, '\n'), p = p ? p + 1 : nullptr)
        if (resultLine(p, std::strcspn(p, "\r\n"), out))
            found = true;
    return found;
}

void benchOptics(const char *text, char *out, size_t cap)
{
    if (cap == 0)
        return;
    out[0] = '\0';
    for (const char *p = text; p && *p; p = std::strchr(p, '\n'), p = p ? p + 1 : nullptr)
        if (std::strncmp(p, "optics=", 7) == 0)
        {
            size_t n = std::strcspn(p + 7, "\r\n");
            n        = n < cap - 1 ? n : cap - 1;
            std::memcpy(out, p + 7, n);
            out[n] = '\0';
            return;
        }
}

bool benchUnmeasured(const BenchItem &b)
{
    return !b.result && b.stack && (b.info.end == BenchEnd::Ok || b.info.end == BenchEnd::Tracking);
}

namespace
{
// The label inside a JSON string: the card is untrusted, so quotes, backslashes and control characters are neutralised.
void jsonText(Out &o, const char *s)
{
    for (; *s; ++s)
        o.add(*s == '"' || *s == '\\' ? "\\%c" : "%c", static_cast<unsigned char>(*s) < 0x20 ? ' ' : *s);
}
}  // namespace

bool benchJson(const ImagesQuery &q, const BenchPage &p, char *out, size_t cap)
{
    Out o{out, cap};
    o.add("{\"group\":\"bench\",\"total\":%d,\"offset\":%d,\"items\":[", p.total, q.offset);
    for (int i = 0; i < p.n; ++i)
    {
        const BenchItem &b = p.items[i];
        o.add("%s{\"night\":\"%s\",\"id\":\"%s\",\"bench\":{\"test\":\"%s\",\"try\":%u,\"pair\":%u,\"n\":%u,"
              "\"loc\":\"%s\",\"campos\":\"%s\",\"end\":\"%s\",\"ver\":%u},\"stack\":%s,\"result\":",
              i ? "," : "", b.night, b.id, benchTestName(b.info.test), b.info.tryN, b.info.pair, b.info.n,
              opticsLocName(b.info.loc), b.info.finder ? "finder" : "eyepiece", benchEndName(b.info.end), b.info.ver,
              b.stack ? "true" : "false");
        if (!b.result)
            o.add("null");
        else
            for (int k = 0; k < kBenchKeys; ++k)
            {
                o.add("%s\"%s\":", k ? "," : "{", kBenchKeyNames[k]);
                if (b.meas.has[k])
                    o.add("%.6g", b.meas.v[k]);
                else
                    o.add("null");
            }
        o.add("%s,\"unmeasured\":%s,\"optics\":\"", b.result ? "}" : "", benchUnmeasured(b) ? "true" : "false");
        jsonText(o, b.optics);
        o.add("\"}");
    }
    o.add("]}");
    return o.ok;
}

bool nightsJson(const NightsPage &p, char *out, size_t cap)
{
    Out o{out, cap};
    o.add("{\"total\":%d,\"offset\":%d,\"nights\":[", p.total, p.offset);
    for (int i = 0; i < p.n; ++i)
    {
        const NightsPage::Night &nt = p.nights[i];
        o.add("%s{\"night\":\"%s\"", i ? "," : "", nt.night);
        const struct
        {
            nights::Group g;
            const GroupPage &page;
        } groups[] = {{nights::Group::Sessions, nt.sessions}, {nights::Group::DarkRuns, nt.darkRuns}};
        for (const auto &gr : groups)
        {
            o.add(",\"%s\":{\"total\":%d,", groupKey(gr.g), gr.page.total);
            itemsJson(o, gr.g, nt.night, gr.page);
            o.add("}");
        }
        o.add("}");
    }
    o.add("]}");
    return o.ok;
}

bool groupJson(const ImagesQuery &q, const GroupPage &p, char *out, size_t cap)
{
    Out o{out, cap};
    o.add("{");
    if (q.night[0])
        o.add("\"night\":\"%s\",", q.night);
    o.add("\"group\":\"%s\",\"total\":%d,\"offset\":%d,", groupKey(q.group), p.total, q.offset);
    itemsJson(o, q.group, q.night, p);
    o.add("}");
    return o.ok;
}

}  // namespace iris::files
