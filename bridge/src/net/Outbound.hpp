#pragma once

#include <atomic>

// The one outbound HTTPS client socket (bridge/CLAUDE.md "Sockets"): the GitHub update download (net/Update) and the
// ADS-B fetch (net/Planes) take turns, never both at once. take() never blocks: false while the other holds it (the
// caller answers or records "busy"); give() after the client is cleaned up, on every way out.
namespace bridge::outbound
{
inline std::atomic<bool> held{false};
inline bool take()
{
    bool expected = false;
    return held.compare_exchange_strong(expected, true);
}
inline void give()
{
    held = false;
}
}  // namespace bridge::outbound
