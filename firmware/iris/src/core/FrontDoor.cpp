#include "core/FrontDoor.hpp"

#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/OriginCheck.hpp"

namespace iris::door
{
namespace
{
constexpr size_t kPathMax = 512;  // esp_http_server's own limit (CONFIG_HTTPD_MAX_URI_LEN)

bool isHost(const char *p, size_t n)
{
    static constexpr char kName[] = "host:";
    for (size_t i = 0; i < sizeof(kName) - 1; ++i)
        if (i >= n || (p[i] >= 'A' && p[i] <= 'Z' ? p[i] + 32 : p[i]) != kName[i])
            return false;
    return true;
}

// The first Host header's value into `out`; "" when there is none or it does not fit.
void hostOf(const char *head, size_t n, char *out, size_t cap)
{
    out[0]          = '\0';
    const char *end = head + n;
    for (const char *line = head;;)
    {
        const char *eol = static_cast<const char *>(std::memchr(line, '\n', static_cast<size_t>(end - line)));
        if (!eol)
            return;  // a line without its end is not trusted
        if (isHost(line, static_cast<size_t>(eol - line)))
        {
            const char *v = line + 5, *w = eol;
            while (v < w && (*v == ' ' || *v == '\t'))
                ++v;
            while (w > v && (w[-1] == '\r' || w[-1] == ' ' || w[-1] == '\t'))
                --w;
            const size_t len = static_cast<size_t>(w - v);
            if (len < cap && !std::memchr(v, '\0', len))
            {
                std::memcpy(out, v, len);
                out[len] = '\0';
            }
            return;
        }
        line = eol + 1;
    }
}

// The request line's path and query when it is a plain "/..." of printable ASCII; false otherwise.
bool pathOf(const char *head, size_t n, const char *&path, size_t &len)
{
    const char *sp = static_cast<const char *>(std::memchr(head, ' ', n));
    if (!sp)
        return false;
    path            = sp + 1;
    const char *end = head + n, *p = path;
    while (p < end && *p > 0x20 && *p < 0x7F)
        ++p;
    len = static_cast<size_t>(p - path);
    return p < end && *p == ' ' && len > 0 && len <= kPathMax && path[0] == '/';
}
}  // namespace

bool headDone(const char *head, size_t n)
{
    for (size_t i = 0; i + 4 <= n; ++i)
        if (std::memcmp(head + i, "\r\n\r\n", 4) == 0)
            return true;
    return false;
}

size_t redirect(const char *head, size_t n, uint32_t staIp, uint32_t apIp, uint32_t selfIp, char *out, size_t cap)
{
    char host[72];
    hostOf(head, n, host, sizeof(host));
    const char *path = "/";
    size_t len       = 1;
    if (host[0] && hostAllowed(host, staIp, apIp, cfg::kHttpPort))
    {
        host[std::strcspn(host, ":")] = '\0';  // https has its own default port
        if (!pathOf(head, n, path, len))
        {
            path = "/";
            len  = 1;
        }
    }
    else
        std::snprintf(host, sizeof(host), "%u.%u.%u.%u", static_cast<unsigned>(selfIp & 0xFF),
                      static_cast<unsigned>((selfIp >> 8) & 0xFF), static_cast<unsigned>((selfIp >> 16) & 0xFF),
                      static_cast<unsigned>(selfIp >> 24));
    const int w = std::snprintf(out, cap,
                                "HTTP/1.1 302 Found\r\nLocation: https://%s%.*s\r\nContent-Length: 0\r\n"
                                "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
                                host, static_cast<int>(len), path);
    return w > 0 && static_cast<size_t>(w) < cap ? static_cast<size_t>(w) : 0;
}

bool HandshakeTime::over(uint32_t now, int state, bool heard, bool crowded)
{
    if (state > state_)
    {
        state_  = state;
        stepMs_ = now;
    }
    if (!heard)
        return now - t0_ >= (crowded ? cfg::kSilentCrowdedMs : cfg::kSilentMs);
    if (crowded && now - stepMs_ >= cfg::kHandshakeStepMs)
        return true;
    return now - t0_ >= (crowded ? cfg::kHandshakeCrowdedMs : cfg::kHandshakeMs);
}
}  // namespace iris::door
