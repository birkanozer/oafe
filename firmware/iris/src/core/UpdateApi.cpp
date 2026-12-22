#include "core/UpdateApi.hpp"

#include <cstdio>
#include <initializer_list>
#include <cstring>

#include "core/ImageSig.hpp"
#include "core/JsonLite.hpp"

namespace iris::updapi
{
namespace
{
const char *phaseName(Phase p)
{
    switch (p)
    {
        case Phase::Idle: return "idle";
        case Phase::Checking: return "checking";
        case Phase::Downloading: return "downloading";
        case Phase::Verifying: return "verifying";
        case Phase::Done: return "done";
        case Phase::Failed: return "failed";
    }
    return "idle";
}

// Reads 1..3 digits at s[i], moves i past them.
bool number(const char *s, size_t n, size_t &i, uint16_t &out)
{
    size_t d = 0;
    uint16_t v = 0;
    for (; i < n && d < 4 && s[i] >= '0' && s[i] <= '9'; ++i, ++d)
        v = static_cast<uint16_t>(v * 10 + (s[i] - '0'));
    out = v;
    return d >= 1 && d <= 3;
}
}  // namespace

bool parseVersion(const char *s, size_t n, Version &out)
{
    if (s == nullptr)
        return false;
    size_t i = (n > 0 && s[0] == 'v') ? 1 : 0;
    Version v{};
    if (!number(s, n, i, v.major) || i >= n || s[i++] != '.' || !number(s, n, i, v.minor) || i >= n || s[i++] != '.' ||
        !number(s, n, i, v.patch))
        return false;
    static constexpr char kBeta[] = "-beta.";
    constexpr size_t kBetaLen     = sizeof(kBeta) - 1;
    if (i < n)
    {
        if (n - i <= kBetaLen || std::memcmp(s + i, kBeta, kBetaLen) != 0)
            return false;
        i += kBetaLen;
        if (s[i] == '0' || !number(s, n, i, v.beta) || v.beta == 0)
            return false;
    }
    if (i != n)
        return false;
    out = v;
    return true;
}

int compare(const Version &a, const Version &b)
{
    if (a.major != b.major)
        return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor)
        return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch)
        return a.patch < b.patch ? -1 : 1;
    if (a.beta != b.beta)  // a stable release (0) is newer than any of its betas
    {
        if (a.beta == 0 || b.beta == 0)
            return a.beta == 0 ? 1 : -1;
        return a.beta < b.beta ? -1 : 1;
    }
    return 0;
}

bool formatVersion(const Version &v, char *out, size_t cap)
{
    const int n = v.beta ? std::snprintf(out, cap, "%u.%u.%u-beta.%u", v.major, v.minor, v.patch, v.beta)
                         : std::snprintf(out, cap, "%u.%u.%u", v.major, v.minor, v.patch);
    return n > 0 && static_cast<size_t>(n) < cap;
}

const char *channelName(Channel c)
{
    return c == Channel::Beta ? "beta" : "stable";
}

bool parseChannel(const char *s, size_t n, Channel &out)
{
    if (s && n == 6 && std::memcmp(s, "stable", 6) == 0)
        out = Channel::Stable;
    else if (s && n == 4 && std::memcmp(s, "beta", 4) == 0)
        out = Channel::Beta;
    else
        return false;
    return true;
}

bool inChannel(const Version &v, Channel c)
{
    return c == Channel::Beta || v.beta == 0;
}

bool validTag(const char *s, size_t n)
{
    Version v;
    return s != nullptr && n > 0 && s[0] == 'v' && parseVersion(s, n, v);
}

bool tagFromLocation(const char *loc, char *tag, size_t cap)
{
    static constexpr char kMark[] = "/releases/tag/";
    const char *p = loc ? std::strstr(loc, kMark) : nullptr;
    if (!p)
        return false;
    p += sizeof(kMark) - 1;
    const size_t n = std::strcspn(p, "?#/ \r\n");
    if (p[n] == '/' || !validTag(p, n) || n + 1 > cap)
        return false;
    std::memcpy(tag, p, n);
    tag[n] = '\0';
    return true;
}

