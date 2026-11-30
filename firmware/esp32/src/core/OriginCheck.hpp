#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"

namespace bridge
{
// True when a browser request may drive the mount (WebSocket upgrade, POST /api/wifi, POST /api/update): no Origin
// header (not a browser page), or Origin is http://<host> with host "oafe.local", the station IP while joined to a
// hotspot, or the access point IP while it runs (On mode can have both), optionally with ":80". Anything else is false:
// other sites, https://, "null", look-alikes such as http://oafe.local.evil.com. IPs as Arduino's IPAddress (first octet
// in the lowest byte); 0 = that interface is not up.
bool originAllowed(const char *origin /*nullable*/, uint32_t staIp, uint32_t apIp);

// Same accepted names for the Host header of /api/* requests (anti DNS rebinding: a page on evil.com that rebinds its
// name to the bridge still sends Host: evil.com). No Host header (HTTP/1.0 tools) is allowed. `port`: the server the
// request reached (cfg::kCamStreamPort for the live view); only port 80 may be left out of the header.
bool hostAllowed(const char *host /*nullable*/, uint32_t staIp, uint32_t apIp, uint16_t port = cfg::kHttpPort);

// Replaces bytes a WebSocket text frame or the SSID shown to the app must not carry with '?': bytes >= 0x80 (invalid
// UTF-8 closes the socket in browsers), control bytes and DEL. keepAck keeps 0x06 (the LX200 ACK reply byte).
void toPrintable(char *p, size_t n, bool keepAck);
}  // namespace bridge
