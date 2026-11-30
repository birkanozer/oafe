#include "core/UpdateApi.hpp"

#include <cstdio>
#include <cstring>

#include "core/ImageSig.hpp"
#include "core/JsonLite.hpp"

namespace bridge::updapi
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
        !number(s, n, i, v.patch) || i != n)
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
    return 0;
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

Cmd parseCmd(const char *json, size_t n, char *tag, size_t cap, bool &downgrade)
{
    bool check = false, foundCheck = false, foundGh = false, down = false, foundDown = false;
    char gh[16];
    if (!jsonFlatBool(json, n, "check", check, foundCheck) || !jsonFlatString(json, n, "github", gh, sizeof(gh), foundGh) ||
        !jsonFlatBool(json, n, "downgrade", down, foundDown))
        return Cmd::Invalid;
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
    while (c < n && c < 12 && s[c] != ':')
        ++c;
    Version v;
    if (c >= n || s[c] != ':' || c + 1 > cap || !parseVersion(s, c, v) || s[0] == 'v' ||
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

size_t statusJson(const Status &s, const char *current, char *out, size_t cap)
{
    // "newer": the latest release is newer than this bridge (false until a check found one).
    Version cur{}, lat{};
    const bool newer = parseVersion(current, std::strlen(current), cur) &&
                       parseVersion(s.latest, std::strlen(s.latest), lat) && compare(lat, cur) > 0;
    char err[48] = "";
    if (s.phase == Phase::Failed && s.error)
        std::snprintf(err, sizeof(err), ",\"error\":\"%s\"", s.error);  // fixed ASCII codes, no escaping needed
    const int n = std::snprintf(out, cap,
                                "{\"phase\":\"%s\",\"current\":\"%s\",\"latest\":\"%s\",\"newer\":%s,\"got\":%lu,"
                                "\"total\":%lu,\"internet\":%s,\"quiet\":%s,\"rebooting\":%s%s}",
                                phaseName(s.phase), current, s.latest, newer ? "true" : "false",
                                static_cast<unsigned long>(s.got), static_cast<unsigned long>(s.total),
                                s.internet ? "true" : "false", s.quiet ? "true" : "false", s.rebooting ? "true" : "false", err);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t drainStep(size_t left, size_t budget, size_t chunk)
{
    size_t w = left < chunk ? left : chunk;
    return w < budget ? w : budget;
}
}  // namespace bridge::updapi
