#pragma once

#include <atomic>

// The one outbound HTTPS client socket (firmware/esp32/CLAUDE.md "Sockets"): the GitHub update download or check (net/Update),
// the catalog build's source files (hw/Catalog, one file per take) and the ADS-B fetch (net/Planes) take turns.
// take() never blocks: false while another holds it (the caller answers or records "busy"); give() after the client is
// cleaned up, on every way out.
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
