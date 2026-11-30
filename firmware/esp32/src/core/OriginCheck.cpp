#include "core/OriginCheck.hpp"

#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"

namespace bridge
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

// "<host>" or "<host>:<port>" naming the bridge: oafe.local or a live interface IP, on `want` (port).
bool bridgeAuthority(const char *authority, uint32_t staIp, uint32_t apIp, uint16_t want = cfg::kHttpPort)
{
    const char *colon = std::strchr(authority, ':');
    const size_t len  = colon ? static_cast<size_t>(colon - authority) : std::strlen(authority);
    char port[8];
    std::snprintf(port, sizeof(port), "%u", static_cast<unsigned>(want));
    if (colon ? std::strcmp(colon + 1, port) != 0 : want != 80)  // browsers leave out only the default port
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
    static constexpr char kScheme[] = "http://";
    if (std::strncmp(origin, kScheme, sizeof(kScheme) - 1) != 0)
        return false;
    return bridgeAuthority(origin + sizeof(kScheme) - 1, staIp, apIp);
}

bool hostAllowed(const char *host, uint32_t staIp, uint32_t apIp, uint16_t port)
{
    return host == nullptr || bridgeAuthority(host, staIp, apIp, port);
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
}  // namespace bridge
