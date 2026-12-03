#include "core/RobinFw.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <cstdlib>
#include "core/UpdateApi.hpp"

namespace bridge::robinfw
{
namespace
{
struct BoardRow
{
    uint16_t id;
    const char *env;
    uint32_t appBase;
    uint32_t appMax;
};
// Boards running the OAFE loader (firmware/loader/src/main.cpp kLayout; tools/robin_image.py BOARDS). appMax stops
// below the top 2 KB page (kept for STM32duino's EEPROM emulation, docs/loader-protocol.md).
constexpr BoardRow kBoards[] = {{3001, "robin_e3", 0x08004000u, 256u * 1024u - 0x4000u - 2048u}};

bool readUint(const char *&p, const char *end, unsigned long &v, int maxDigits)
{
    int n = 0;
    v     = 0;
    while (p < end && *p >= '0' && *p <= '9' && n < maxDigits)
    {
        v = v * 10 + static_cast<unsigned long>(*p++ - '0');
        ++n;
    }
    return n > 0;
}

std::string esc(const std::string &s)
{
    std::string out;
    for (char c : s)
    {
        if (c == '"' || c == '\\')
            out += '\\';
        if (static_cast<unsigned char>(c) < 0x20)
        {
            char b[8];
            std::snprintf(b, sizeof b, "\\u%04x", static_cast<unsigned char>(c));
            out += b;
        }
        else
            out += c;
    }
    return out;
}
}  // namespace

bool parseXnv(const char *reply, size_t n, FwInfo &out)
{
    if (n < 2 || reply[n - 1] != '#')
        return false;
    const char *p = reply, *end = reply + n - 1;
    const char *comma = static_cast<const char *>(std::memchr(p, ',', static_cast<size_t>(end - p)));
    updapi::Version v{};
    if (!comma || !updapi::parseVersion(p, static_cast<size_t>(comma - p), v) || p[0] == 'v' ||
        static_cast<size_t>(comma - p) >= sizeof out.version)
        return false;
    FwInfo f{};
    std::memcpy(f.version, p, static_cast<size_t>(comma - p));
    p = comma + 1;
    unsigned long board = 0;
    if (!readUint(p, end, board, 5) || board > 65535 || p >= end || *p++ != ',')
        return false;
    f.board = static_cast<uint16_t>(board);
    if (p >= end || (*p != 'O' && *p != 'C'))
        return false;
    f.official = *p++ == 'O';
    if (end - p != 2 || p[0] != ',' || (p[1] != '0' && p[1] != '1'))
        return false;
    f.loader = p[1] == '1';
    out      = f;
    return true;
}

const char *boardEnv(uint16_t board)
{
    for (const BoardRow &b : kBoards)
        if (b.id == board)
            return b.env;
    return nullptr;
}

bool target(uint16_t board, oafe::Target &out)
{
    for (const BoardRow &b : kBoards)
        if (b.id == board)
        {
            out = oafe::Target{b.id, b.appBase, b.appMax};
            return true;
        }
    return false;
}

size_t assetName(uint16_t board, char *out, size_t cap)
{
    const char *env = boardEnv(board);
    if (!env)
        return 0;
    const int n = std::snprintf(out, cap, "robin-%s-firmware.bin", env);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

Offer offer(const FwInfo *robin, const char *available)
{
    if (!robin)
        return Offer::Unknown;
    if (!robin->loader)
        return Offer::NoLoader;
    if (!robin->official)
        return Offer::Custom;
    updapi::Version a{}, r{};
    if (!available || !updapi::parseVersion(available, std::strlen(available), a) ||
        !updapi::parseVersion(robin->version, std::strlen(robin->version), r))
        return Offer::None;
    const int c = updapi::compare(a, r);
    return c > 0 ? Offer::Newer : c == 0 ? Offer::Same : Offer::Older;
}

const char *offerName(Offer o)
{
    static const char *const kNames[] = {"unknown", "noloader", "custom", "none", "older", "same", "newer"};
    return kNames[static_cast<uint8_t>(o)];
}

const char *startRefusal(const StartCheck &c)
{
    if (c.otherJob)
        return "busy";
    if (!c.quiet || c.camBusy || c.focusMoving)
        return "mount busy";
    if (!c.official)
        return "custom";  // only release images go over the bridge; a custom build goes on with the installer
    if (c.robin)
    {
        if (!c.robin->loader)
            return "noloader";
        if (!c.robin->official)
            return "custom";
        if (c.robin->board != c.imageBoard)
            return "board";
        if (updapi::versionAllowed(c.imageVersion, c.robin->version, c.downgrade) != updapi::Allow::Ok)
            return "older";
    }
    else if (!boardEnv(c.imageBoard))
        return "board";
    return nullptr;
}

const char *recoveryRefusal(Probe xnv, Probe gvp, const char *lastVersion, const char *imageVersion, bool downgrade)
{
    if (xnv == Probe::NotSent || gvp == Probe::NotSent)
        return "mount busy";
    if (xnv == Probe::Reply || gvp == Probe::Reply)
        return "noloader";
    if (lastVersion && lastVersion[0] && updapi::versionAllowed(imageVersion, lastVersion, downgrade) != updapi::Allow::Ok)
        return "older";
    return nullptr;
}

const char *allStepName(AllStep s)
{
    static const char *const kNames[] = {"drive", "link", "install", "restart"};
    return kNames[static_cast<uint8_t>(s) & 3];
}

AllPlan allPlan(const char *link, const FwInfo *drive, const char *release, bool downgrade)
{
    AllPlan p;
    p.refusal = !drive ? "norobin" : !drive->loader ? "noloader" : !drive->official ? "custom" : nullptr;
    if (p.refusal)
        return p;
    updapi::Version r{}, l{}, d{};
    if (!release || !link || !updapi::parseVersion(release, std::strlen(release), r) ||
        !updapi::parseVersion(link, std::strlen(link), l) || !updapi::parseVersion(drive->version, std::strlen(drive->version), d))
    {
        p.refusal = "internal";
        return p;
    }
    const int cl = updapi::compare(r, l), cd = updapi::compare(r, d);
    if ((cl < 0 || cd < 0) && !downgrade)
    {
        p.refusal = "older";
        return p;
    }
    p.link  = cl != 0;
    p.drive = cd != 0;
    return p;
}

int allSteps(const AllPlan &p)
{
    return (p.link ? 2 : 0) + (p.drive ? 2 : 0);
}

int allStepNo(const AllPlan &p, AllStep s)
{
    const int d = p.drive ? 1 : 0, l = p.link ? 1 : 0;
    switch (s)
    {
        case AllStep::Drive: return d;
        case AllStep::Link: return l ? d + 1 : 0;
        case AllStep::Install: return d ? l + 2 : 0;
        case AllStep::Restart: return l ? allSteps(p) : 0;
    }
    return 0;
}

bool driveBehind(const FwInfo *drive, const char *link, const char *latest)
{
    updapi::Version d{}, v{};
    if (!drive || !updapi::parseVersion(drive->version, std::strlen(drive->version), d))
        return false;
    const auto older = [&](const char *s) { return s && updapi::parseVersion(s, std::strlen(s), v) && updapi::compare(d, v) < 0; };
    return older(link) || older(latest);
}

bool parseRow(const char *reply, size_t n, Row &out)
{
    if (n < 2 || reply[n - 1] != '#')
        return false;
    std::string raw(reply, n - 1);
    // id, type, min, max, def, value, group, key
    std::vector<std::string> f;
    size_t start = 0;
    for (int i = 0; i < 8; ++i)
    {
        const size_t comma = raw.find(',', start);
        f.push_back(raw.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }
    if (f.size() < 8 || f[0].empty() || f[7].empty())
        return false;
    char *e    = nullptr;
    const long id = std::strtol(f[0].c_str(), &e, 10);
    if (*e || id < 0 || id > 999)
        return false;
    const long v = std::strtol(f[5].c_str(), &e, 10);
    if (f[5].empty() || *e)
        return false;
    for (char c : f[7])
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    out.id    = static_cast<int>(id);
    out.value = v;
    out.key   = f[7];
    out.raw   = raw;
    return true;
}

std::string stampOf(uint64_t utcMs)
{
    if (!utcMs)
        return "";
    // Civil date from days since 1970 (Howard Hinnant's algorithm).
    const int64_t secs = static_cast<int64_t>(utcMs / 1000);
    int64_t z          = secs / 86400 + 719468;
    const int64_t era  = z / 146097;
    const int64_t doe  = z - era * 146097;
    const int64_t yoe  = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy  = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp   = (5 * doy + 2) / 153;
    const int64_t d    = doy - (153 * mp + 2) / 5 + 1;
    const int64_t m    = mp < 10 ? mp + 3 : mp - 9;
    const int64_t y    = yoe + era * 400 + (m <= 2 ? 1 : 0);
    const int64_t sod  = secs % 86400;
    char b[24];
    std::snprintf(b, sizeof b, "%04d%02d%02d-%02d%02d%02d", static_cast<int>(y), static_cast<int>(m), static_cast<int>(d),
                  static_cast<int>(sod / 3600), static_cast<int>(sod / 60 % 60), static_cast<int>(sod % 60));
    return b;
}

std::string backupName(uint64_t utcMs, uint32_t tag)
{
    if (utcMs)
        return "robin-settings-" + stampOf(utcMs) + ".json";
    char b[48];
    std::snprintf(b, sizeof b, "robin-settings-nodate-%lu.json", static_cast<unsigned long>(tag));
    return b;
}

std::string backupJson(const FwInfo *robin, const char *stamp, const std::vector<Row> &rows)
{
    std::string j = "{\"format\":1,\"utc\":\"" + esc(stamp ? stamp : "") + "\",\"firmware\":";
    if (robin)
    {
        char b[96];
        std::snprintf(b, sizeof b, "{\"version\":\"%s\",\"board\":%u,\"official\":%s}", robin->version,
                      static_cast<unsigned>(robin->board), robin->official ? "true" : "false");
        j += b;
    }
    else
        j += "null";
    j += ",\"rows\":[";
    for (size_t i = 0; i < rows.size(); ++i)
    {
        char b[48];
        std::snprintf(b, sizeof b, "%s{\"id\":%d,\"value\":%ld,", i ? "," : "", rows[i].id, rows[i].value);
        j += b;
        j += "\"key\":\"" + esc(rows[i].key) + "\",\"row\":\"" + esc(rows[i].raw) + "\"}";
    }
    return j + "]}\n";
}

std::vector<std::string> diff(const std::vector<Row> &before, const std::vector<Row> &after, size_t max)
{
    std::vector<std::string> out;
    auto find = [](const std::vector<Row> &v, const std::string &k) -> const Row * {
        for (const Row &r : v)
            if (r.key == k)
                return &r;
        return nullptr;
    };
    for (const Row &b : before)
    {
        const Row *a = find(after, b.key);
        if (!a || a->value != b.value)
            out.push_back(b.key + " " + std::to_string(b.value) + "->" + (a ? std::to_string(a->value) : std::string("-")));
    }
    for (const Row &a : after)
        if (!find(before, a.key))
            out.push_back(a.key + " -->" + std::to_string(a.value));
    if (out.size() > max)
        out.resize(max);
    return out;
}

bool ringEndHours(const char *reply, size_t n, double &hours)
{
    std::string s(reply ? reply : "", reply ? n : 0);
    if (s.empty() || s.back() != '#')
        s += '#';
    Row r;
    if (!parseRow(s.data(), s.size(), r) || r.id != kRaPhysRowId || r.key != "raphys" || r.value <= 0)
        return false;
    hours = r.value / 100.0;
    return true;
}

bool validBackupName(const char *name)
{
    static constexpr char kPre[] = "robin-settings-", kSuf[] = ".json";
    if (!name)
        return false;
    const size_t n = std::strlen(name), pre = sizeof(kPre) - 1, suf = sizeof(kSuf) - 1;
    if (n > 64 || n <= pre + suf || std::strncmp(name, kPre, pre) != 0 || std::strcmp(name + n - suf, kSuf) != 0)
        return false;
    for (size_t i = pre; i < n - suf; ++i)
    {
        const char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    }
    return true;
}

std::string backupListJson(std::vector<std::string> names)
{
    std::vector<std::string> ok;
    for (const std::string &n : names)
        if (validBackupName(n.c_str()))
            ok.push_back(n);
    // Newest first: dated names sort by their stamp; the "nodate" ones after them.
    std::sort(ok.begin(), ok.end(), [](const std::string &a, const std::string &b) {
        const bool na = a.find("-nodate-") != std::string::npos, nb = b.find("-nodate-") != std::string::npos;
        if (na != nb)
            return nb;
        return a > b;
    });
    std::string j = "{\"files\":[";
    for (size_t i = 0; i < ok.size(); ++i)
        j += std::string(i ? "," : "") + "\"" + esc(ok[i]) + "\"";
    return j + "]}";
}

bool parseBackup(const char *json, size_t n, std::vector<Row> &out)
{
    out.clear();
    const std::string s(json ? json : "", json ? n : 0);
    if (s.find("\"format\":1") == std::string::npos)
        return false;
    size_t at = s.find("\"rows\":[");
    if (at == std::string::npos)
        return false;
    for (;;)
    {
        const size_t obj = s.find("{\"id\":", at);
        if (obj == std::string::npos)
            break;
        const size_t end = s.find('}', obj);
        if (end == std::string::npos)
            return false;
        const std::string o = s.substr(obj, end - obj);
        const size_t v = o.find("\"value\":"), k = o.find("\"key\":\"");
        if (v == std::string::npos || k == std::string::npos)
            return false;
        char *e = nullptr;
        const long value = std::strtol(o.c_str() + v + 8, &e, 10);
        if (e == o.c_str() + v + 8)
            return false;
        const size_t ks = k + 7, ke = o.find('"', ks);
        if (ke == std::string::npos || ke == ks)
            return false;
        Row r;
        r.id    = static_cast<int>(std::strtol(o.c_str() + 6, nullptr, 10));
        r.value = value;
        r.key   = o.substr(ks, ke - ks);
        for (char c : r.key)
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
                return false;
        out.push_back(r);
        at = end;
    }
    return !out.empty();
}

namespace
{
// min and max of a current row: fields 2 and 3 of its raw :XCL text.
bool rowRange(const Row &r, long &mn, long &mx)
{
    size_t p = r.raw.find(',');
    if (p == std::string::npos || (p = r.raw.find(',', p + 1)) == std::string::npos)
        return false;
    char *e = nullptr;
    mn = std::strtol(r.raw.c_str() + p + 1, &e, 10);
    if (*e != ',')
        return false;
    mx = std::strtol(e + 1, &e, 10);
    return *e == ',';
}
}  // namespace

RestorePlan restorePlan(const std::vector<Row> &backup, const std::vector<Row> &current)
{
    RestorePlan p;
    for (const Row &b : backup)
    {
        const Row *c = nullptr;
        for (const Row &r : current)
            if (r.key == b.key)
                c = &r;
        long mn = 0, mx = 0;
        if (!c)
            p.skipped.push_back(b.key);
        else if (!rowRange(*c, mn, mx) || b.value < mn || b.value > mx || b.value < -9999 || b.value > 9999)
            p.skipped.push_back(b.key + "=" + std::to_string(b.value));
        else if (c->value == b.value)
            ++p.same;
        else
            p.sets.emplace_back(c->id, b.value);
    }
    return p;
}

size_t setCommand(int id, long value, char *out, size_t cap)
{
    if (id < 0 || id > 999 || value < -9999 || value > 9999)
        return 0;
    const int n = std::snprintf(out, cap, ":XCS%d,%ld#", id, value);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

std::string statusJson(const Status &s)
{
    char b[96];
    std::string j = std::string("{\"phase\":\"") + s.phase + "\"";
    std::snprintf(b, sizeof b, ",\"percent\":%u", static_cast<unsigned>(s.percent));
    j += b;
    j += ",\"robin\":";
    if (s.robin)
    {
        std::snprintf(b, sizeof b, "{\"version\":\"%s\",\"board\":%u,\"official\":%s,\"loader\":%s}", s.robin->version,
                      static_cast<unsigned>(s.robin->board), s.robin->official ? "true" : "false", s.robin->loader ? "true" : "false");
        j += b;
    }
    else
        j += "null";
    j += std::string(",\"available\":\"") + esc(s.available ? s.available : "") + "\"";
    j += std::string(",\"card\":\"") + esc(s.card ? s.card : "") + "\",\"cardOfficial\":" + (s.cardOfficial ? "true" : "false");
    j += std::string(",\"offer\":\"") + offerName(offer(s.robin, s.available)) + "\"";
    if (s.error)
        j += std::string(",\"error\":\"") + esc(s.error) + "\"";
    j += std::string(",\"backup\":\"") + esc(s.backup ? s.backup : "") + "\",\"diff\":[";
    if (s.diff)
        for (size_t i = 0; i < s.diff->size(); ++i)
            j += std::string(i ? "," : "") + "\"" + esc((*s.diff)[i]) + "\"";
    j += std::string("],\"quiet\":") + (s.quiet ? "true" : "false") + ",\"internet\":" + (s.internet ? "true" : "false");
    j += std::string(",\"restore\":\"") + esc(s.restore ? s.restore : "") + "\"";
    if (s.restoreError)
        j += std::string(",\"restoreError\":\"") + esc(s.restoreError) + "\"";
    j += ",\"restoreSet\":" + std::to_string(s.restoreSet) + ",\"restoreSkipped\":[";
    if (s.restoreSkipped)
        for (size_t i = 0; i < s.restoreSkipped->size(); ++i)
            j += std::string(i ? "," : "") + "\"" + esc((*s.restoreSkipped)[i]) + "\"";
    j += std::string("],\"bridgeOfficial\":") + (s.bridgeOfficial ? "true" : "false");
    j += std::string(",\"channel\":\"") + esc(s.channel ? s.channel : "stable") + "\"";
    const char *ap = s.allPhase ? s.allPhase : "idle";
    // no steps while idle or looking the release up
    const int no = std::strcmp(ap, "idle") != 0 && std::strcmp(ap, "checking") != 0 ? allStepNo(s.allPlan, s.allStep) : 0;
    std::snprintf(b, sizeof b, "\",\"step\":%d,\"steps\":%d,\"name\":\"%s\",\"percent\":%u", no, no ? allSteps(s.allPlan) : 0,
                  no ? allStepName(s.allStep) : "", static_cast<unsigned>(s.allPercent));
    j += std::string(",\"all\":{\"phase\":\"") + esc(ap) + b;
    j += std::string(",\"link\":") + (s.allPlan.link ? "true" : "false") + ",\"drive\":" + (s.allPlan.drive ? "true" : "false");
    if (s.allError)
        j += std::string(",\"error\":\"") + esc(s.allError) + "\"";
    j += "}}";
    return j;
}
}  // namespace bridge::robinfw
