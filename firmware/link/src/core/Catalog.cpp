#include "core/Catalog.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bridge::catapi
{
namespace
{
int hexVal(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
bool space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
}  // namespace

uint64_t expectedBytes(const CatFile &f)
{
    return static_cast<uint64_t>(catStarsOffset(f)) + static_cast<uint64_t>(kCatStarBytes) * f.stars;
}

bool checkHead(const uint8_t *p, size_t n, uint64_t total, CatFile &out)
{
    CatFile f{};
    if (!catParseHeader(p, n, f) || expectedBytes(f) != total)
        return false;
    out = f;
    return true;
}

void headSource(const uint8_t *p, size_t n, char *out, size_t cap)
{
    size_t k = 0;
    for (size_t i = 32; i < 64 && i < n && k + 1 < cap && p[i]; ++i)
    {
        const char c = static_cast<char>(p[i]);
        out[k++]     = (p[i] >= 0x20 && p[i] < 0x7f && c != '"' && c != '\\') ? c : '?';
    }
    if (cap)
        out[k] = '\0';
}

bool parseSha(const char *s, size_t n, uint8_t out[32])
{
    if (!s)
        return false;
    size_t i = 0;
    while (i < n && space(s[i]))
        ++i;
    if (n - i < 64)
        return false;
    uint8_t tmp[32];
    for (size_t k = 0; k < 32; ++k)
    {
        const int hi = hexVal(s[i + 2 * k]), lo = hexVal(s[i + 2 * k + 1]);
        if (hi < 0 || lo < 0)
            return false;
        tmp[k] = static_cast<uint8_t>(hi << 4 | lo);
    }
    if (i + 64 < n && !space(s[i + 64]))
        return false;
    std::memcpy(out, tmp, 32);
    return true;
}

void shaHex(const uint8_t sha[32], char out[65])
{
    static const char kHex[] = "0123456789abcdef";
    for (size_t k = 0; k < 32; ++k)
    {
        out[2 * k]     = kHex[sha[k] >> 4];
        out[2 * k + 1] = kHex[sha[k] & 15];
    }
    out[64] = '\0';
}

size_t sidecarText(const uint8_t sha[32], uint64_t size, long long mtime, char *out, size_t cap)
{
    char hex[65];
    shaHex(sha, hex);
    const int n = std::snprintf(out, cap, "%s  stars.bin\n%lu %lld\n", hex, static_cast<unsigned long>(size), mtime);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

bool parseSidecar(const char *s, size_t n, uint8_t sha[32], uint64_t &size, long long &mtime)
{
    uint8_t h[32];
    if (!parseSha(s, n, h))
        return false;
    const char *nl = static_cast<const char *>(std::memchr(s, '\n', n));
    if (!nl)
        return false;
    char line[48];
    const size_t rest = n - static_cast<size_t>(nl + 1 - s);
    if (rest == 0 || rest >= sizeof(line))
        return false;
    std::memcpy(line, nl + 1, rest);
    line[rest] = '\0';
    unsigned long sz = 0;
    long mt          = 0;
    char tail             = 0;
    const int got         = std::sscanf(line, "%lu %ld%c", &sz, &mt, &tail);
    if (got < 2 || (got == 3 && !space(tail)))
        return false;
    std::memcpy(sha, h, 32);
    size  = sz;
    mtime = mt;
    return true;
}

Piece pieceVerdict(uint64_t offset, size_t len, uint64_t total, bool active, uint64_t activeTotal, uint64_t got,
                   size_t pieceMax, uint64_t maxBytes)
{
    if (len == 0 || len > pieceMax || total < kCatHeaderBytes || total > maxBytes || offset > total ||
        len > total - offset)
        return Piece::Bad;
    if (offset == 0)
        return len >= kCatHeaderBytes ? Piece::Start : Piece::Bad;
    if (!active || total != activeTotal || offset != got)
        return Piece::Offset;
    return Piece::Next;
}


const char *startVerdict(const Gate &g, bool build, uint64_t bytes)
{
    if (!g.mounted)
        return "nocard";
    if (g.session)
        return "session";
    if (g.busy)
        return "busy";
    if (build && !g.internet)
        return "offline";
    if (build && !g.quiet)
        return "mount busy";
    constexpr uint64_t kMarginMB = 8;
    if (bytes && (bytes >> 20) + 1 + kMarginMB > g.freeMB)
        return "space";
    return nullptr;
}

const char *phaseName(Phase p)
{
    switch (p)
    {
    case Phase::Upload:
        return "upload";
    case Phase::Build:
        return "build";
    case Phase::Waiting:
        return "waiting";
    case Phase::Done:
        return "done";
    case Phase::Failed:
        return "failed";
    case Phase::Idle:
        break;
    }
    return "idle";
}

size_t statusJson(const Status &s, size_t piece, char *out, size_t cap)
{
    char err[48] = "";
    if ((s.phase == Phase::Failed || s.phase == Phase::Waiting) && s.error)
        std::snprintf(err, sizeof(err), ",\"error\":\"%s\"", s.error);
    char obj[320];
    std::snprintf(obj, sizeof(obj),
                  ",\"what\":\"%s\",\"objects\":{\"present\":%s,\"count\":%lu,\"bytes\":%lu,\"source\":\"%s\",\"sha\":\"%s\","
                  "\"time\":%lld,\"ver\":%lu},\"ids\":{\"present\":%s,\"stars\":%lu}",
                  s.what ? s.what : "stars", s.objPresent ? "true" : "false",
                  static_cast<unsigned long>(s.objPresent ? s.objCount : 0),
                  static_cast<unsigned long>(s.objPresent ? s.objBytes : 0), s.objPresent ? s.objSource : "",
                  s.objPresent ? s.objSha : "", s.objPresent ? s.objTime : 0LL,
                  static_cast<unsigned long>(s.objPresent ? s.objVer : 0), s.idsPresent ? "true" : "false",
                  static_cast<unsigned long>(s.idsPresent ? s.idsStars : 0));
    const int n = std::snprintf(
        out, cap,
        "{\"card\":%s,\"present\":%s,\"stars\":%lu,\"bytes\":%lu,\"mag\":%.1f,\"source\":\"%s\",\"sha\":\"%s\","
        "\"phase\":\"%s\",\"got\":%lu,\"total\":%lu,\"step\":\"%s\",\"file\":%u,\"files\":%u,\"found\":%lu,"
        "\"eta\":%lu,\"internet\":%s,\"piece\":%lu%s%s}",
        s.card ? "true" : "false", s.present ? "true" : "false", static_cast<unsigned long>(s.present ? s.stars : 0),
        static_cast<unsigned long>(s.present ? s.bytes : 0), s.present ? static_cast<double>(s.mag) : 0.0,
        s.present ? s.source : "", s.present ? s.sha : "", phaseName(s.phase), static_cast<unsigned long>(s.got),
        static_cast<unsigned long>(s.total), s.assembling ? "assemble" : "download",
        static_cast<unsigned>(s.file), static_cast<unsigned>(s.files), static_cast<unsigned long>(s.found),
        static_cast<unsigned long>(s.etaS), s.internet ? "true" : "false", static_cast<unsigned long>(piece), err, obj);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}
}  // namespace bridge::catapi
