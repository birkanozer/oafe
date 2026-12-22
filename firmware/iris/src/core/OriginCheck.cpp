#include "core/OriginCheck.hpp"

#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"

namespace iris
{
namespace
{
bool sameHost(const char *host, size_t len, const char *want)
{
    return std::strlen(want) == len && std::memcmp(host, want, len) == 0;
}

bool isIp(const char *host, size_t len, uint32_t ip)
{
    if (ip == 0)
        return false;
    char dotted[16];
    std::snprintf(dotted, sizeof(dotted), "%u.%u.%u.%u", static_cast<unsigned>(ip & 0xFF), static_cast<unsigned>((ip >> 8) & 0xFF),
                  static_cast<unsigned>((ip >> 16) & 0xFF), static_cast<unsigned>(ip >> 24));
    return sameHost(host, len, dotted);
}

// "<host>" or "<host>:<port>" naming Iris: oac.local or a live interface IP; a port, when there, is `want` (its
// scheme's default, which browsers leave out).
bool irisAuthority(const char *authority, uint32_t staIp, uint32_t apIp, uint16_t want)
{
    const char *colon = std::strchr(authority, ':');
    const size_t len  = colon ? static_cast<size_t>(colon - authority) : std::strlen(authority);
    char port[8];
    std::snprintf(port, sizeof(port), "%u", static_cast<unsigned>(want));
    if (colon && std::strcmp(colon + 1, port) != 0)
        return false;
    char mdns[72];
    std::snprintf(mdns, sizeof(mdns), "%s.local", cfg::kMdnsHost);
    return sameHost(authority, len, mdns) || isIp(authority, len, staIp) || isIp(authority, len, apIp);
}
}  // namespace

bool originAllowed(const char *origin, uint32_t staIp, uint32_t apIp)
{
    if (origin == nullptr)
        return true;
    static constexpr char kScheme[] = "https://";
    if (std::strncmp(origin, kScheme, sizeof(kScheme) - 1) != 0)
        return false;
    return irisAuthority(origin + sizeof(kScheme) - 1, staIp, apIp, cfg::kHttpsPort);
}

bool hostAllowed(const char *host, uint32_t staIp, uint32_t apIp, uint16_t port)
{
    return host == nullptr || irisAuthority(host, staIp, apIp, port);
}

void toPrintable(char *p, size_t n, bool keepAck)
{
    for (size_t i = 0; i < n; ++i)
    {
        const unsigned char b = static_cast<unsigned char>(p[i]);
        if ((b < 0x20 && !(keepAck && b == 0x06)) || b >= 0x7F)
            p[i] = '?';
    }
}
}  // namespace iris
