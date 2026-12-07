#include "core/Files.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bridge::files
{
namespace
{
const char *const kRoots[]  = {"OAFE/NIGHTS", "OAFE/DARKS", "OAFE/BACKUP", "OAFE/FIRMWARE"};
// The folders of a night (SESSIONS: runs core/SdCheck has not moved into RAWS yet).
const char *const kGroups[] = {"SHOTS", "RAWS", "STACKED", "DARKRUNS", "SESSIONS"};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// path == dir or path is below dir, ASCII case folded: FAT finds "oafe/nights/..." as "OAFE/NIGHTS/...", so the busy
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
    if (isOneOf(dir, std::strlen(dir), kRoots, 4))
        return true;
    static const char kTop[] = "OAFE/NIGHTS/";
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
        return isOneOf(group, std::strlen(group), kGroups, 5);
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
    // OAFE/NIGHTS and a night folder hold only folders.
    const bool holder = std::strncmp(dir, "OAFE/NIGHTS", 11) == 0 && !std::strchr(dir + (dir[11] ? 12 : 11), '/');
    return !holder && dirOk(dir) && nameOk(slash + 1, std::strlen(slash + 1));
}

const char *baseName(const char *path)
{
    const char *s = std::strrchr(path, '/');
    return s ? s + 1 : path;
}

bool masterSidecar(const char *path, char *out, size_t cap)
{
    static const char kDarks[] = "OAFE/DARKS/";
    if (!path || !fileOk(path) || std::strncmp(path, kDarks, sizeof(kDarks) - 1) != 0 || !lowerEndsWith(path, ".fits"))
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
    if (w.shotsDir && w.shotsDir[0] && startsDir(path, w.shotsDir))
        return true;
    if (w.firmware && (startsDir(path, "OAFE/FIRMWARE") || startsDir(path, "OAFE/BACKUP")))
        return true;
    if (w.stacking && startsDir(path, "OAFE/DARKS"))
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

void Window::add(uint32_t key, const char *name, bool dir, uint32_t size, uint32_t time, uint8_t where)
{
    ++total;
    if (want == 0)
        return;
    Ranked r{key, dir ? 0 : size, time, dir, where, {}};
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
// "<exp>s_x<gain>.fits" of ours: shortest exposure first, then the lowest gain (a larger key lists first); 0 else.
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
    if (k == 0 || gain < 1 || std::strcmp(g + k, ".fits") != 0)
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
    case nights::Group::Shots:
        if (dir || !(lowerEndsWith(name, ".jpg") || isFits(name)))
            return false;
        key = nights::orderKey(name);
        return true;
    case nights::Group::Darks:
        if (dir || !isFits(name))
            return false;
        key = darkKey(name);
        return true;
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
    else if (std::strcmp(g, "shots") == 0)
        q.group = nights::Group::Shots;
    else if (std::strcmp(g, "darkruns") == 0)
        q.group = nights::Group::DarkRuns;
    else
        return false;
    const bool darks = q.group == nights::Group::Darks;
    if (p.has[kPer] || darks == p.has[kNight] ||
        (!darks && !nights::nightOk(p.val[kNight], std::strlen(p.val[kNight]))) ||
        !p.number(kLimit, darks ? kDarksDefault : kGroupDefault, 1, kGroupMax, q.limit) ||
        q.offset + q.limit > kWindowMax)
        return false;
    if (!darks)
        std::memcpy(q.night, p.val[kNight], sizeof(q.night));
    return true;
}

namespace
{
void runJson(Out &o, const char *night, const Item &it, bool comma)
{
    nights::Leaf l;
    nights::parseLeaf(it.name, l);
    char date[16];
    nights::runDate(night, l.head, date, sizeof(date));
    o.add("%s{\"name\":\"%s\",\"date\":\"%s\",\"target\":\"%s\",\"exp\":%.6g,%s\"gain\":%d,\"count\":%d,"
          "\"stack\":%s,\"fits\":%s,\"raws\":%s,\"txt\":%s,%s\"running\":%s}",
          comma ? "," : "", it.name, date, l.target, l.expS, l.autoExp ? "\"auto\":true," : "", l.gain, l.count,
          it.jpg ? "true" : "false", it.fits ? "true" : "false", it.raws ? "true" : "false", it.txt ? "true" : "false",
          it.sessions ? "\"sessions\":true," : "", it.running ? "true" : "false");
}

void fileJson(Out &o, const char *night, const Item &it, bool comma)
{
    o.add("%s{\"name\":\"%s\",", comma ? "," : "", it.name);
    if (night)
    {
        char head[nights::kHeadMax] = "", date[16];
        const size_t hl = std::strcspn(it.name, "_.");
        if (hl < sizeof(head))
            std::memcpy(head, it.name, hl), head[hl] = '\0';
        nights::runDate(night, head, date, sizeof(date));
        o.add("\"date\":\"%s\",", date);
    }
    o.add("\"size\":%lu,\"time\":%lu}", static_cast<unsigned long>(it.size), static_cast<unsigned long>(it.time));
}

void itemsJson(Out &o, nights::Group g, const char *night, const GroupPage &p)
{
    o.add("\"items\":[");
    for (int i = 0; i < p.n; ++i)
    {
        if (g == nights::Group::Sessions || g == nights::Group::DarkRuns)
            runJson(o, night, p.items[i], i > 0);
        else
            fileJson(o, g == nights::Group::Darks ? nullptr : night, p.items[i], i > 0);
    }
    o.add("]");
}

const char *groupKey(nights::Group g)
{
    switch (g)
    {
    case nights::Group::Shots: return "shots";
    case nights::Group::Sessions: return "sessions";
    case nights::Group::DarkRuns: return "darkruns";
    case nights::Group::Darks: return "darks";
    case nights::Group::Stacked: return "sessions";  // never asked for: the sessions group lists them
    }
    return "sessions";
}
}  // namespace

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
        } groups[] = {{nights::Group::Sessions, nt.sessions}, {nights::Group::Shots, nt.shots},
                      {nights::Group::DarkRuns, nt.darkRuns}};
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
    if (q.group != nights::Group::Darks)
        o.add("\"night\":\"%s\",", q.night);
    o.add("\"group\":\"%s\",\"total\":%d,\"offset\":%d,", groupKey(q.group), p.total, q.offset);
    itemsJson(o, q.group, q.night, p);
    o.add("}");
    return o.ok;
}

}  // namespace bridge::files
