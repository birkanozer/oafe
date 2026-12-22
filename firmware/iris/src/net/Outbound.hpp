#pragma once

#include <atomic>

// The one outbound HTTPS client socket (firmware/iris/CLAUDE.md "Sockets"): Iris's update download or check (net/Update)
// and the Motus image's download (hw/MotusUpdate) take turns.
// take() never blocks: false while another holds it (the caller answers or records "busy"); give() after the client is
// cleaned up, on every way out.
namespace iris::outbound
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
}  // namespace iris::outbound