void TagScan::feed(const char *p, size_t n)
{
    static constexpr char kMark[] = "/releases/tag/";
    constexpr size_t kMarkLen     = sizeof(kMark) - 1;
    constexpr size_t kTagMax      = 24;  // longer tag text is not a firmware tag
    std::string w                 = tail_;
    w.append(p, n);
    size_t keep = w.size() > kMarkLen - 1 ? w.size() - (kMarkLen - 1) : 0;  // a mark may begin in the last bytes
    for (size_t at = w.find(kMark); at != std::string::npos; at = w.find(kMark, at + 1))
    {
        const size_t t   = at + kMarkLen;
        const size_t end = w.find_first_of("\"'?#/ \r\n<>&", t);
        if (end == std::string::npos)
        {
            if (w.size() - t <= kTagMax)
                keep = at < keep ? at : keep;  // the tag goes on in the next piece
            break;
        }
        Version v{};
        if (end - t > 0 && w[t] == 'v' && parseVersion(w.data() + t, end - t, v) && inChannel(v, channel_) &&
            (!have_ || compare(v, best_) > 0))
        {
            best_ = v;
            have_ = true;
        }
    }
    tail_ = w.substr(keep);
}

bool TagScan::best(char *tag, size_t cap) const
{
    if (!have_ || cap < 2)
        return false;
    tag[0] = 'v';
    return formatVersion(best_, tag + 1, cap - 1);
}

size_t feedUrl(const char *repo, char *out, size_t cap)
{
    const int n = std::snprintf(out, cap, "https://github.com/%s/releases.atom", repo);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

Cmd parseCmd(const char *json, size_t n, char *tag, size_t cap, bool &downgrade, Channel *channel)
{
    bool check = false, foundCheck = false, foundGh = false, down = false, foundDown = false, foundCh = false;
    char gh[kTagCap], ch[8];
    if (!jsonFlatBool(json, n, "check", check, foundCheck) || !jsonFlatString(json, n, "github", gh, sizeof(gh), foundGh) ||
        !jsonFlatBool(json, n, "downgrade", down, foundDown) || !jsonFlatString(json, n, "channel", ch, sizeof(ch), foundCh))
        return Cmd::Invalid;
    if (foundCh)  // the channel alone
    {
        Channel c;
        if (foundCheck || foundGh || foundDown || !parseChannel(ch, std::strlen(ch), c))
            return Cmd::Invalid;
        if (channel)
            *channel = c;
        return Cmd::SetChannel;
    }
    if (foundCheck == foundGh || (foundCheck && foundDown))  // neither or both; a check installs nothing
        return Cmd::Invalid;
    downgrade = down;
    if (foundCheck)
        return check ? Cmd::Check : Cmd::Invalid;
    if (std::strcmp(gh, "latest") == 0)
        return Cmd::Latest;
    const size_t len = std::strlen(gh);
    if (!validTag(gh, len) || len + 1 > cap)
        return Cmd::Invalid;
    std::memcpy(tag, gh, len + 1);
    return Cmd::Tag;
}

bool parseSigFile(const char *s, size_t n, char *version, size_t cap, uint8_t sig[64])
{
    if (s == nullptr)
        return false;
    size_t c = 0;
    while (c < n && c <= kVersionMax && s[c] != ':')
        ++c;
    Version v;
    if (c >= n || s[c] != ':' || c > kSignedVersionMax || c + 1 > cap || !parseVersion(s, c, v) || s[0] == 'v' ||
        !imagesig::parseSigHex(s + c + 1, n - c - 1, sig))
        return false;
    std::memcpy(version, s, c);
    version[c] = '\0';
    return true;
}

Allow versionAllowed(const char *image, const char *current, bool downgrade)
{
    Version a{}, b{};
    if (!image || !current || !parseVersion(image, std::strlen(image), a) || !parseVersion(current, std::strlen(current), b))
        return Allow::Bad;
    return compare(a, b) > 0 || downgrade ? Allow::Ok : Allow::NotNewer;
}

size_t latestUrl(const char *repo, char *out, size_t cap)
{
    const int n = std::snprintf(out, cap, "https://github.com/%s/releases/latest", repo);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t assetUrl(const char *repo, const char *tag, const char *asset, char *out, size_t cap)
{
    const int n = std::snprintf(out, cap, "https://github.com/%s/releases/download/%s/%s", repo, tag, asset);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

bool hostOf(const char *url, char *out, size_t cap)
{
    const char *p = url ? std::strstr(url, "://") : nullptr;
    if (!p)
        return false;
    p += 3;
    size_t n = 0;
    while (p[n] && p[n] != '/' && p[n] != ':' && p[n] != '?' && p[n] != '#')
        ++n;
    if (n == 0 || n >= cap)
        return false;
    std::memcpy(out, p, n);
    out[n] = '\0';
    return true;
}

bool retryOpen(int status)
{
    return status == -1;
}

size_t statusJson(const Status &s, const char *current, char *out, size_t cap)
{
    // "newer": the latest release is newer than this Iris (false until a check found one).
    Version cur{}, lat{};
    const bool both  = parseVersion(current, std::strlen(current), cur) && parseVersion(s.latest, std::strlen(s.latest), lat);
    const bool newer = both && compare(lat, cur) > 0;
    const bool ahead = both && compare(lat, cur) < 0;
    char err[48] = "";
    if (s.phase == Phase::Failed && s.error)
        std::snprintf(err, sizeof(err), ",\"error\":\"%s\"", s.error);  // fixed ASCII codes, no escaping needed
    const int n = std::snprintf(out, cap,
                                "{\"phase\":\"%s\",\"current\":\"%s\",\"latest\":\"%s\",\"newer\":%s,\"got\":%lu,"
                                "\"total\":%lu,\"internet\":%s,\"quiet\":%s,\"rebooting\":%s,\"channel\":\"%s\","
                                "\"official\":%s,\"ahead\":%s%s}",
                                phaseName(s.phase), current, s.latest, newer ? "true" : "false",
                                static_cast<unsigned long>(s.got), static_cast<unsigned long>(s.total),
                                s.internet ? "true" : "false", s.quiet ? "true" : "false", s.rebooting ? "true" : "false",
                                channelName(s.channel), s.official ? "true" : "false", ahead ? "true" : "false", err);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t drainStep(size_t left, size_t budget, size_t chunk)
{
    size_t w = left < chunk ? left : chunk;
    return w < budget ? w : budget;
}

bool uploadTooSlow(uint32_t elapsedMs, size_t received, uint32_t limitMs, uint32_t minRate)
{
    return elapsedMs >= limitMs ||
           (elapsedMs >= 10000 && static_cast<uint64_t>(received) * 1000 < static_cast<uint64_t>(minRate) * elapsedMs);
}

size_t timedStep(size_t left, uint32_t elapsedMs, uint32_t limitMs, size_t chunk)
{
    return elapsedMs >= limitMs ? 0 : left < chunk ? left : chunk;
}

uint32_t pageSendMs(size_t bytes) { return 10000u + static_cast<uint32_t>(static_cast<uint64_t>(bytes) * 1000u / 2048u); }

bool OnlineTimer::due(bool up, uint32_t now)
{
    if (!up)
    {
        up_ = false;
        return false;
    }
    if (!up_)
    {
        up_    = true;
        armed_ = true;
        next_  = now;
    }
    return armed_ && static_cast<int32_t>(now - next_) >= 0;
}

void OnlineTimer::ran(Result r, uint32_t now)
{
    switch (r)
    {
    case Result::Ok:
        armed_ = period_ != 0;
        next_  = now + period_;
        break;
    case Result::Busy:
        next_ = now + busy_;
        break;
    case Result::Soft:
        next_ = now + retry_;
        break;
    case Result::Hard:
        armed_ = false;
        break;
    }
}

OnlineTimer::Result resultOf(const char *error)
{
    if (!error)
        return OnlineTimer::Result::Ok;
    if (std::strcmp(error, "busy") == 0 || std::strcmp(error, "mount busy") == 0 || std::strcmp(error, "session") == 0)
        return OnlineTimer::Result::Busy;
    for (const char *soft : {"net", kTlsNoMemory, "ratelimit", "github", "server", "memory", "offline"})
        if (std::strcmp(error, soft) == 0)
            return OnlineTimer::Result::Soft;
    return OnlineTimer::Result::Hard;
}

bool tlsNoMemory(int espErr, int mbedErr)
{
    if (espErr == 0x101)  // ESP_ERR_NO_MEM
        return true;
    const unsigned v = mbedErr < 0 ? 0u - static_cast<unsigned>(mbedErr) : static_cast<unsigned>(mbedErr);
    if (v == 0 || v > 0x7FFF)
        return false;
    // The *_ALLOC_FAILED codes of the prebuilt mbedTLS (include/mbedtls/mbedtls/include/mbedtls/*.h).
    const unsigned high = v & 0x7F80u, low = v & 0x007Fu;
    for (unsigned h : {0x7F00u /*SSL*/, 0x2880u /*X509*/, 0x3F80u /*PK*/, 0x4D80u /*ECP*/, 0x5180u /*MD*/,
                       0x6180u /*CIPHER*/, 0x1180u /*PEM*/, 0x5780u /*PKCS7*/, 0x3400u /*DHM*/})
        if (high == h)
            return true;
    for (unsigned l : {0x0010u /*MPI*/, 0x006Au /*ASN1*/, 0x0017u /*LMS*/})
        if (low == l)
            return true;
    return false;
}
}  // namespace iris::updapi
